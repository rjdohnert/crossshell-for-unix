#include "mod_options.hpp"
#include "string_utils.hpp"
#include "windows_account_modifier.hpp"

#include <lmerr.h>
#include <objbase.h>
#include <shlobj.h>
#include <userenv.h>

#include <array>
#include <cstddef>
#include <cstring>
#include <limits>
#include <utility>

namespace {

struct NetApiBufferDeleter {
    void operator()(void* buffer) const {
        if (buffer != nullptr) {
            NetApiBufferFree(buffer);
        }
    }
};

struct WipingWideString {
    std::wstring& value;
    ~WipingWideString() {
        if (!value.empty()) {
            SecureZeroMemory(value.data(), value.size() * sizeof(wchar_t));
        }
    }
};

struct ProtectedPath {
    fs::path path;
    bool protectChildren;
};

class WinHandle {
public:
    explicit WinHandle(HANDLE handle) : handle_(handle) {}

    ~WinHandle() {
        if (handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
        }
    }

    HANDLE get() const {
        return handle_;
    }

private:
    HANDLE handle_;
};

class ComInitialization {
public:
    ComInitialization() : status_(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) {}

    ~ComInitialization() {
        if (SUCCEEDED(status_)) {
            CoUninitialize();
        }
    }

    bool IsUsable() const {
        return SUCCEEDED(status_) || status_ == RPC_E_CHANGED_MODE;
    }

private:
    HRESULT status_;
};

std::string FormatNetError(NET_API_STATUS status) {
    switch (status) {
        case NERR_UserNotFound:
            return "local user account does not exist";
        case NERR_GroupNotFound:
            return "local group does not exist";
        case NERR_PasswordTooShort:
            return "password does not meet the length or complexity policy";
        case ERROR_ACCESS_DENIED:
            return "access denied; run from an elevated administrator prompt";
        case ERROR_INVALID_PARAMETER:
            return "Windows rejected an invalid account parameter";
        case ERROR_MEMBER_IN_ALIAS:
            return "account is already a member of the local group";
        case ERROR_MEMBER_NOT_IN_ALIAS:
            return "account is not a member of the local group";
        default:
            return "NetAPI error " + std::to_string(status);
    }
}

bool ConvertInput(std::string_view input, std::wstring& output,
                 std::string& error) {
    if (!StringUtils::ToWide(input, output, error)) {
        return false;
    }
    return true;
}

bool HasControlCharacters(std::wstring_view value) {
    return std::any_of(value.begin(), value.end(), [](wchar_t character) {
        return character < L' ' || character == 0x7f;
    });
}

bool IsValidAccountName(std::wstring_view name) {
    constexpr std::wstring_view forbidden = L"\\/[]:;|=,+*?<>\"";
    if (name.empty() || name.size() > UNLEN || name == L"." ||
        name == L".." || name.back() == L'.' || name.back() == L' ' ||
        HasControlCharacters(name) ||
        name.find_first_of(forbidden) != std::wstring_view::npos) {
        return false;
    }
    return name.find_first_not_of(L" \t\r\n") == 0 &&
           name.find_last_not_of(L" \t\r\n") == name.size() - 1;
}

bool IsValidGroupName(std::wstring_view name) {
    constexpr std::wstring_view forbidden = L"\\/[]:;|=,+*?<>\"";
    return !name.empty() && name.size() <= GNLEN && name != L"." &&
           name != L".." && name.back() != L'.' && name.back() != L' ' &&
           !HasControlCharacters(name) &&
           name.find_first_of(forbidden) == std::wstring_view::npos &&
           name.find_first_not_of(L" \t\r\n") == 0 &&
           name.find_last_not_of(L" \t\r\n") == name.size() - 1;
}

bool SameName(std::wstring_view left, std::wstring_view right) {
    return left.size() <= static_cast<size_t>(std::numeric_limits<int>::max()) &&
           right.size() <= static_cast<size_t>(std::numeric_limits<int>::max()) &&
           CompareStringOrdinal(left.data(), static_cast<int>(left.size()),
                                right.data(), static_cast<int>(right.size()),
                                TRUE) == CSTR_EQUAL;
}

bool ContainsName(const std::vector<std::wstring>& values,
                  std::wstring_view value) {
    return std::any_of(values.begin(), values.end(),
                       [value](const std::wstring& candidate) {
                           return SameName(candidate, value);
                       });
}

bool AddUniqueName(std::vector<std::wstring>& values,
                   const std::wstring& value) {
    if (ContainsName(values, value)) {
        return false;
    }
    values.push_back(value);
    return true;
}

bool GetLocalComputerName(std::wstring& computerName,
                          std::string& errorMessage) {
    std::array<wchar_t, MAX_COMPUTERNAME_LENGTH + 1> buffer{};
    DWORD length = static_cast<DWORD>(buffer.size());
    if (!GetComputerNameW(buffer.data(), &length)) {
        errorMessage = "unable to determine the local computer name (error " +
                       std::to_string(GetLastError()) + ")";
        return false;
    }
    computerName.assign(buffer.data(), length);
    return true;
}

bool LookupSid(std::wstring_view accountName, std::vector<BYTE>& sid,
               SID_NAME_USE& nameUse) {
    if (accountName.size() >
        static_cast<size_t>(std::numeric_limits<int>::max())) {
        return false;
    }
    const std::wstring terminatedName(accountName);
    DWORD sidSize = 0;
    DWORD domainSize = 0;
    SetLastError(ERROR_SUCCESS);
    const BOOL initialResult =
        LookupAccountNameW(nullptr, terminatedName.c_str(), nullptr, &sidSize,
                           nullptr, &domainSize, &nameUse);
    if (initialResult || GetLastError() != ERROR_INSUFFICIENT_BUFFER ||
        sidSize == 0) {
        return false;
    }

    sid.resize(sidSize);
    std::vector<wchar_t> domain(domainSize);
    if (!LookupAccountNameW(nullptr, terminatedName.c_str(), sid.data(),
                            &sidSize, domain.empty() ? nullptr : domain.data(),
                            &domainSize, &nameUse)) {
        sid.clear();
        return false;
    }
    sid.resize(sidSize);
    return true;
}

bool IsBuiltinUsersGroup(std::wstring_view groupName,
                         const std::wstring& computerName, bool& isUsers,
                         std::string& errorMessage) {
    isUsers = false;
    std::wstring usersSidText = L"S-1-5-32-545";
    PSID usersSid = nullptr;
    if (!ConvertStringSidToSidW(usersSidText.c_str(), &usersSid)) {
        errorMessage = "unable to resolve the built-in Users group SID";
        return false;
    }

    const std::array<std::wstring, 3> candidates{
        computerName + L"\\" + std::wstring(groupName),
        L"BUILTIN\\" + std::wstring(groupName), std::wstring(groupName)};
    bool resolvedAlias = false;
    for (const std::wstring& candidate : candidates) {
        std::vector<BYTE> sid;
        SID_NAME_USE nameUse{};
        if (!LookupSid(candidate, sid, nameUse)) {
            continue;
        }
        if (nameUse != SidTypeAlias) {
            continue;
        }
        resolvedAlias = true;
        if (EqualSid(sid.data(), usersSid)) {
            isUsers = true;
            break;
        }
    }
    LocalFree(usersSid);
    if (!resolvedAlias) {
        errorMessage = "unable to resolve existing local group '" +
                       std::string(groupName.begin(), groupName.end()) + "'";
        return false;
    }
    return true;
}

bool IsDriveAbsolutePath(const fs::path& path) {
    const std::wstring native = path.native();
    return native.size() >= 3 &&
           ((native[0] >= L'A' && native[0] <= L'Z') ||
            (native[0] >= L'a' && native[0] <= L'z')) &&
           native[1] == L':' && (native[2] == L'\\' || native[2] == L'/') &&
           native.rfind(L"\\\\", 0) != 0 &&
           native.find(L':', 2) == std::wstring::npos;
}

bool IsSameOrChildPath(const fs::path& parent, const fs::path& candidate) {
    const fs::path normalizedParent = parent.lexically_normal();
    const fs::path normalizedCandidate = candidate.lexically_normal();
    auto parentPart = normalizedParent.begin();
    auto candidatePart = normalizedCandidate.begin();
    for (; parentPart != normalizedParent.end();
         ++parentPart, ++candidatePart) {
        if (candidatePart == normalizedCandidate.end() ||
            !SameName(parentPart->native(), candidatePart->native())) {
            return false;
        }
    }
    return true;
}

bool AppendKnownFolder(const KNOWNFOLDERID& folderId,
                       std::vector<ProtectedPath>& paths,
                       std::string& errorMessage) {
    PWSTR folderPath = nullptr;
    const HRESULT status =
        SHGetKnownFolderPath(folderId, KF_FLAG_DEFAULT, nullptr, &folderPath);
    if (FAILED(status)) {
        if (folderPath != nullptr) {
            CoTaskMemFree(folderPath);
        }
        errorMessage = "unable to determine a protected Windows folder";
        return false;
    }
    paths.push_back({fs::path(folderPath).lexically_normal(), true});
    CoTaskMemFree(folderPath);
    return true;
}

bool GetProtectedPaths(std::vector<ProtectedPath>& paths,
                       std::string& errorMessage) {
    std::array<wchar_t, MAX_PATH + 1> buffer{};
    UINT length = GetWindowsDirectoryW(
        buffer.data(), static_cast<UINT>(buffer.size()));
    if (length == 0 || length >= buffer.size()) {
        errorMessage = "unable to determine the Windows directory";
        return false;
    }
    paths.push_back(
        {fs::path(std::wstring(buffer.data(), length)).lexically_normal(),
         true});

    length = GetSystemDirectoryW(buffer.data(),
                                 static_cast<UINT>(buffer.size()));
    if (length == 0 || length >= buffer.size()) {
        errorMessage = "unable to determine the system directory";
        return false;
    }
    paths.push_back(
        {fs::path(std::wstring(buffer.data(), length)).lexically_normal(),
         true});

    DWORD profilesLength = 0;
    SetLastError(ERROR_SUCCESS);
    GetProfilesDirectoryW(nullptr, &profilesLength);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || profilesLength == 0) {
        errorMessage = "unable to determine the user profiles directory";
        return false;
    }
    std::vector<wchar_t> profiles(profilesLength);
    if (!GetProfilesDirectoryW(profiles.data(), &profilesLength)) {
        errorMessage = "unable to determine the user profiles directory";
        return false;
    }
    paths.push_back({fs::path(profiles.data()).lexically_normal(), false});

    const ComInitialization com;
    if (!com.IsUsable()) {
        errorMessage = "unable to initialize COM for path validation";
        return false;
    }
    return AppendKnownFolder(FOLDERID_ProgramFiles, paths, errorMessage) &&
           AppendKnownFolder(FOLDERID_ProgramFilesX86, paths, errorMessage) &&
           AppendKnownFolder(FOLDERID_ProgramData, paths, errorMessage) &&
           AppendKnownFolder(FOLDERID_Public, paths, errorMessage);
}

bool IsProtectedPath(const fs::path& path,
                     const std::vector<ProtectedPath>& protectedPaths) {
    const fs::path normalized = path.lexically_normal();
    for (const ProtectedPath& protectedPath : protectedPaths) {
        if (SameName(protectedPath.path.native(), normalized.native()) ||
            (protectedPath.protectChildren &&
             IsSameOrChildPath(protectedPath.path, normalized))) {
            return true;
        }
    }
    return false;
}

bool HasParentTraversal(const fs::path& path) {
    return std::any_of(path.begin(), path.end(),
                       [](const fs::path& component) {
                           return component == L"..";
                       });
}

bool CheckExistingDirectoryPath(const fs::path& path,
                                bool requireLeaf,
                                std::string& errorMessage) {
    fs::path current = path.root_path();
    const fs::path relative = path.lexically_relative(path.root_path());
    std::vector<fs::path> components;
    for (const fs::path& component : relative) {
        if (component == L"..") {
            errorMessage = "path traversal is not allowed";
            return false;
        }
        components.push_back(component);
    }
    if (components.empty()) {
        errorMessage = "a filesystem root is not a valid home directory";
        return false;
    }

    for (size_t i = 0; i < components.size(); ++i) {
        current /= components[i];
        const DWORD attributes = GetFileAttributesW(current.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            const DWORD status = GetLastError();
            if (!requireLeaf && i + 1 == components.size() &&
                (status == ERROR_FILE_NOT_FOUND ||
                 status == ERROR_PATH_NOT_FOUND)) {
                return true;
            }
            errorMessage = "unable to inspect home path component (error " +
                           std::to_string(status) + ")";
            return false;
        }
        if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
            errorMessage = "home paths containing reparse points are not allowed";
            return false;
        }
        if (i + 1 < components.size() &&
            (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
            errorMessage = "a home path component is not a directory";
            return false;
        }
    }
    if (requireLeaf) {
        const DWORD attributes = GetFileAttributesW(path.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES ||
            (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
            errorMessage = "the existing home path is not a directory";
            return false;
        }
    }
    return true;
}

bool MatchesFinalPath(HANDLE handle, const fs::path& expectedPath,
                     std::string& errorMessage) {
    std::vector<wchar_t> buffer(512);
    DWORD length = 0;
    while (true) {
        length = GetFinalPathNameByHandleW(
            handle, buffer.data(), static_cast<DWORD>(buffer.size()),
            FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
        if (length == 0) {
            errorMessage = "unable to verify the resolved home path (error " +
                           std::to_string(GetLastError()) + ")";
            return false;
        }
        if (length < buffer.size()) {
            break;
        }
        if (length >= 32767) {
            errorMessage = "resolved home path exceeds the Windows path limit";
            return false;
        }
        buffer.resize(static_cast<size_t>(length) + 1);
    }

    std::wstring expected = L"\\\\?\\" + expectedPath.native();
    std::replace(expected.begin(), expected.end(), L'/', L'\\');
    std::wstring actual(buffer.data(), length);
    while (expected.size() > 7 && expected.back() == L'\\') {
        expected.pop_back();
    }
    while (actual.size() > 7 && actual.back() == L'\\') {
        actual.pop_back();
    }
    if (!SameName(actual, expected)) {
        errorMessage = "home path resolved through an unexpected filesystem path";
        return false;
    }
    return true;
}

bool MoveDirectoryNoReplace(const fs::path& source,
                            const fs::path& destination,
                            std::string& errorMessage) {
    WinHandle sourceHandle(CreateFileW(
        source.c_str(), DELETE | FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (sourceHandle.get() == INVALID_HANDLE_VALUE) {
        errorMessage = "unable to open home move source (error " +
                       std::to_string(GetLastError()) + ")";
        return false;
    }

    FILE_ATTRIBUTE_TAG_INFO sourceInfo{};
    if (!GetFileInformationByHandleEx(sourceHandle.get(), FileAttributeTagInfo,
                                      &sourceInfo, sizeof(sourceInfo))) {
        errorMessage = "unable to inspect home move source (error " +
                       std::to_string(GetLastError()) + ")";
        return false;
    }
    if ((sourceInfo.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
        (sourceInfo.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        errorMessage = "home move source must be a non-reparse directory";
        return false;
    }
    if (!MatchesFinalPath(sourceHandle.get(), source, errorMessage)) {
        return false;
    }

    const fs::path destinationParent = destination.parent_path();
    WinHandle parentHandle(CreateFileW(
        destinationParent.c_str(), FILE_ADD_FILE | FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (parentHandle.get() == INVALID_HANDLE_VALUE) {
        errorMessage = "unable to open home move destination directory (error " +
                       std::to_string(GetLastError()) + ")";
        return false;
    }

    FILE_ATTRIBUTE_TAG_INFO parentInfo{};
    if (!GetFileInformationByHandleEx(parentHandle.get(), FileAttributeTagInfo,
                                      &parentInfo, sizeof(parentInfo))) {
        errorMessage = "unable to inspect home move destination directory "
                       "(error " +
                       std::to_string(GetLastError()) + ")";
        return false;
    }
    if ((parentInfo.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
        (parentInfo.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        errorMessage = "home move destination parent must be a non-reparse directory";
        return false;
    }
    if (!MatchesFinalPath(parentHandle.get(), destinationParent,
                          errorMessage)) {
        return false;
    }

    const std::wstring destinationName = destination.filename().native();
    if (destinationName.empty() ||
        destinationName.size() >
            (std::numeric_limits<DWORD>::max() / sizeof(wchar_t))) {
        errorMessage = "home move destination name is invalid";
        return false;
    }
    const size_t nameBytes = destinationName.size() * sizeof(wchar_t);
    std::vector<BYTE> renameBuffer(offsetof(FILE_RENAME_INFO, FileName) +
                                   nameBytes);
    auto* renameInfo =
        reinterpret_cast<FILE_RENAME_INFO*>(renameBuffer.data());
    renameInfo->ReplaceIfExists = FALSE;
    renameInfo->RootDirectory = parentHandle.get();
    renameInfo->FileNameLength = static_cast<DWORD>(nameBytes);
    std::memcpy(renameInfo->FileName, destinationName.data(), nameBytes);
    if (!SetFileInformationByHandle(
            sourceHandle.get(), FileRenameInfo, renameInfo,
            static_cast<DWORD>(renameBuffer.size()))) {
        errorMessage = "unable to move home directory (error " +
                       std::to_string(GetLastError()) + ")";
        return false;
    }
    return true;
}

bool ValidateHomeMove(const std::wstring& oldHome,
                      const std::wstring& newHome, fs::path& source,
                      fs::path& destination, std::string& errorMessage) {
    const fs::path rawSource(oldHome);
    const fs::path rawDestination(newHome);
    if (HasParentTraversal(rawSource) || HasParentTraversal(rawDestination)) {
        errorMessage = "path traversal is not allowed";
        return false;
    }
    source = rawSource.lexically_normal();
    destination = rawDestination.lexically_normal();
    if (!IsDriveAbsolutePath(source) || !IsDriveAbsolutePath(destination) ||
        source == source.root_path() ||
        destination == destination.root_path()) {
        errorMessage = "moving a home directory requires non-root local drive paths";
        return false;
    }
    const bool samePath = SameName(source.native(), destination.native());
    if (!SameName(source.root_name().native(),
                  destination.root_name().native())) {
        errorMessage = "home moves across volumes are not supported";
        return false;
    }
    if (!samePath && (IsSameOrChildPath(source, destination) ||
                      IsSameOrChildPath(destination, source))) {
        errorMessage = "source and destination home paths cannot overlap";
        return false;
    }

    std::vector<ProtectedPath> protectedPaths;
    if (!GetProtectedPaths(protectedPaths, errorMessage)) {
        return false;
    }
    if (IsProtectedPath(source, protectedPaths) ||
        IsProtectedPath(destination, protectedPaths)) {
        errorMessage = "home moves involving protected Windows directories are not allowed";
        return false;
    }
    if (!CheckExistingDirectoryPath(source, true, errorMessage) ||
        !CheckExistingDirectoryPath(destination.parent_path(), true,
                                    errorMessage)) {
        return false;
    }
    if (samePath) {
        return true;
    }

    const DWORD destinationAttributes =
        GetFileAttributesW(destination.c_str());
    if (destinationAttributes != INVALID_FILE_ATTRIBUTES) {
        errorMessage = "home move destination already exists";
        return false;
    }
    const DWORD destinationStatus = GetLastError();
    if (destinationStatus != ERROR_FILE_NOT_FOUND &&
        destinationStatus != ERROR_PATH_NOT_FOUND) {
        errorMessage = "unable to inspect home move destination (error " +
                       std::to_string(destinationStatus) + ")";
        return false;
    }
    return true;
}

bool RollbackAddedGroups(const std::wstring& qualifiedUser,
                         const std::vector<std::wstring>& groups) {
    bool succeeded = true;
    LOCALGROUP_MEMBERS_INFO_3 memberInfo{};
    memberInfo.lgrmi3_domainandname =
        const_cast<LPWSTR>(qualifiedUser.c_str());
    for (const std::wstring& group : groups) {
        const NET_API_STATUS status = NetLocalGroupDelMembers(
            nullptr, group.c_str(), 3,
            reinterpret_cast<LPBYTE>(&memberInfo), 1);
        if (status != NERR_Success &&
            status != ERROR_MEMBER_NOT_IN_ALIAS) {
            succeeded = false;
        }
    }
    return succeeded;
}

bool RollbackRemovedGroups(const std::wstring& qualifiedUser,
                           const std::vector<std::wstring>& groups) {
    bool succeeded = true;
    LOCALGROUP_MEMBERS_INFO_3 memberInfo{};
    memberInfo.lgrmi3_domainandname =
        const_cast<LPWSTR>(qualifiedUser.c_str());
    for (const std::wstring& group : groups) {
        const NET_API_STATUS status = NetLocalGroupAddMembers(
            nullptr, group.c_str(), 3,
            reinterpret_cast<LPBYTE>(&memberInfo), 1);
        if (status != NERR_Success && status != ERROR_MEMBER_IN_ALIAS) {
            succeeded = false;
        }
    }
    return succeeded;
}

}  // namespace

bool WindowsAccountModifier::ModifyAccount(const ModOptions& opt,
                                          std::string& errorMessage) {
    errorMessage.clear();
    if (!opt.newLogin.has_value() && !opt.comment.has_value() &&
        !opt.fullName.has_value() && !opt.homeDir.has_value() &&
        !opt.password.has_value() && !opt.primaryGroup.has_value() &&
        !opt.supplementaryGroupsSpecified && !opt.lockAccount.has_value() &&
        !opt.passwordNeverExpires.has_value() &&
        !opt.mustChangePassword.has_value()) {
        errorMessage = "no account modifications were requested";
        return false;
    }
    std::wstring username;
    if (!ConvertInput(opt.username, username, errorMessage) ||
        !IsValidAccountName(username)) {
        if (errorMessage.empty()) {
            errorMessage = "login name is invalid for a local Windows account";
        }
        return false;
    }
    if (opt.appendGroups && !opt.supplementaryGroupsSpecified &&
        !opt.primaryGroup.has_value()) {
        errorMessage = "--append requires a group list";
        return false;
    }
    if (opt.moveHome && !opt.homeDir.has_value()) {
        errorMessage = "--move-home requires --home-dir";
        return false;
    }
    if (opt.mustChangePassword.value_or(false) &&
        opt.passwordNeverExpires.value_or(false)) {
        errorMessage =
            "forcing a password change conflicts with --never-expires";
        return false;
    }

    std::wstring comment;
    std::wstring fullName;
    std::wstring newHome;
    std::wstring newLogin;
    if ((opt.comment.has_value() &&
         !ConvertInput(*opt.comment, comment, errorMessage)) ||
        (opt.fullName.has_value() &&
         !ConvertInput(*opt.fullName, fullName, errorMessage)) ||
        (opt.homeDir.has_value() &&
         !ConvertInput(*opt.homeDir, newHome, errorMessage)) ||
        (opt.newLogin.has_value() &&
         !ConvertInput(*opt.newLogin, newLogin, errorMessage))) {
        return false;
    }
    if (opt.newLogin.has_value() && !IsValidAccountName(newLogin)) {
        errorMessage = "new login name is invalid for a local Windows account";
        return false;
    }
    if (opt.homeDir.has_value() && HasControlCharacters(newHome)) {
        errorMessage = "home directory contains control characters";
        return false;
    }
    if (opt.password.has_value() && opt.password->empty()) {
        errorMessage = "password cannot be empty";
        return false;
    }

    std::unique_ptr<USER_INFO_2, NetApiBufferDeleter> userInfo;
    LPBYTE rawUserInfo = nullptr;
    NET_API_STATUS status = NetUserGetInfo(
        nullptr, username.c_str(), 2, &rawUserInfo);
    userInfo.reset(reinterpret_cast<USER_INFO_2*>(rawUserInfo));
    if (status != NERR_Success) {
        errorMessage = FormatNetError(status);
        return false;
    }

    if (opt.newLogin.has_value() && !SameName(username, newLogin)) {
        LPBYTE existingBuffer = nullptr;
        const NET_API_STATUS existingStatus =
            NetUserGetInfo(nullptr, newLogin.c_str(), 0, &existingBuffer);
        if (existingBuffer != nullptr) {
            NetApiBufferFree(existingBuffer);
        }
        if (existingStatus == NERR_Success) {
            errorMessage = "new login name already exists";
            return false;
        }
        if (existingStatus != NERR_UserNotFound) {
            errorMessage = "unable to verify new login name: " +
                           FormatNetError(existingStatus);
            return false;
        }
    }

    const std::wstring oldHome =
        userInfo->usri2_home_dir == nullptr ? L""
                                             : userInfo->usri2_home_dir;
    fs::path sourceHome;
    fs::path destinationHome;
    if (opt.moveHome) {
        if (oldHome.empty() || newHome.empty()) {
            errorMessage = "--move-home requires an existing home directory and a destination";
            return false;
        }
        if (!ValidateHomeMove(oldHome, newHome, sourceHome,
                              destinationHome, errorMessage)) {
            return false;
        }
        if (!SameName(sourceHome.native(), destinationHome.native()) &&
            !MoveDirectoryNoReplace(sourceHome, destinationHome,
                                    errorMessage)) {
            return false;
        }
    }

    bool infoChanged = false;
    if (opt.comment.has_value()) {
        userInfo->usri2_comment = const_cast<LPWSTR>(comment.c_str());
        infoChanged = true;
    }
    if (opt.fullName.has_value()) {
        userInfo->usri2_full_name = const_cast<LPWSTR>(fullName.c_str());
        infoChanged = true;
    }
    if (opt.homeDir.has_value()) {
        userInfo->usri2_home_dir = const_cast<LPWSTR>(newHome.c_str());
        infoChanged = true;
    }
    if (opt.lockAccount.has_value()) {
        if (*opt.lockAccount) {
            userInfo->usri2_flags |= UF_ACCOUNTDISABLE;
        } else {
            userInfo->usri2_flags &= ~UF_ACCOUNTDISABLE;
        }
        infoChanged = true;
    }
    if (opt.passwordNeverExpires.has_value()) {
        if (*opt.passwordNeverExpires) {
            userInfo->usri2_flags |= UF_DONT_EXPIRE_PASSWD;
        } else {
            userInfo->usri2_flags &= ~UF_DONT_EXPIRE_PASSWD;
        }
        infoChanged = true;
    }
    if (opt.mustChangePassword.has_value()) {
        if (*opt.mustChangePassword) {
            userInfo->usri2_flags |= UF_PASSWORD_EXPIRED;
        } else {
            userInfo->usri2_flags &= ~UF_PASSWORD_EXPIRED;
        }
        infoChanged = true;
    }

    if (infoChanged) {
        DWORD parameterError = 0;
        status = NetUserSetInfo(
            nullptr, username.c_str(), 2,
            reinterpret_cast<LPBYTE>(userInfo.get()), &parameterError);
        if (status != NERR_Success) {
            if (opt.moveHome &&
                !SameName(sourceHome.native(), destinationHome.native()) &&
                !MoveDirectoryNoReplace(destinationHome, sourceHome,
                                        errorMessage)) {
                const std::string rollbackError = errorMessage;
                errorMessage =
                    "account update failed and the home directory could not "
                    "be moved back (NetAPI " +
                    std::to_string(status) + ", rollback " +
                    rollbackError + ")";
            } else {
                errorMessage = "unable to update account information: " +
                               FormatNetError(status);
            }
            if (parameterError != 0) {
                errorMessage += " (invalid parameter " +
                                std::to_string(parameterError) + ")";
            }
            return false;
        }
    }

    if (opt.password.has_value()) {
        std::wstring password;
        if (!ConvertInput(*opt.password, password, errorMessage)) {
            errorMessage = "unable to convert password: " + errorMessage;
            return false;
        }
        WipingWideString passwordWiper{password};
        USER_INFO_1003 passwordInfo{};
        passwordInfo.usri1003_password =
            const_cast<LPWSTR>(password.c_str());
        status = NetUserSetInfo(
            nullptr, username.c_str(), 1003,
            reinterpret_cast<LPBYTE>(&passwordInfo), nullptr);
        if (status != NERR_Success) {
            errorMessage = "account details were updated, but the password "
                           "could not be changed: " +
                           FormatNetError(status);
            return false;
        }
    }

    if ((opt.supplementaryGroupsSpecified || opt.primaryGroup.has_value()) &&
        !UpdateGroups(opt, errorMessage)) {
        errorMessage = "account details were updated, but group modification "
                       "failed: " +
                       errorMessage;
        return false;
    }

    if (opt.newLogin.has_value() && !SameName(username, newLogin)) {
        LPBYTE existingBuffer = nullptr;
        const NET_API_STATUS existingStatus =
            NetUserGetInfo(nullptr, newLogin.c_str(), 0, &existingBuffer);
        if (existingBuffer != nullptr) {
            NetApiBufferFree(existingBuffer);
        }
        if (existingStatus == NERR_Success) {
            errorMessage =
                "account details were updated, but the new login already exists";
            return false;
        }
        if (existingStatus != NERR_UserNotFound) {
            errorMessage =
                "account details were updated, but the new login could not "
                "be checked: " +
                FormatNetError(existingStatus);
            return false;
        }

        USER_INFO_0 renameInfo{};
        renameInfo.usri0_name = const_cast<LPWSTR>(newLogin.c_str());
        status = NetUserSetInfo(
            nullptr, username.c_str(), 0,
            reinterpret_cast<LPBYTE>(&renameInfo), nullptr);
        if (status != NERR_Success) {
            errorMessage = "account details were updated, but the login could "
                           "not be renamed: " +
                           FormatNetError(status);
            return false;
        }
    }

    return true;
}

bool WindowsAccountModifier::UpdateGroups(const ModOptions& opt,
                                         std::string& errorMessage) {
    std::wstring username;
    if (!ConvertInput(opt.username, username, errorMessage)) {
        return false;
    }
    std::wstring computerName;
    if (!GetLocalComputerName(computerName, errorMessage)) {
        return false;
    }
    const std::wstring qualifiedUser = computerName + L"\\" + username;

    std::vector<std::wstring> desiredGroups;
    if (opt.primaryGroup.has_value()) {
        std::wstring group;
        if (!ConvertInput(*opt.primaryGroup, group, errorMessage) ||
            !IsValidGroupName(group)) {
            if (errorMessage.empty()) {
                errorMessage = "group name is invalid";
            }
            return false;
        }
        AddUniqueName(desiredGroups, group);
    }
    for (const std::string& input : opt.supplementaryGroups) {
        std::wstring group;
        if (!ConvertInput(input, group, errorMessage) ||
            !IsValidGroupName(group)) {
            if (errorMessage.empty()) {
                errorMessage = "group name is invalid";
            }
            return false;
        }
        AddUniqueName(desiredGroups, group);
    }
    for (const std::wstring& group : desiredGroups) {
        LOCALGROUP_INFO_0* groupInfo = nullptr;
        const NET_API_STATUS groupStatus = NetLocalGroupGetInfo(
            nullptr, group.c_str(), 0,
            reinterpret_cast<LPBYTE*>(&groupInfo));
        if (groupInfo != nullptr) {
            NetApiBufferFree(groupInfo);
        }
        if (groupStatus != NERR_Success) {
            errorMessage = "unable to verify local group '" +
                           std::string(group.begin(), group.end()) +
                           "': " + FormatNetError(groupStatus);
            return false;
        }
    }

    std::vector<std::wstring> existingGroups;
    if (opt.supplementaryGroupsSpecified && !opt.appendGroups) {
        LPLOCALGROUP_USERS_INFO_0 rawGroups = nullptr;
        DWORD entriesRead = 0;
        DWORD totalEntries = 0;
        const NET_API_STATUS groupStatus = NetUserGetLocalGroups(
            nullptr, username.c_str(), 0, 0,
            reinterpret_cast<LPBYTE*>(&rawGroups), MAX_PREFERRED_LENGTH,
            &entriesRead, &totalEntries);
        std::unique_ptr<LOCALGROUP_USERS_INFO_0, NetApiBufferDeleter> groups(
            rawGroups);
        if (groupStatus != NERR_Success) {
            errorMessage = "unable to enumerate existing local group "
                           "memberships: " +
                           FormatNetError(groupStatus);
            return false;
        }
        for (DWORD i = 0; i < entriesRead; ++i) {
            existingGroups.emplace_back(groups.get()[i].lgrui0_name);
        }
    }

    std::vector<std::wstring> addedGroups;
    LOCALGROUP_MEMBERS_INFO_3 memberInfo{};
    memberInfo.lgrmi3_domainandname =
        const_cast<LPWSTR>(qualifiedUser.c_str());
    for (const std::wstring& group : desiredGroups) {
        const NET_API_STATUS status = NetLocalGroupAddMembers(
            nullptr, group.c_str(), 3,
            reinterpret_cast<LPBYTE>(&memberInfo), 1);
        if (status == ERROR_MEMBER_IN_ALIAS) {
            continue;
        }
        if (status != NERR_Success) {
            const bool rolledBack =
                RollbackAddedGroups(qualifiedUser, addedGroups);
            errorMessage = "unable to add account to local group: " +
                           FormatNetError(status);
            if (!rolledBack) {
                errorMessage += "; rollback of earlier additions failed";
            }
            return false;
        }
        addedGroups.push_back(group);
    }

    std::vector<std::wstring> removedGroups;
    for (const std::wstring& group : existingGroups) {
        bool isUsersGroup = false;
        if (!IsBuiltinUsersGroup(group, computerName, isUsersGroup,
                                 errorMessage)) {
            if (!RollbackAddedGroups(qualifiedUser, addedGroups)) {
                errorMessage += "; rollback of group additions failed";
            }
            return false;
        }
        if (isUsersGroup || ContainsName(desiredGroups, group)) {
            continue;
        }
        const NET_API_STATUS status = NetLocalGroupDelMembers(
            nullptr, group.c_str(), 3,
            reinterpret_cast<LPBYTE>(&memberInfo), 1);
        if (status == ERROR_MEMBER_NOT_IN_ALIAS) {
            continue;
        }
        if (status != NERR_Success) {
            const bool restored =
                RollbackRemovedGroups(qualifiedUser, removedGroups);
            const bool additionsRemoved =
                RollbackAddedGroups(qualifiedUser, addedGroups);
            errorMessage = "unable to remove account from local group: " +
                           FormatNetError(status);
            if (!restored || !additionsRemoved) {
                errorMessage += "; rollback of group changes was incomplete";
            }
            return false;
        }
        removedGroups.push_back(group);
    }
    return true;
}
