#include "../security_engine.h"

namespace {
std::string ToNarrow(const std::wstring& value) {
    if (value.empty()) return {};
    int size = WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string result(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, result.data(), size, nullptr, nullptr);
    result.resize(static_cast<size_t>(size - 1));
    return result;
}

bool Fail(const char* message) {
    std::cerr << "FAIL: " << message << "\n";
    return false;
}

bool CreateTestProfile(const std::wstring& name, PSID* sid) {
    HRESULT hr = CreateAppContainerProfile(name.c_str(), name.c_str(), name.c_str(), nullptr, 0, sid);
    if (hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS)) {
        hr = DeriveAppContainerSidFromAppContainerName(name.c_str(), sid);
    }
    if (FAILED(hr) || !*sid) {
        std::cerr << "FAIL: CreateAppContainerProfile returned 0x"
                  << std::hex << static_cast<unsigned long>(hr) << "\n";
        return false;
    }
    return true;
}

bool HasAllowAce(PACL acl, PSID sid) {
    if (!acl || !sid) return false;
    ACL_SIZE_INFORMATION info = {};
    if (!GetAclInformation(acl, &info, sizeof(info), AclSizeInformation)) return false;
    for (DWORD i = 0; i < info.AceCount; ++i) {
        void* rawAce = nullptr;
        if (!GetAce(acl, i, &rawAce)) return false;
        auto* header = static_cast<ACE_HEADER*>(rawAce);
        if (header->AceType != ACCESS_ALLOWED_ACE_TYPE) continue;
        auto* ace = static_cast<ACCESS_ALLOWED_ACE*>(rawAce);
        if (EqualSid(&ace->SidStart, sid)) return true;
    }
    return false;
}

bool HasLowIntegrityNoWriteUpLabel(PACL sacl) {
    if (!sacl) return false;
    PSID lowSid = nullptr;
    if (!ConvertStringSidToSidW(L"S-1-16-4096", &lowSid)) return false;

    bool found = false;
    ACL_SIZE_INFORMATION info = {};
    if (GetAclInformation(sacl, &info, sizeof(info), AclSizeInformation)) {
        for (DWORD i = 0; i < info.AceCount; ++i) {
            void* rawAce = nullptr;
            if (!GetAce(sacl, i, &rawAce)) continue;
            auto* header = static_cast<ACE_HEADER*>(rawAce);
            if (header->AceType != SYSTEM_MANDATORY_LABEL_ACE_TYPE) continue;
            auto* ace = static_cast<SYSTEM_MANDATORY_LABEL_ACE*>(rawAce);
            if (EqualSid(&ace->SidStart, lowSid) &&
                (ace->Mask & SYSTEM_MANDATORY_LABEL_NO_WRITE_UP) != 0) {
                found = true;
                break;
            }
        }
    }
    LocalFree(lowSid);
    return found;
}

bool VerifyWorkspacePolicy(const fs::path& path, PSID expectedSid, PSID otherSid) {
    PACL dacl = nullptr;
    PACL sacl = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    DWORD result = GetNamedSecurityInfoW(
        path.c_str(),
        SE_FILE_OBJECT,
        DACL_SECURITY_INFORMATION | LABEL_SECURITY_INFORMATION,
        nullptr,
        nullptr,
        &dacl,
        &sacl,
        &descriptor);
    if (result != ERROR_SUCCESS) {
        std::cerr << "FAIL: GetNamedSecurityInfoW returned " << result << "\n";
        return false;
    }

    PSID allPackagesSid = nullptr;
    bool converted = ConvertStringSidToSidW(L"S-1-15-2-1", &allPackagesSid) != FALSE;
    bool expectedAce = HasAllowAce(dacl, expectedSid);
    bool otherAce = HasAllowAce(dacl, otherSid);
    bool broadAce = converted && HasAllowAce(dacl, allPackagesSid);
    bool lowLabel = HasLowIntegrityNoWriteUpLabel(sacl);
    bool valid = expectedAce && !otherAce && converted && !broadAce && lowLabel;
    if (!valid) {
        std::cerr << "FAIL: workspace ACL details expected=" << expectedAce
                  << " other=" << otherAce << " broad=" << broadAce
                  << " low-label=" << lowLabel << "\n";
    }
    if (allPackagesSid) LocalFree(allPackagesSid);
    if (descriptor) LocalFree(descriptor);
    return valid;
}
}

int wmain() {
    const std::wstring suffix = std::to_wstring(GetCurrentProcessId());
    const std::wstring profileA = L"conexec_test_a_" + suffix;
    const std::wstring profileB = L"conexec_test_b_" + suffix;
    PSID sidA = nullptr;
    PSID sidB = nullptr;
    if (!CreateTestProfile(profileA, &sidA) || !CreateTestProfile(profileB, &sidB)) {
        if (sidA) {
            FreeSid(sidA);
            DeleteAppContainerProfile(profileA.c_str());
        }
        if (sidB) {
            FreeSid(sidB);
            DeleteAppContainerProfile(profileB.c_str());
        }
        return 1;
    }

    fs::path root;
    bool passed = [&]() {
        wchar_t tempPath[MAX_PATH] = {};
        DWORD tempLength = GetTempPathW(MAX_PATH, tempPath);
        if (tempLength == 0 || tempLength >= MAX_PATH) {
            std::cerr << "FAIL: GetTempPathW failed\n";
            return false;
        }
        root = fs::path(tempPath) / (L"conexec-security-test-" + suffix);
        fs::path workspaceA = root / L"workspace-a";
        fs::path workspaceB = root / L"workspace-b";
        std::error_code ec;
        fs::create_directories(workspaceA, ec);
        if (ec) {
            std::cerr << "FAIL: unable to create test workspace (" << ec.value() << ")\n";
            return false;
        }
        fs::create_directories(workspaceB, ec);
        if (ec) {
            std::cerr << "FAIL: unable to create second test workspace (" << ec.value() << ")\n";
            return false;
        }

        std::wstring error;
        bool result = SecurityEngine::ConfigureWorkspace(workspaceA, sidA, error);
        if (!result) std::cerr << "FAIL: workspace A setup: " << ToNarrow(error) << "\n";
        if (result) {
            result = SecurityEngine::ConfigureWorkspace(workspaceB, sidB, error);
            if (!result) std::cerr << "FAIL: workspace B setup: " << ToNarrow(error) << "\n";
        }
        if (result) result = VerifyWorkspacePolicy(workspaceA, sidA, sidB);
        if (result) result = VerifyWorkspacePolicy(workspaceB, sidB, sidA);

        fs::path missingPath = root / L"does-not-exist.exe";
        if (result) {
            error.clear();
            if (SecurityEngine::ConfigureWorkspace(missingPath, sidA, error) || error.empty()) {
                result = Fail("workspace ACL failure was not reported");
            }
        }
        if (result) {
            error.clear();
            if (SecurityEngine::GrantAppContainerAccess(
                    missingPath, sidA, GENERIC_READ | GENERIC_EXECUTE, error) ||
                error.empty()) {
                result = Fail("executable ACL failure was not reported");
            }
        }

        wchar_t systemDirectory[MAX_PATH] = {};
        UINT systemLength = GetSystemDirectoryW(systemDirectory, MAX_PATH);
        if (result && (systemLength == 0 || systemLength >= MAX_PATH)) {
            result = Fail("GetSystemDirectoryW failed");
        }
        if (result) {
            fs::path commandInterpreter = fs::path(systemDirectory) / L"cmd.exe";
            std::wstring command = L"\"" + commandInterpreter.wstring() + L"\" /c exit 0";
            if (!SecurityEngine::EnsureBinaryReadable(command, sidA, error)) {
                std::cerr << "FAIL: standard AppContainer-readable executable was rejected: "
                          << ToNarrow(error) << "\n";
                result = false;
            }
        }
        return result;
    }();

    std::error_code ec;
    if (!root.empty()) fs::remove_all(root, ec);
    FreeSid(sidA);
    FreeSid(sidB);
    DeleteAppContainerProfile(profileA.c_str());
    DeleteAppContainerProfile(profileB.c_str());
    if (!passed) return 1;

    std::cout << "PASS conexec security engine tests\n";
    return 0;
}
