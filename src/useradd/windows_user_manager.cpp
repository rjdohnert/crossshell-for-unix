#include "windows_user_manager.hpp"

#include "string_utils.hpp"

#include <aclapi.h>
#include <lmerr.h>
#include <array>

namespace {

bool HasControlCharacters(std::wstring_view value) {
    return std::any_of(value.begin(), value.end(), [](wchar_t character) {
        return character < L' ' || character == 0x7f;
    });
}

bool IsValidLocalName(std::wstring_view name, size_t maximumLength) {
    constexpr std::wstring_view forbidden = L"\\/[]:;|=,+*?<>\"";
    if (name.empty() || name.size() > maximumLength ||
        name.back() == L'.' || name.back() == L' ' ||
        HasControlCharacters(name) ||
        name.find_first_of(forbidden) != std::wstring_view::npos) {
        return false;
    }
    return true;
}

bool SameName(std::wstring_view left, std::wstring_view right) {
    return left.size() <= static_cast<size_t>(INT_MAX) &&
           right.size() <= static_cast<size_t>(INT_MAX) &&
           CompareStringOrdinal(left.data(), static_cast<int>(left.size()),
                                right.data(), static_cast<int>(right.size()),
                                TRUE) == CSTR_EQUAL;
}

bool AddUniqueGroup(std::vector<std::wstring>& groups,
                    const std::wstring& group) {
    if (std::any_of(groups.begin(), groups.end(),
                    [&group](const std::wstring& existing) {
                        return SameName(existing, group);
                    })) {
        return false;
    }
    groups.push_back(group);
    return true;
}

std::wstring Win32ErrorText(DWORD error) {
    LPWSTR message = nullptr;
    const DWORD length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
            FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, error, 0, reinterpret_cast<LPWSTR>(&message), 0, nullptr);
    std::wstring result = length != 0 && message != nullptr
                              ? StringUtils::Trim(
                                    std::wstring_view(message, length))
                              : L"Windows error " + std::to_wstring(error);
    if (message != nullptr) {
        LocalFree(message);
    }
    return result;
}

bool GetLocalAccountName(const std::wstring& username,
                         std::wstring& qualifiedName,
                         std::wstring& error) {
    std::array<wchar_t, MAX_COMPUTERNAME_LENGTH + 1> computerName{};
    DWORD length = static_cast<DWORD>(computerName.size());
    if (!GetComputerNameW(computerName.data(), &length)) {
        error = L"Unable to determine the local computer name: " +
                Win32ErrorText(GetLastError());
        return false;
    }
    qualifiedName.assign(computerName.data(), length);
    qualifiedName.push_back(L'\\');
    qualifiedName.append(username);
    return true;
}

bool GetAccountSid(const std::wstring& username, std::vector<BYTE>& sid,
                   std::wstring& error) {
    std::wstring accountName;
    if (!GetLocalAccountName(username, accountName, error)) {
        return false;
    }

    DWORD sidSize = 0;
    DWORD domainSize = 0;
    SID_NAME_USE nameUse{};
    SetLastError(ERROR_SUCCESS);
    const BOOL querySucceeded =
        LookupAccountNameW(nullptr, accountName.c_str(), nullptr, &sidSize,
                           nullptr, &domainSize, &nameUse);
    const DWORD queryError = GetLastError();
    if (querySucceeded || queryError != ERROR_INSUFFICIENT_BUFFER ||
        sidSize == 0) {
        error = L"Unable to resolve the new account SID: " +
                Win32ErrorText(querySucceeded ? ERROR_INVALID_DATA
                                              : queryError);
        return false;
    }

    sid.resize(sidSize);
    std::vector<wchar_t> domain(domainSize);
    if (!LookupAccountNameW(nullptr, accountName.c_str(), sid.data(), &sidSize,
                            domain.empty() ? nullptr : domain.data(),
                            &domainSize, &nameUse)) {
        error = L"Unable to resolve the new account SID: " +
                Win32ErrorText(GetLastError());
        sid.clear();
        return false;
    }
    sid.resize(sidSize);
    return true;
}

bool GetBuiltinUsersGroupName(std::wstring& groupName,
                              std::wstring& error) {
    std::array<BYTE, SECURITY_MAX_SID_SIZE> sid{};
    DWORD sidSize = static_cast<DWORD>(sid.size());
    if (!CreateWellKnownSid(WinBuiltinUsersSid, nullptr, sid.data(),
                            &sidSize)) {
        error = L"Unable to resolve the built-in Users group: " +
                Win32ErrorText(GetLastError());
        return false;
    }

    DWORD nameSize = 0;
    DWORD domainSize = 0;
    SID_NAME_USE nameUse{};
    SetLastError(ERROR_SUCCESS);
    const BOOL querySucceeded =
        LookupAccountSidW(nullptr, sid.data(), nullptr, &nameSize, nullptr,
                          &domainSize, &nameUse);
    const DWORD queryError = GetLastError();
    if (querySucceeded || queryError != ERROR_INSUFFICIENT_BUFFER ||
        nameSize == 0) {
        error = L"Unable to resolve the built-in Users group: " +
                Win32ErrorText(querySucceeded ? ERROR_INVALID_DATA
                                              : queryError);
        return false;
    }

    std::vector<wchar_t> name(nameSize);
    std::vector<wchar_t> domain(domainSize);
    if (!LookupAccountSidW(nullptr, sid.data(), name.data(), &nameSize,
                           domain.empty() ? nullptr : domain.data(),
                           &domainSize, &nameUse)) {
        error = L"Unable to resolve the built-in Users group: " +
                Win32ErrorText(GetLastError());
        return false;
    }
    groupName.assign(name.data(), nameSize);
    return true;
}

bool BuildHomeAcl(PSID userSid, bool directory, PACL& acl,
                  std::wstring& error) {
    std::array<BYTE, SECURITY_MAX_SID_SIZE> administratorsSid{};
    DWORD administratorsSidSize =
        static_cast<DWORD>(administratorsSid.size());
    std::array<BYTE, SECURITY_MAX_SID_SIZE> systemSid{};
    DWORD systemSidSize = static_cast<DWORD>(systemSid.size());
    if (!CreateWellKnownSid(WinBuiltinAdministratorsSid, nullptr,
                            administratorsSid.data(),
                            &administratorsSidSize) ||
        !CreateWellKnownSid(WinLocalSystemSid, nullptr, systemSid.data(),
                            &systemSidSize)) {
        error = L"Unable to create the home-directory security principals: " +
                Win32ErrorText(GetLastError());
        return false;
    }

    PSID trustees[] = {userSid, administratorsSid.data(), systemSid.data()};
    EXPLICIT_ACCESSW access[3]{};
    for (size_t i = 0; i < std::size(access); ++i) {
        access[i].grfAccessPermissions = FILE_ALL_ACCESS;
        access[i].grfAccessMode = SET_ACCESS;
        access[i].grfInheritance = directory
                                      ? SUB_CONTAINERS_AND_OBJECTS_INHERIT
                                      : NO_INHERITANCE;
        access[i].Trustee.TrusteeForm = TRUSTEE_IS_SID;
        access[i].Trustee.TrusteeType = TRUSTEE_IS_UNKNOWN;
        access[i].Trustee.ptstrName =
            static_cast<LPWSTR>(trustees[i]);
    }

    const DWORD status = SetEntriesInAclW(
        static_cast<ULONG>(std::size(access)), access, nullptr, &acl);
    if (status != ERROR_SUCCESS) {
        error = L"Unable to create the home-directory ACL: " +
                Win32ErrorText(status);
        return false;
    }
    return true;
}

bool ApplyHomeAcl(const fs::path& path, PSID userSid, bool directory,
                  std::wstring& error) {
    PACL acl = nullptr;
    if (!BuildHomeAcl(userSid, directory, acl, error)) {
        return false;
    }

    const DWORD status = SetNamedSecurityInfoW(
        const_cast<LPWSTR>(path.c_str()), SE_FILE_OBJECT,
        DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
        nullptr, nullptr, acl, nullptr);
    LocalFree(acl);
    if (status != ERROR_SUCCESS) {
        error = L"Unable to secure " + path.native() + L": " +
                Win32ErrorText(status);
        return false;
    }
    return true;
}

bool IsLocalAbsolutePath(const fs::path& path) {
    const std::wstring native = path.native();
    if (!path.is_absolute() || native.size() < 3 ||
        native[1] != L':' || (native[2] != L'\\' && native[2] != L'/') ||
        native.rfind(L"\\\\", 0) == 0) {
        return false;
    }
    for (const fs::path& component : path) {
        if (component == L"..") {
            return false;
        }
    }
    return true;
}

bool HasReparsePointInExistingPath(const fs::path& path,
                                   std::wstring& error) {
    fs::path current = path.root_path();
    auto component = path.begin();
    if (component != path.end()) {
        ++component;
    }
    for (; component != path.end(); ++component) {
        current /= *component;
        const DWORD attributes = GetFileAttributesW(current.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            const DWORD status = GetLastError();
            if (status == ERROR_FILE_NOT_FOUND ||
                status == ERROR_PATH_NOT_FOUND) {
                return true;
            }
            error = L"Unable to inspect " + current.native() + L": " +
                    Win32ErrorText(status);
            return false;
        }
        if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
            error = L"Paths containing reparse points are not supported: " +
                    current.native();
            return false;
        }
    }
    return true;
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

bool ValidateHomePath(const UserAccount& user, fs::path& homePath,
                      std::wstring& error) {
    if (!user.createHomeDir) {
        return true;
    }
    homePath = fs::path(user.homeDir).lexically_normal();
    if (!IsLocalAbsolutePath(homePath) ||
        homePath == homePath.root_path()) {
        error = L"Home directory must be a non-root absolute local drive path.";
        return false;
    }
    if (!HasReparsePointInExistingPath(homePath.parent_path(), error)) {
        return false;
    }

    std::error_code fsError;
    if (fs::exists(homePath, fsError)) {
        error = L"Home directory already exists: " + homePath.native();
        return false;
    }
    if (fsError) {
        error = L"Unable to inspect the home-directory path (error " +
                std::to_wstring(fsError.value()) + L").";
        return false;
    }
    return true;
}

bool ValidateSkeletonPath(const UserAccount& user, const fs::path& homePath,
                          fs::path& skeletonPath, std::wstring& error) {
    if (user.skeletonDir.empty()) {
        return true;
    }
    skeletonPath = fs::path(user.skeletonDir).lexically_normal();
    if (!IsLocalAbsolutePath(skeletonPath)) {
        error = L"Skeleton directory must be an absolute local drive path.";
        return false;
    }

    const DWORD attributes = GetFileAttributesW(skeletonPath.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        error = L"Unable to inspect the skeleton directory: " +
                Win32ErrorText(GetLastError());
        return false;
    }
    if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 ||
        (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        error = L"Skeleton directory must be a real directory, not a reparse point.";
        return false;
    }
    if (IsSameOrChildPath(skeletonPath, homePath)) {
        error = L"Skeleton directory cannot contain the new home directory.";
        return false;
    }
    return true;
}

bool CopySkeleton(const fs::path& source, const fs::path& destination,
                  PSID userSid, std::wstring& error) {
    std::error_code fsError;
    fs::recursive_directory_iterator iterator(
        source, fs::directory_options::none, fsError);
    const fs::recursive_directory_iterator end;
    if (fsError) {
        error = L"Unable to read the skeleton directory (error " +
                std::to_wstring(fsError.value()) + L").";
        return false;
    }

    while (iterator != end) {
        if (fsError) {
            error = L"Unable to enumerate the skeleton directory (error " +
                    std::to_wstring(fsError.value()) + L").";
            return false;
        }
        const fs::path sourceEntry = iterator->path();
        const DWORD attributes = GetFileAttributesW(sourceEntry.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            error = L"Unable to inspect a skeleton entry: " +
                    Win32ErrorText(GetLastError());
            return false;
        }
        if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
            error = L"Skeleton directories cannot contain reparse points.";
            return false;
        }

        const fs::path relative = sourceEntry.lexically_relative(source);
        if (relative.empty() || *relative.begin() == L"..") {
            error = L"Skeleton entry resolves outside the skeleton directory.";
            return false;
        }
        const fs::path destinationEntry = destination / relative;
        const bool isDirectory =
            (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (isDirectory) {
            fs::create_directories(destinationEntry, fsError);
            if (fsError) {
                error = L"Unable to create a home-directory entry (error " +
                        std::to_wstring(fsError.value()) + L").";
                return false;
            }
        } else {
            const fs::file_status status = fs::symlink_status(sourceEntry, fsError);
            if (fsError || !fs::is_regular_file(status)) {
                error = L"Skeleton entries must be regular files or directories.";
                return false;
            }
            fs::copy_file(sourceEntry, destinationEntry,
                          fs::copy_options::none, fsError);
            if (fsError) {
                error = L"Unable to copy a skeleton file (error " +
                        std::to_wstring(fsError.value()) + L").";
                return false;
            }
        }
        if (!ApplyHomeAcl(destinationEntry, userSid, isDirectory, error)) {
            return false;
        }
        iterator.increment(fsError);
    }
    if (fsError) {
        error = L"Unable to enumerate the skeleton directory (error " +
                std::to_wstring(fsError.value()) + L").";
        return false;
    }
    return true;
}

int ApiFailureStatus(NET_API_STATUS status) {
    if (status == ERROR_ACCESS_DENIED || status == ERROR_NOT_ENOUGH_MEMORY ||
        status == ERROR_INVALID_HANDLE) {
        return 4;
    }
    return 1;
}

}  // namespace

int WindowsUserManager::CreateAccount(const UserAccount& user,
                                      std::wstring& errorMessage) {
    if (!IsValidLocalName(user.username, UNLEN)) {
        errorMessage = L"Login name is empty, too long, or contains characters "
                       L"not supported by Windows local accounts.";
        return 2;
    }
    if (user.password.size() > PWLEN ||
        user.password.find(L'\0') != std::wstring::npos) {
        errorMessage = L"Password exceeds the supported length or contains a NUL.";
        return 2;
    }
    if (user.password.empty() && !user.accountDisabled) {
        errorMessage = L"A non-disabled account requires a password.";
        return 2;
    }
    if (user.mustChangePassword && user.passwordNeverExpires) {
        errorMessage =
            L"Password change at next logon conflicts with never-expiring passwords.";
        return 2;
    }
    if (user.primaryGroup.empty() ||
        !IsValidLocalName(user.primaryGroup, GNLEN)) {
        errorMessage = L"Primary local group name is invalid.";
        return 2;
    }
    if (user.comment.find(L'\0') != std::wstring::npos ||
        user.fullName.find(L'\0') != std::wstring::npos) {
        errorMessage = L"Account text fields cannot contain NUL characters.";
        return 2;
    }
    for (const std::wstring& group : user.supplementaryGroups) {
        if (!IsValidLocalName(group, GNLEN)) {
            errorMessage = L"Supplementary local group name is invalid.";
            return 2;
        }
    }
    if (!user.skeletonDir.empty() && !user.createHomeDir) {
        errorMessage = L"Skeleton files require home-directory creation.";
        return 2;
    }

    fs::path homePath;
    if (user.createHomeDir && user.homeDir.empty()) {
        errorMessage = L"Home-directory creation was requested without a path.";
        return 2;
    }
    if (!ValidateHomePath(user, homePath, errorMessage)) {
        return 2;
    }
    fs::path skeletonPath;
    if (!ValidateSkeletonPath(user, homePath, skeletonPath, errorMessage)) {
        return 2;
    }

    std::wstring usersGroupName;
    if (!GetBuiltinUsersGroupName(usersGroupName, errorMessage)) {
        return 4;
    }
    std::wstring primaryGroup = user.primaryGroup;
    if (SameName(primaryGroup, L"Users")) {
        primaryGroup = usersGroupName;
    }

    std::vector<std::wstring> groups;
    AddUniqueGroup(groups, usersGroupName);
    AddUniqueGroup(groups, primaryGroup);
    for (const std::wstring& group : user.supplementaryGroups) {
        AddUniqueGroup(groups,
                       SameName(group, L"Users") ? usersGroupName : group);
    }

    for (const std::wstring& group : groups) {
        LOCALGROUP_INFO_0* groupInfo = nullptr;
        const NET_API_STATUS status =
            NetLocalGroupGetInfo(nullptr, group.c_str(), 0,
                                 reinterpret_cast<LPBYTE*>(&groupInfo));
        if (groupInfo != nullptr) {
            NetApiBufferFree(groupInfo);
        }
        if (status == NERR_GroupNotFound) {
            errorMessage = L"Local group does not exist: " +
                           StringUtils::SafeText(group);
            return 2;
        }
        if (status != NERR_Success) {
            errorMessage = L"Unable to verify local group " +
                           StringUtils::SafeText(group) + L": " +
                           FormatNetError(status);
            return ApiFailureStatus(status);
        }
    }

    if (user.createUserGroup) {
        LOCALGROUP_INFO_0* groupInfo = nullptr;
        const NET_API_STATUS status =
            NetLocalGroupGetInfo(nullptr, user.username.c_str(), 0,
                                 reinterpret_cast<LPBYTE*>(&groupInfo));
        if (groupInfo != nullptr) {
            NetApiBufferFree(groupInfo);
        }
        if (status == NERR_Success) {
            errorMessage = L"A local group with the login name already exists.";
            return 1;
        }
        if (status != NERR_GroupNotFound) {
            errorMessage = L"Unable to verify same-name local group: " +
                           FormatNetError(status);
            return ApiFailureStatus(status);
        }
    }

    USER_INFO_2 userInfo{};
    const std::wstring homeDirectory =
        user.createHomeDir ? homePath.native() : user.homeDir;
    userInfo.usri2_name = const_cast<LPWSTR>(user.username.c_str());
    userInfo.usri2_password = const_cast<LPWSTR>(user.password.c_str());
    userInfo.usri2_priv = USER_PRIV_USER;
    userInfo.usri2_home_dir = homeDirectory.empty()
                                  ? nullptr
                                  : const_cast<LPWSTR>(homeDirectory.c_str());
    userInfo.usri2_comment =
        user.comment.empty() ? nullptr : const_cast<LPWSTR>(user.comment.c_str());
    userInfo.usri2_full_name = user.fullName.empty()
                                   ? nullptr
                                   : const_cast<LPWSTR>(user.fullName.c_str());
    userInfo.usri2_flags = UF_SCRIPT | UF_NORMAL_ACCOUNT | UF_ACCOUNTDISABLE;
    if (user.passwordNeverExpires) {
        userInfo.usri2_flags |= UF_DONT_EXPIRE_PASSWD;
    }
    if (user.mustChangePassword) {
        userInfo.usri2_flags |= UF_PASSWORD_EXPIRED;
    }
    userInfo.usri2_acct_expires = user.accountExpires;
    userInfo.usri2_max_storage = USER_MAXSTORAGE_UNLIMITED;

    DWORD parameterError = 0;
    NET_API_STATUS status = NetUserAdd(
        nullptr, 2, reinterpret_cast<LPBYTE>(&userInfo), &parameterError);
    if (status != NERR_Success) {
        errorMessage = FormatNetError(status);
        if (parameterError != 0) {
            errorMessage += L" (invalid parameter " +
                            std::to_wstring(parameterError) + L")";
        }
        return ApiFailureStatus(status);
    }

    bool privateGroupCreated = false;
    bool homeCreated = false;
    std::vector<BYTE> userSid;
    const auto rollback = [&](int result, std::wstring message) {
        std::vector<std::wstring> rollbackErrors;
        const NET_API_STATUS deleteUserStatus =
            NetUserDel(nullptr, user.username.c_str());
        if (deleteUserStatus != NERR_Success) {
            rollbackErrors.push_back(L"account removal failed: " +
                                     FormatNetError(deleteUserStatus));
        }
        if (privateGroupCreated) {
            const NET_API_STATUS deleteGroupStatus =
                NetLocalGroupDel(nullptr, user.username.c_str());
            if (deleteGroupStatus != NERR_Success) {
                rollbackErrors.push_back(L"same-name group removal failed: " +
                                         FormatNetError(deleteGroupStatus));
            }
        }
        if (homeCreated) {
            std::error_code fsError;
            fs::remove_all(homePath, fsError);
            if (fsError) {
                rollbackErrors.push_back(
                    L"home-directory removal failed (error " +
                    std::to_wstring(fsError.value()) + L")");
            }
        }
        if (!rollbackErrors.empty()) {
            message += L" Rollback was incomplete: ";
            for (size_t i = 0; i < rollbackErrors.size(); ++i) {
                if (i != 0) {
                    message += L"; ";
                }
                message += rollbackErrors[i];
            }
        }
        errorMessage = std::move(message);
        return result;
    };

    if (user.createUserGroup) {
        LOCALGROUP_INFO_1 groupInfo{};
        groupInfo.lgrpi1_name = const_cast<LPWSTR>(user.username.c_str());
        status = NetLocalGroupAdd(nullptr, 1,
                                  reinterpret_cast<LPBYTE>(&groupInfo), nullptr);
        if (status != NERR_Success) {
            return rollback(ApiFailureStatus(status),
                            L"Unable to create same-name local group: " +
                                FormatNetError(status));
        }
        privateGroupCreated = true;
    }

    std::vector<std::wstring> memberships = groups;
    if (user.createUserGroup) {
        AddUniqueGroup(memberships, user.username);
    }
    for (const std::wstring& group : memberships) {
        status = AddUserToGroup(user.username, group);
        if (status != NERR_Success && status != ERROR_MEMBER_IN_ALIAS) {
            return rollback(ApiFailureStatus(status),
                            L"Unable to add the account to local group " +
                                StringUtils::SafeText(group) + L": " +
                                FormatNetError(status));
        }
    }

    if (user.createHomeDir) {
        if (!GetAccountSid(user.username, userSid, errorMessage)) {
            return rollback(4, errorMessage);
        }

        std::error_code fsError;
        fs::create_directories(homePath.parent_path(), fsError);
        if (fsError) {
            return rollback(
                4, L"Unable to create the home-directory parent (error " +
                       std::to_wstring(fsError.value()) + L").");
        }

        PACL homeAcl = nullptr;
        if (!BuildHomeAcl(userSid.data(), true, homeAcl, errorMessage)) {
            return rollback(4, errorMessage);
        }
        SECURITY_DESCRIPTOR securityDescriptor{};
        if (!InitializeSecurityDescriptor(
                &securityDescriptor, SECURITY_DESCRIPTOR_REVISION)) {
            const DWORD createError = GetLastError();
            LocalFree(homeAcl);
            return rollback(
                4, L"Unable to initialize the home-directory security "
                   L"descriptor: " +
                       Win32ErrorText(createError));
        }
        if (!SetSecurityDescriptorDacl(&securityDescriptor, TRUE, homeAcl,
                                       FALSE)) {
            const DWORD createError = GetLastError();
            LocalFree(homeAcl);
            return rollback(
                4, L"Unable to configure the home-directory security "
                   L"descriptor: " +
                       Win32ErrorText(createError));
        }
        if (!SetSecurityDescriptorControl(&securityDescriptor,
                                          SE_DACL_PROTECTED,
                                          SE_DACL_PROTECTED)) {
            const DWORD createError = GetLastError();
            LocalFree(homeAcl);
            return rollback(
                4, L"Unable to protect the home-directory ACL: " +
                       Win32ErrorText(createError));
        }
        SECURITY_ATTRIBUTES securityAttributes{
            sizeof(SECURITY_ATTRIBUTES), &securityDescriptor, FALSE};
        const BOOL created =
            CreateDirectoryW(homePath.c_str(), &securityAttributes);
        const DWORD createError = created ? ERROR_SUCCESS : GetLastError();
        LocalFree(homeAcl);
        if (!created) {
            return rollback(
                4, L"Unable to create the secured home directory: " +
                       Win32ErrorText(createError));
        }
        homeCreated = true;

        if (!skeletonPath.empty() &&
            !CopySkeleton(skeletonPath, homePath, userSid.data(),
                          errorMessage)) {
            return rollback(4, errorMessage);
        }
    }

    if (!user.accountDisabled) {
        USER_INFO_1008 flags{};
        flags.usri1008_flags = UF_SCRIPT | UF_NORMAL_ACCOUNT;
        if (user.passwordNeverExpires) {
            flags.usri1008_flags |= UF_DONT_EXPIRE_PASSWD;
        }
        if (user.mustChangePassword) {
            flags.usri1008_flags |= UF_PASSWORD_EXPIRED;
        }
        status = NetUserSetInfo(nullptr, user.username.c_str(), 1008,
                                reinterpret_cast<LPBYTE>(&flags), nullptr);
        if (status != NERR_Success) {
            return rollback(4, L"Unable to enable the account: " +
                                   FormatNetError(status));
        }
    }

    errorMessage.clear();
    return 0;
}

NET_API_STATUS WindowsUserManager::AddUserToGroup(
    const std::wstring& username, const std::wstring& groupName) {
    std::wstring qualifiedName;
    std::wstring error;
    if (!GetLocalAccountName(username, qualifiedName, error)) {
        return ERROR_INVALID_NAME;
    }
    LOCALGROUP_MEMBERS_INFO_3 memberInfo{};
    memberInfo.lgrmi3_domainandname = qualifiedName.data();
    return NetLocalGroupAddMembers(
        nullptr, groupName.c_str(), 3,
        reinterpret_cast<LPBYTE>(&memberInfo), 1);
}

std::wstring WindowsUserManager::FormatNetError(NET_API_STATUS status) {
    switch (status) {
        case NERR_UserExists:
            return L"The user account already exists.";
        case NERR_GroupExists:
            return L"The local group already exists.";
        case NERR_GroupNotFound:
            return L"The specified local group does not exist.";
        case NERR_PasswordTooShort:
            return L"The password does not meet the length or complexity requirements.";
        case ERROR_ACCESS_DENIED:
            return L"Access denied. Run this command in an elevated administrator prompt.";
        case ERROR_INVALID_PARAMETER:
            return L"Windows rejected an invalid account parameter.";
        case ERROR_MEMBER_IN_ALIAS:
            return L"The account is already a member of this group.";
        default:
            return L"NetAPI error " + std::to_wstring(status) + L": " +
                   Win32ErrorText(status);
    }
}
