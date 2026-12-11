#include "security_engine.h"

namespace {
void SetWin32Error(std::wstring& error, const wchar_t* operation, DWORD code) {
    error = operation;
    error += L" failed with Win32 error ";
    error += std::to_wstring(code);
}

bool HasAclRights(PACL acl, PSID sid, DWORD desiredAccess) {
    if (!acl || !sid) return false;

    TRUSTEE_W trustee = {};
    BuildTrusteeWithSidW(&trustee, sid);
    DWORD effectiveAccess = 0;
    if (GetEffectiveRightsFromAclW(acl, &trustee, &effectiveAccess) != ERROR_SUCCESS) {
        return false;
    }

    GENERIC_MAPPING mapping = {
        FILE_GENERIC_READ,
        FILE_GENERIC_WRITE,
        FILE_GENERIC_EXECUTE,
        FILE_ALL_ACCESS
    };
    MapGenericMask(&effectiveAccess, &mapping);
    MapGenericMask(&desiredAccess, &mapping);
    return (effectiveAccess & desiredAccess) == desiredAccess;
}

bool SetLowIntegrityLabel(const fs::path& path, std::wstring& error) {
    PSID lowIntegritySid = nullptr;
    if (!ConvertStringSidToSidW(L"S-1-16-4096", &lowIntegritySid)) {
        SetWin32Error(error, L"ConvertStringSidToSidW (low integrity)", GetLastError());
        return false;
    }

    PACL oldSacl = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    DWORD result = GetNamedSecurityInfoW(
        path.c_str(),
        SE_FILE_OBJECT,
        LABEL_SECURITY_INFORMATION,
        nullptr,
        nullptr,
        nullptr,
        &oldSacl,
        &descriptor);
    if (result != ERROR_SUCCESS) {
        SetWin32Error(error, L"GetNamedSecurityInfoW (mandatory label)", result);
        LocalFree(lowIntegritySid);
        if (descriptor) LocalFree(descriptor);
        return false;
    }

    DWORD oldAclSize = 0;
    DWORD aclRevision = ACL_REVISION;
    ACL_SIZE_INFORMATION oldAclInfo = {};
    if (oldSacl) {
        if (!GetAclInformation(oldSacl, &oldAclInfo, sizeof(oldAclInfo), AclSizeInformation)) {
            DWORD code = GetLastError();
            LocalFree(lowIntegritySid);
            if (descriptor) LocalFree(descriptor);
            SetWin32Error(error, L"GetAclInformation (mandatory label)", code);
            return false;
        }
        oldAclSize = oldAclInfo.AclBytesInUse;
        aclRevision = oldSacl->AclRevision;
    }

    DWORD newAclSize = sizeof(ACL) + oldAclSize + GetLengthSid(lowIntegritySid) +
                       sizeof(ACE_HEADER) + sizeof(ACCESS_MASK) + 32;
    std::vector<BYTE> saclBuffer(newAclSize);
    PACL newSacl = reinterpret_cast<PACL>(saclBuffer.data());
    if (!InitializeAcl(newSacl, newAclSize, aclRevision)) {
        DWORD code = GetLastError();
        LocalFree(lowIntegritySid);
        if (descriptor) LocalFree(descriptor);
        SetWin32Error(error, L"InitializeAcl (mandatory label)", code);
        return false;
    }

    if (oldSacl) {
        for (DWORD i = 0; i < oldAclInfo.AceCount; ++i) {
            void* ace = nullptr;
            if (!GetAce(oldSacl, i, &ace)) {
                DWORD code = GetLastError();
                LocalFree(lowIntegritySid);
                if (descriptor) LocalFree(descriptor);
                SetWin32Error(error, L"GetAce (mandatory label)", code);
                return false;
            }
            auto* header = static_cast<ACE_HEADER*>(ace);
            if (header->AceType != SYSTEM_MANDATORY_LABEL_ACE_TYPE &&
                !AddAce(newSacl, aclRevision, MAXDWORD, ace, header->AceSize)) {
                DWORD code = GetLastError();
                LocalFree(lowIntegritySid);
                if (descriptor) LocalFree(descriptor);
                SetWin32Error(error, L"AddAce (preserve SACL)", code);
                return false;
            }
        }
    }
    if (!AddMandatoryAce(
            newSacl,
            aclRevision,
            CONTAINER_INHERIT_ACE | OBJECT_INHERIT_ACE,
            SYSTEM_MANDATORY_LABEL_NO_WRITE_UP,
            lowIntegritySid)) {
        DWORD code = GetLastError();
        LocalFree(lowIntegritySid);
        if (descriptor) LocalFree(descriptor);
        SetWin32Error(error, L"AddMandatoryAce", code);
        return false;
    }
    LocalFree(lowIntegritySid);
    if (descriptor) LocalFree(descriptor);

    result = SetNamedSecurityInfoW(
        const_cast<LPWSTR>(path.c_str()),
        SE_FILE_OBJECT,
        LABEL_SECURITY_INFORMATION,
        nullptr,
        nullptr,
        nullptr,
        newSacl);
    if (result != ERROR_SUCCESS) {
        SetWin32Error(error, L"SetNamedSecurityInfoW (mandatory label)", result);
        return false;
    }
    return true;
}

bool SetPrivateWorkspaceDacl(const fs::path& path, PSID appContainerSid, std::wstring& error) {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        SetWin32Error(error, L"OpenProcessToken", GetLastError());
        return false;
    }

    DWORD tokenInfoSize = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &tokenInfoSize);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || tokenInfoSize == 0) {
        DWORD code = GetLastError();
        CloseHandle(token);
        SetWin32Error(error, L"GetTokenInformation (size)", code);
        return false;
    }

    std::vector<BYTE> tokenInfo(tokenInfoSize);
    if (!GetTokenInformation(token, TokenUser, tokenInfo.data(), tokenInfoSize, &tokenInfoSize)) {
        DWORD code = GetLastError();
        CloseHandle(token);
        SetWin32Error(error, L"GetTokenInformation", code);
        return false;
    }
    CloseHandle(token);

    PSID userSid = reinterpret_cast<TOKEN_USER*>(tokenInfo.data())->User.Sid;
    BYTE systemSidBuffer[SECURITY_MAX_SID_SIZE] = {};
    DWORD systemSidSize = sizeof(systemSidBuffer);
    if (!CreateWellKnownSid(WinLocalSystemSid, nullptr, systemSidBuffer, &systemSidSize)) {
        SetWin32Error(error, L"CreateWellKnownSid (SYSTEM)", GetLastError());
        return false;
    }

    EXPLICIT_ACCESSW entries[3] = {};
    PSID sids[3] = { userSid, systemSidBuffer, appContainerSid };
    TRUSTEE_TYPE types[3] = { TRUSTEE_IS_USER, TRUSTEE_IS_USER, TRUSTEE_IS_UNKNOWN };
    for (size_t i = 0; i < 3; ++i) {
        entries[i].grfAccessPermissions = GENERIC_ALL;
        entries[i].grfAccessMode = GRANT_ACCESS;
        entries[i].grfInheritance = CONTAINER_INHERIT_ACE | OBJECT_INHERIT_ACE;
        entries[i].Trustee.TrusteeForm = TRUSTEE_IS_SID;
        entries[i].Trustee.TrusteeType = types[i];
        entries[i].Trustee.ptstrName = static_cast<LPWSTR>(sids[i]);
    }

    PACL dacl = nullptr;
    DWORD result = SetEntriesInAclW(3, entries, nullptr, &dacl);
    if (result != ERROR_SUCCESS) {
        SetWin32Error(error, L"SetEntriesInAclW (workspace)", result);
        return false;
    }

    result = SetNamedSecurityInfoW(
        const_cast<LPWSTR>(path.c_str()),
        SE_FILE_OBJECT,
        DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
        nullptr,
        nullptr,
        dacl,
        nullptr);
    LocalFree(dacl);
    if (result != ERROR_SUCCESS) {
        SetWin32Error(error, L"SetNamedSecurityInfoW (workspace DACL)", result);
        return false;
    }

    return SetLowIntegrityLabel(path, error);
}
}

bool SecurityEngine::ConfigureWorkspace(
    const fs::path& workspacePath,
    PSID appContainerSid,
    std::wstring& error) {
    error.clear();
    if (!appContainerSid || !IsValidSid(appContainerSid)) {
        error = L"Invalid AppContainer SID";
        return false;
    }
    return SetPrivateWorkspaceDacl(workspacePath, appContainerSid, error);
}

bool SecurityEngine::GrantAppContainerAccess(
    const fs::path& targetPath,
    PSID appContainerSid,
    DWORD permissions,
    std::wstring& error) {
    error.clear();
    if (!appContainerSid || !IsValidSid(appContainerSid)) {
        error = L"Invalid AppContainer SID";
        return false;
    }

    PACL pOldAcl = nullptr;
    PSECURITY_DESCRIPTOR pSD = nullptr;
    DWORD result = GetNamedSecurityInfoW(
        targetPath.c_str(),
        SE_FILE_OBJECT,
        DACL_SECURITY_INFORMATION,
        nullptr,
        nullptr,
        &pOldAcl,
        nullptr,
        &pSD);
    if (result != ERROR_SUCCESS) {
        SetWin32Error(error, L"GetNamedSecurityInfoW", result);
        if (pSD) LocalFree(pSD);
        return false;
    }

    PSID allPackagesSid = nullptr;
    const bool alreadyReadable =
        HasAclRights(pOldAcl, appContainerSid, permissions) ||
        (ConvertStringSidToSidW(L"S-1-15-2-1", &allPackagesSid) &&
         HasAclRights(pOldAcl, allPackagesSid, permissions));
    if (allPackagesSid) LocalFree(allPackagesSid);
    if (alreadyReadable) {
        if (pSD) LocalFree(pSD);
        return true;
    }

    EXPLICIT_ACCESSW ea = {};
    ea.grfAccessPermissions = permissions;
    ea.grfAccessMode = GRANT_ACCESS;
    ea.grfInheritance = CONTAINER_INHERIT_ACE | OBJECT_INHERIT_ACE;
    ea.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    ea.Trustee.TrusteeType = TRUSTEE_IS_UNKNOWN;
    ea.Trustee.ptstrName = static_cast<LPWSTR>(appContainerSid);

    PACL pNewAcl = nullptr;
    result = SetEntriesInAclW(1, &ea, pOldAcl, &pNewAcl);
    if (result != ERROR_SUCCESS) {
        SetWin32Error(error, L"SetEntriesInAclW", result);
        if (pSD) LocalFree(pSD);
        return false;
    }

    if (!HasAclRights(pNewAcl, appContainerSid, permissions)) {
        error = L"Executable ACL does not grant the required AppContainer access";
        LocalFree(pNewAcl);
        if (pSD) LocalFree(pSD);
        return false;
    }

    result = SetNamedSecurityInfoW(
        const_cast<LPWSTR>(targetPath.c_str()),
        SE_FILE_OBJECT,
        DACL_SECURITY_INFORMATION,
        nullptr,
        nullptr,
        pNewAcl,
        nullptr);
    LocalFree(pNewAcl);
    if (result != ERROR_SUCCESS) {
        SetWin32Error(error, L"SetNamedSecurityInfoW (DACL)", result);
        if (pSD) LocalFree(pSD);
        return false;
    }

    if (pSD) LocalFree(pSD);
    return true;
}

bool SecurityEngine::EnsureBinaryReadable(
    const std::wstring& command,
    PSID appContainerSid,
    std::wstring& error) {
    error.clear();
    std::wstring rawExe;
    if (command.empty()) {
        error = L"Execution command is empty";
        return false;
    }

    if (command[0] == L'"') {
        size_t endQuote = command.find(L'"', 1);
        if (endQuote != std::wstring::npos) {
            rawExe = command.substr(1, endQuote - 1);
        }
    } else {
        size_t pos = command.find(L' ');
        while (pos != std::wstring::npos) {
            std::wstring prefix = command.substr(0, pos);
            if (fs::exists(prefix)) {
                rawExe = prefix;
                break;
            }
            wchar_t resolved[MAX_PATH] = { 0 };
            if (SearchPathW(nullptr, prefix.c_str(), L".exe", MAX_PATH, resolved, nullptr) > 0) {
                rawExe = prefix;
                break;
            }
            pos = command.find(L' ', pos + 1);
        }
        if (rawExe.empty()) {
            pos = command.find(L' ');
            rawExe = pos != std::wstring::npos ? command.substr(0, pos) : command;
        }
    }

    if (rawExe.empty()) {
        error = L"Could not identify the executable path";
        return false;
    }

    std::vector<wchar_t> resolvedPath(MAX_PATH);
    DWORD resolvedLength = SearchPathW(
        nullptr,
        rawExe.c_str(),
        L".exe",
        static_cast<DWORD>(resolvedPath.size()),
        resolvedPath.data(),
        nullptr);
    if (resolvedLength >= resolvedPath.size()) {
        resolvedPath.resize(static_cast<size_t>(resolvedLength) + 1);
        resolvedLength = SearchPathW(
            nullptr,
            rawExe.c_str(),
            L".exe",
            static_cast<DWORD>(resolvedPath.size()),
            resolvedPath.data(),
            nullptr);
    }

    fs::path executablePath;
    if (resolvedLength > 0 && resolvedLength < resolvedPath.size()) {
        executablePath = resolvedPath.data();
    } else {
        std::error_code ec;
        if (!fs::is_regular_file(rawExe, ec) || ec) {
            error = L"Could not resolve executable path: " + rawExe;
            return false;
        }
        executablePath = fs::absolute(rawExe, ec);
        if (ec) {
            error = L"Could not make executable path absolute: " + rawExe;
            return false;
        }
    }

    return GrantAppContainerAccess(
        executablePath,
        appContainerSid,
        GENERIC_READ | GENERIC_EXECUTE,
        error);
}

std::vector<wchar_t> SecurityEngine::CreateSandboxedEnvironmentBlock(const fs::path& workspacePath) {
    LPWCH pEnvStrings = GetEnvironmentStringsW();
    if (!pEnvStrings) return {};

    std::vector<std::wstring> envVars;
    LPWCH current = pEnvStrings;
    while (*current) {
        std::wstring var(current);
        // Filter out existing temp and appdata variables
        if (var.rfind(L"TEMP=", 0) != 0 &&
            var.rfind(L"TMP=", 0) != 0 &&
            var.rfind(L"LOCALAPPDATA=", 0) != 0) {
            envVars.push_back(var);
        }
        current += wcslen(current) + 1;
    }
    FreeEnvironmentStringsW(pEnvStrings);

    // Redirect TEMP, TMP, and LOCALAPPDATA directly to the sandboxed workspace
    envVars.push_back(L"TEMP=" + workspacePath.wstring());
    envVars.push_back(L"TMP=" + workspacePath.wstring());
    envVars.push_back(L"LOCALAPPDATA=" + workspacePath.wstring());

    // Serialize environment block (double null terminated)
    std::vector<wchar_t> envBlock;
    for (const auto& var : envVars) {
        envBlock.insert(envBlock.end(), var.begin(), var.end());
        envBlock.push_back(L'\0');
    }
    envBlock.push_back(L'\0');

    return envBlock;
}

HANDLE SecurityEngine::CreateJobSandbox(IsolationLevel level) {
    if (level == IsolationLevel::Normal) {
        return nullptr;
    }

    HANDLE hJob = CreateJobObjectW(nullptr, nullptr);
    if (!hJob) return nullptr;

    JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli = { 0 };
    jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE |
                                            JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION;

    if (level == IsolationLevel::TotalLockdown || level == IsolationLevel::EphemeralNet) {
        jeli.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
        jeli.BasicLimitInformation.ActiveProcessLimit = (level == IsolationLevel::TotalLockdown) ? 4 : 16;

        jeli.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_JOB_MEMORY;
        jeli.JobMemoryLimit = (level == IsolationLevel::TotalLockdown)
            ? static_cast<SIZE_T>(512ULL * 1024ULL * 1024ULL)
            : static_cast<SIZE_T>(2ULL * 1024ULL * 1024ULL * 1024ULL);
    }

    if (!SetInformationJobObject(hJob, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli))) {
        // Fail-closed: a job we cannot configure is not a sandbox.
        CloseHandle(hJob);
        return nullptr;
    }

    if (level == IsolationLevel::TotalLockdown || level == IsolationLevel::EphemeralNet) {
        JOBOBJECT_BASIC_UI_RESTRICTIONS ui = { 0 };
        ui.UIRestrictionsClass = JOB_OBJECT_UILIMIT_HANDLES |
                                 JOB_OBJECT_UILIMIT_READCLIPBOARD |
                                 JOB_OBJECT_UILIMIT_WRITECLIPBOARD |
                                 JOB_OBJECT_UILIMIT_SYSTEMPARAMETERS |
                                 JOB_OBJECT_UILIMIT_DESKTOP |
                                 JOB_OBJECT_UILIMIT_EXITWINDOWS;
        if (!SetInformationJobObject(hJob, JobObjectBasicUIRestrictions, &ui, sizeof(ui))) {
            // Fail-closed on UI restriction failure too.
            CloseHandle(hJob);
            return nullptr;
        }
    }

    return hJob;
}
