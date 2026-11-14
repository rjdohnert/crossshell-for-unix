#include "windows_user_manager.hpp"

#include "security_utils.hpp"
#include "string_utils.hpp"

#include <lmcons.h>
#include <lmerr.h>
#include <objbase.h>
#include <shlobj.h>
#include <wtsapi32.h>

#include <array>
#include <chrono>
#include <thread>

namespace {

bool HasControlCharacters(std::wstring_view value) {
    return std::any_of(value.begin(), value.end(), [](wchar_t character) {
        return character < L' ' || character == 0x7f;
    });
}

bool IsValidLocalName(std::wstring_view name) {
    constexpr std::wstring_view forbidden = L"\\/[]:;|=,+*?<>\"";
    const std::wstring trimmedName = StringUtils::Trim(name);
    if (name.empty() || name.size() > UNLEN || name == L"." ||
        name == L".." || name.back() == L'.' || name.back() == L' ' ||
        HasControlCharacters(name) ||
        name.find_first_of(forbidden) != std::wstring_view::npos ||
        trimmedName.size() != name.size() ||
        !std::equal(trimmedName.begin(), trimmedName.end(), name.begin())) {
        return false;
    }
    return true;
}

bool SameName(std::wstring_view left, std::wstring_view right) {
    return CompareStringOrdinal(left.data(), static_cast<int>(left.size()),
                                right.data(), static_cast<int>(right.size()),
                                TRUE) == CSTR_EQUAL;
}

std::wstring FormatSystemError(DWORD error) {
    LPWSTR message = nullptr;
    const DWORD length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
            FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, error, 0, reinterpret_cast<LPWSTR>(&message), 0, nullptr);
    std::wstring result;
    if (length != 0 && message != nullptr) {
        result = StringUtils::Trim(std::wstring_view(message, length));
    }
    if (message != nullptr) {
        LocalFree(message);
    }
    if (result.empty()) {
        result = L"Windows error " + std::to_wstring(error);
    }
    return result;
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

struct ProtectedPath {
    fs::path path;
    bool protectChildren;
};

class ScopedHandle {
public:
    explicit ScopedHandle(HANDLE handle = INVALID_HANDLE_VALUE)
        : handle_(handle) {}

    ~ScopedHandle() {
        if (handle_ != INVALID_HANDLE_VALUE && handle_ != nullptr) {
            CloseHandle(handle_);
        }
    }

    ScopedHandle(const ScopedHandle&) = delete;
    ScopedHandle& operator=(const ScopedHandle&) = delete;

    ScopedHandle(ScopedHandle&& other) noexcept : handle_(other.handle_) {
        other.handle_ = INVALID_HANDLE_VALUE;
    }

    ScopedHandle& operator=(ScopedHandle&& other) noexcept {
        if (this != &other) {
            if (handle_ != INVALID_HANDLE_VALUE && handle_ != nullptr) {
                CloseHandle(handle_);
            }
            handle_ = other.handle_;
            other.handle_ = INVALID_HANDLE_VALUE;
        }
        return *this;
    }

    HANDLE get() const {
        return handle_;
    }

    explicit operator bool() const {
        return handle_ != INVALID_HANDLE_VALUE && handle_ != nullptr;
    }

    void reset() {
        if (handle_ != INVALID_HANDLE_VALUE && handle_ != nullptr) {
            CloseHandle(handle_);
        }
        handle_ = INVALID_HANDLE_VALUE;
    }

private:
    HANDLE handle_;
};

bool DeleteTreeEntryNoFollow(const fs::path& entryPath,
                             std::wstring& error);

bool DeleteDirectoryContentsNoFollow(HANDLE directory,
                                     const fs::path& directoryPath,
                                     std::wstring& error) {
    std::array<BYTE, 64 * 1024> buffer{};
    while (true) {
        if (!GetFileInformationByHandleEx(
                directory, FileFullDirectoryInfo, buffer.data(),
                static_cast<DWORD>(buffer.size()))) {
            const DWORD status = GetLastError();
            if (status == ERROR_NO_MORE_FILES) {
                return true;
            }
            error = L"Unable to enumerate a home directory safely: " +
                    FormatSystemError(status);
            return false;
        }

        size_t offset = 0;
        while (true) {
            constexpr size_t nameOffset =
                offsetof(FILE_FULL_DIR_INFO, FileName);
            if (offset > buffer.size() ||
                buffer.size() - offset < nameOffset) {
                error = L"Windows returned malformed home-directory data.";
                return false;
            }

            const auto* entry = reinterpret_cast<const FILE_FULL_DIR_INFO*>(
                buffer.data() + offset);
            if (entry->FileNameLength % sizeof(wchar_t) != 0 ||
                entry->FileNameLength >
                    buffer.size() - offset - nameOffset) {
                error = L"Windows returned malformed home-directory data.";
                return false;
            }
            const std::wstring_view name(
                entry->FileName,
                entry->FileNameLength / sizeof(wchar_t));
            if (name != L"." && name != L"..") {
                const fs::path childPath =
                    directoryPath / std::wstring(name);
                if (!DeleteTreeEntryNoFollow(childPath, error)) {
                    return false;
                }
            }

            if (entry->NextEntryOffset == 0) {
                break;
            }
            if (entry->NextEntryOffset < nameOffset + entry->FileNameLength ||
                entry->NextEntryOffset > buffer.size() - offset) {
                error = L"Windows returned malformed home-directory data.";
                return false;
            }
            offset += entry->NextEntryOffset;
        }
    }
}

bool DeleteTreeEntryNoFollow(const fs::path& entryPath,
                             std::wstring& error) {
    constexpr DWORD maximumOpenAttempts = 3;
    for (DWORD attempt = 0; attempt < maximumOpenAttempts; ++attempt) {
        const DWORD attributes = GetFileAttributesW(entryPath.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            const DWORD status = GetLastError();
            if (status == ERROR_FILE_NOT_FOUND ||
                status == ERROR_PATH_NOT_FOUND) {
                return true;
            }
            error = L"Unable to inspect a home-directory entry: " +
                    FormatSystemError(status);
            return false;
        }

        const bool directoryHint =
            (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        DWORD access = DELETE | FILE_READ_ATTRIBUTES;
        if (directoryHint) {
            access |= FILE_LIST_DIRECTORY;
        }
        ScopedHandle entry(CreateFileW(
            entryPath.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr, OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
            nullptr));
        if (!entry) {
            const DWORD status = GetLastError();
            if (status == ERROR_FILE_NOT_FOUND ||
                status == ERROR_PATH_NOT_FOUND) {
                return true;
            }
            if (attempt + 1 < maximumOpenAttempts &&
                (status == ERROR_ACCESS_DENIED ||
                 status == ERROR_INVALID_PARAMETER)) {
                continue;
            }
            error = L"Unable to open a home-directory entry safely: " +
                    FormatSystemError(status);
            return false;
        }

        BY_HANDLE_FILE_INFORMATION information{};
        if (!GetFileInformationByHandle(entry.get(), &information)) {
            error = L"Unable to inspect an opened home-directory entry: " +
                    FormatSystemError(GetLastError());
            return false;
        }
        if ((information.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) !=
            0) {
            error = L"Refusing to remove a home directory containing a "
                    L"reparse point.";
            return false;
        }

        const bool isDirectory =
            (information.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (isDirectory && !directoryHint) {
            continue;
        }
        if (isDirectory &&
            !DeleteDirectoryContentsNoFollow(entry.get(), entryPath, error)) {
            return false;
        }

        FILE_DISPOSITION_INFO disposition{};
        disposition.DeleteFile = TRUE;
        if (!SetFileInformationByHandle(
                entry.get(), FileDispositionInfo, &disposition,
                sizeof(disposition))) {
            error = L"Unable to remove a home-directory entry safely: " +
                    FormatSystemError(GetLastError());
            return false;
        }
        return true;
    }

    error = L"Home-directory entries changed repeatedly during safe cleanup.";
    return false;
}

bool PinHomeDirectoryParents(const fs::path& homePath,
                             std::vector<ScopedHandle>& parentHandles,
                             bool& parentsExist, std::wstring& error) {
    parentsExist = true;
    const fs::path relative =
        homePath.lexically_relative(homePath.root_path());
    std::vector<fs::path> components;
    for (const fs::path& component : relative) {
        components.push_back(component);
    }
    if (components.empty()) {
        error = L"Refusing to remove a filesystem root.";
        return false;
    }

    fs::path current = homePath.root_path();
    for (size_t i = 0; i + 1 < components.size(); ++i) {
        current /= components[i];
        ScopedHandle parent(CreateFileW(
            current.c_str(), FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
            nullptr));
        if (!parent) {
            const DWORD status = GetLastError();
            if (status == ERROR_FILE_NOT_FOUND ||
                status == ERROR_PATH_NOT_FOUND) {
                parentsExist = false;
                return true;
            }
            error = L"Unable to pin a home-directory parent safely: " +
                    FormatSystemError(status);
            return false;
        }

        BY_HANDLE_FILE_INFORMATION information{};
        if (!GetFileInformationByHandle(parent.get(), &information)) {
            error = L"Unable to inspect a home-directory parent: " +
                    FormatSystemError(GetLastError());
            return false;
        }
        if ((information.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
            (information.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) !=
                0) {
            error = L"Refusing to remove a home directory whose parent is "
                    L"not a safe directory.";
            return false;
        }
        parentHandles.push_back(std::move(parent));
    }
    return true;
}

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

bool AppendKnownFolder(const KNOWNFOLDERID& folderId,
                       std::vector<ProtectedPath>& protectedPaths,
                       std::wstring& error) {
    PWSTR folderPath = nullptr;
    const HRESULT status =
        SHGetKnownFolderPath(folderId, KF_FLAG_DEFAULT, nullptr, &folderPath);
    if (FAILED(status)) {
        if (folderPath != nullptr) {
            CoTaskMemFree(folderPath);
        }
        error = L"Unable to determine a protected Windows folder (HRESULT " +
                std::to_wstring(static_cast<long>(status)) + L").";
        return false;
    }
    protectedPaths.push_back(
        {fs::path(folderPath).lexically_normal(), true});
    CoTaskMemFree(folderPath);
    return true;
}

bool GetSystemProtectedPaths(std::vector<ProtectedPath>& protectedPaths,
                             fs::path& profilesPath,
                             std::wstring& error) {
    std::vector<wchar_t> buffer(MAX_PATH + 1);
    UINT length = GetWindowsDirectoryW(buffer.data(),
                                      static_cast<UINT>(buffer.size()));
    if (length == 0 || length >= buffer.size()) {
        error = L"Unable to determine the Windows directory: " +
                FormatSystemError(GetLastError());
        return false;
    }
    protectedPaths.push_back(
        {fs::path(std::wstring(buffer.data(), length)).lexically_normal(),
         true});

    length = GetSystemDirectoryW(buffer.data(),
                                 static_cast<UINT>(buffer.size()));
    if (length == 0 || length >= buffer.size()) {
        error = L"Unable to determine the system directory: " +
                FormatSystemError(GetLastError());
        return false;
    }
    protectedPaths.push_back(
        {fs::path(std::wstring(buffer.data(), length)).lexically_normal(),
         true});

    DWORD profilesLength = 0;
    SetLastError(ERROR_SUCCESS);
    GetProfilesDirectoryW(nullptr, &profilesLength);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER ||
        profilesLength == 0) {
        error = L"Unable to determine the user profiles directory: " +
                FormatSystemError(GetLastError());
        return false;
    }
    std::vector<wchar_t> profilesBuffer(profilesLength);
    if (!GetProfilesDirectoryW(profilesBuffer.data(), &profilesLength)) {
        error = L"Unable to determine the user profiles directory: " +
                FormatSystemError(GetLastError());
        return false;
    }
    profilesPath = fs::path(profilesBuffer.data()).lexically_normal();
    protectedPaths.push_back({profilesPath, false});
    const ComInitialization com;
    if (!com.IsUsable()) {
        error = L"Unable to initialize COM for protected-folder validation.";
        return false;
    }
    if (!AppendKnownFolder(FOLDERID_ProgramFiles, protectedPaths, error) ||
        !AppendKnownFolder(FOLDERID_ProgramFilesX86, protectedPaths, error) ||
        !AppendKnownFolder(FOLDERID_ProgramData, protectedPaths, error) ||
        !AppendKnownFolder(FOLDERID_Public, protectedPaths, error)) {
        return false;
    }
    return true;
}

bool ValidateHomeDirectory(const std::wstring& value, fs::path& homePath,
                           std::wstring& error) {
    if (value.empty()) {
        return true;
    }
    const fs::path suppliedPath(value);
    const std::wstring native = suppliedPath.native();
    if (!suppliedPath.is_absolute() || native.size() < 3 ||
        native[1] != L':' || (native[2] != L'\\' && native[2] != L'/') ||
        native.rfind(L"\\\\", 0) == 0 ||
        native.find(L':', 2) != std::wstring::npos) {
        error = L"Configured home directory is not an absolute local-drive path.";
        return false;
    }
    for (const fs::path& component : suppliedPath) {
        if (component == L"..") {
            error = L"Configured home directory contains path traversal.";
            return false;
        }
    }
    homePath = suppliedPath.lexically_normal();
    if (homePath == homePath.root_path()) {
        error = L"Refusing to remove a drive root as a home directory.";
        return false;
    }

    std::vector<ProtectedPath> protectedPaths;
    fs::path profilesPath;
    if (!GetSystemProtectedPaths(protectedPaths, profilesPath, error)) {
        return false;
    }
    for (const ProtectedPath& protectedPath : protectedPaths) {
        if (SameName(protectedPath.path.native(), homePath.native()) ||
            (protectedPath.protectChildren &&
             IsSameOrChildPath(protectedPath.path, homePath))) {
            error = L"Refusing to remove a protected Windows system directory.";
            return false;
        }
    }

    fs::path current = homePath.root_path();
    fs::path relative = homePath.lexically_relative(homePath.root_path());
    for (const fs::path& component : relative) {
        current /= component;
        const DWORD attributes = GetFileAttributesW(current.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            const DWORD status = GetLastError();
            if (status == ERROR_FILE_NOT_FOUND ||
                status == ERROR_PATH_NOT_FOUND) {
                return true;
            }
            error = L"Unable to inspect configured home directory: " +
                    FormatSystemError(status);
            return false;
        }
        if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
            error = L"Refusing to remove a home path containing a reparse point.";
            return false;
        }
        if ((attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
            error = L"Configured home path contains a non-directory component.";
            return false;
        }
    }
    return true;
}

bool ValidateHomeTree(const fs::path& homePath, std::wstring& error) {
    std::error_code fsError;
    if (!fs::exists(homePath, fsError)) {
        if (fsError) {
            error = L"Unable to inspect configured home directory (error " +
                    std::to_wstring(fsError.value()) + L").";
            return false;
        }
        return true;
    }
    if (!fs::is_directory(homePath, fsError) || fsError) {
        error = L"Configured home path is not a directory.";
        return false;
    }

    fs::recursive_directory_iterator iterator(
        homePath, fs::directory_options::none, fsError);
    const fs::recursive_directory_iterator end;
    if (fsError) {
        error = L"Unable to inspect home-directory contents (error " +
                std::to_wstring(fsError.value()) + L").";
        return false;
    }
    while (iterator != end) {
        const DWORD attributes = GetFileAttributesW(iterator->path().c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            error = L"Unable to inspect a home-directory entry: " +
                    FormatSystemError(GetLastError());
            return false;
        }
        if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
            error = L"Refusing to recursively remove a home directory "
                    L"containing reparse points.";
            return false;
        }
        iterator.increment(fsError);
        if (fsError) {
            error = L"Unable to enumerate home-directory contents (error " +
                    std::to_wstring(fsError.value()) + L").";
            return false;
        }
    }
    return true;
}

bool IsSessionForLocalUser(DWORD sessionId, const std::wstring& username,
                           const std::wstring& computerName, bool& matches,
                           std::wstring& error) {
    matches = false;
    LPWSTR sessionUser = nullptr;
    DWORD userBytes = 0;
    if (!WTSQuerySessionInformationW(
            WTS_CURRENT_SERVER_HANDLE, sessionId, WTSUserName, &sessionUser,
            &userBytes)) {
        const DWORD status = GetLastError();
        if (sessionUser != nullptr) {
            WTSFreeMemory(sessionUser);
        }
        error = L"Unable to inspect session " + std::to_wstring(sessionId) +
                L": " + FormatSystemError(status);
        return false;
    }

    LPWSTR sessionDomain = nullptr;
    DWORD domainBytes = 0;
    if (!WTSQuerySessionInformationW(
            WTS_CURRENT_SERVER_HANDLE, sessionId, WTSDomainName,
            &sessionDomain, &domainBytes)) {
        const DWORD status = GetLastError();
        if (sessionUser != nullptr) {
            WTSFreeMemory(sessionUser);
        }
        if (sessionDomain != nullptr) {
            WTSFreeMemory(sessionDomain);
        }
        error = L"Unable to inspect session " + std::to_wstring(sessionId) +
                L": " + FormatSystemError(status);
        return false;
    }

    if (sessionUser == nullptr || sessionDomain == nullptr) {
        if (sessionUser != nullptr) {
            WTSFreeMemory(sessionUser);
        }
        if (sessionDomain != nullptr) {
            WTSFreeMemory(sessionDomain);
        }
        return true;
    }
    const bool localDomain = SameName(sessionDomain, computerName) ||
                             SameName(sessionDomain, L".");
    matches = localDomain && SameName(sessionUser, username);
    WTSFreeMemory(sessionUser);
    WTSFreeMemory(sessionDomain);
    return true;
}

bool FindLocalUserSessions(const std::wstring& username,
                           const std::wstring& computerName,
                           std::vector<DWORD>& sessionIds,
                           std::wstring& error) {
    sessionIds.clear();
    PWTS_SESSION_INFO sessions = nullptr;
    DWORD sessionCount = 0;
    if (!WTSEnumerateSessionsW(WTS_CURRENT_SERVER_HANDLE, 0, 1,
                               &sessions, &sessionCount)) {
        error = L"Unable to enumerate local logon sessions: " +
                FormatSystemError(GetLastError());
        return false;
    }

    for (DWORD i = 0; i < sessionCount; ++i) {
        if (sessions[i].State == WTSListen ||
            sessions[i].State == WTSDown ||
            sessions[i].State == WTSInit ||
            sessions[i].State == WTSReset) {
            continue;
        }
        bool matches = false;
        if (!IsSessionForLocalUser(sessions[i].SessionId, username,
                                   computerName, matches, error)) {
            if (sessions != nullptr) {
                WTSFreeMemory(sessions);
            }
            return false;
        }
        if (matches) {
            sessionIds.push_back(sessions[i].SessionId);
        }
    }
    if (sessions != nullptr) {
        WTSFreeMemory(sessions);
    }
    return true;
}

}  // namespace

int WindowsUserManager::DeleteAccount(const DeleteOptions& options,
                                      std::wstring& errorMessage) {
    if (!IsValidLocalName(options.username)) {
        errorMessage =
            L"Login name is empty, too long, or invalid for a local Windows account.";
        return 2;
    }

    LPUSER_INFO_0 userInfo = nullptr;
    NET_API_STATUS status =
        NetUserGetInfo(nullptr, options.username.c_str(), 0,
                       reinterpret_cast<LPBYTE*>(&userInfo));
    if (userInfo != nullptr) {
        NetApiBufferFree(userInfo);
    }
    if (status != NERR_Success) {
        errorMessage = FormatNetError(status);
        return status == NERR_UserNotFound ? 1 : 4;
    }

    std::wstring sidString;
    if (!SecurityUtils::GetUserSidString(options.username, sidString,
                                         errorMessage)) {
        return 4;
    }
    errorMessage.clear();
    const bool isCurrentUser =
        SecurityUtils::IsCurrentUser(sidString, errorMessage);
    if (!errorMessage.empty()) {
        return 4;
    }
    if (isCurrentUser) {
        errorMessage = L"Refusing to delete the account running this command.";
        return 2;
    }

    std::wstring homeDirectory;
    std::wstring profileDirectory;
    bool profileRegistered = false;
    fs::path homePath;
    if (options.removeHomeAndProfile) {
        status = GetHomeDirectory(options.username, homeDirectory);
        if (status != NERR_Success) {
            errorMessage = FormatNetError(status);
            return 4;
        }
        if (!ValidateHomeDirectory(homeDirectory, homePath, errorMessage)) {
            return 2;
        }
        if (!GetProfileDirectory(sidString, profileRegistered,
                                 profileDirectory, errorMessage)) {
            return 4;
        }
        if (profileRegistered) {
            fs::path validatedProfilePath;
            if (!ValidateHomeDirectory(profileDirectory,
                                       validatedProfilePath, errorMessage)) {
                return 2;
            }
        }
    }

    if (!PrepareUserSessions(options.username, options.force,
                             options.verbose, errorMessage)) {
        return 4;
    }
    if (options.force &&
        !TerminateUserProcesses(sidString, options.verbose, errorMessage)) {
        return 4;
    }

    status = NetUserDel(nullptr, options.username.c_str());
    if (status != NERR_Success) {
        errorMessage = FormatNetError(status);
        return status == NERR_UserNotFound ? 1 : 4;
    }

    if (!options.removeHomeAndProfile) {
        errorMessage.clear();
        return 0;
    }

    std::vector<std::wstring> cleanupErrors;
    bool profileRemoved = true;
    if (profileRegistered &&
        !DeleteUserProfile(sidString, profileDirectory, errorMessage)) {
        cleanupErrors.push_back(errorMessage);
        profileRemoved = false;
    }
    if (profileRemoved && !homePath.empty() &&
        !DeleteHomeDirectory(homePath.native(), errorMessage)) {
        cleanupErrors.push_back(errorMessage);
    }

    if (!cleanupErrors.empty()) {
        errorMessage = L"Account was deleted, but profile cleanup failed: ";
        for (size_t i = 0; i < cleanupErrors.size(); ++i) {
            if (i != 0) {
                errorMessage += L"; ";
            }
            errorMessage += cleanupErrors[i];
        }
        return 4;
    }
    errorMessage.clear();
    return 0;
}

bool WindowsUserManager::PrepareUserSessions(
    const std::wstring& username, bool force, bool verbose,
    std::wstring& errorMessage) {
    std::wstring computerName;
    if (!SecurityUtils::GetLocalComputerName(computerName, errorMessage)) {
        return false;
    }

    std::vector<DWORD> sessionIds;
    if (!FindLocalUserSessions(username, computerName, sessionIds,
                               errorMessage)) {
        return false;
    }
    if (sessionIds.empty()) {
        return true;
    }
    if (!force) {
        errorMessage =
            L"The account has an active or disconnected session; use --force.";
        return false;
    }

    for (DWORD sessionId : sessionIds) {
        if (verbose) {
            std::wcout << L"[FORCE] Logging off session "
                       << sessionId << L".\n";
        }
        if (!WTSLogoffSession(WTS_CURRENT_SERVER_HANDLE, sessionId, FALSE)) {
            errorMessage = L"Unable to log off session " +
                           std::to_wstring(sessionId) + L": " +
                           FormatSystemError(GetLastError());
            return false;
        }
    }

    constexpr DWORD sessionWaitAttempts = 60;
    for (DWORD attempt = 0; attempt < sessionWaitAttempts; ++attempt) {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        if (!FindLocalUserSessions(username, computerName, sessionIds,
                                   errorMessage)) {
            return false;
        }
        if (sessionIds.empty()) {
            return true;
        }
    }
    errorMessage =
        L"The account's logon sessions did not end after the logoff request.";
    return false;
}

bool WindowsUserManager::TerminateUserProcesses(
    const std::wstring& sidString, bool verbose,
    std::wstring& errorMessage) {
    PSID targetSid = nullptr;
    if (!ConvertStringSidToSidW(sidString.c_str(), &targetSid)) {
        errorMessage = L"Unable to parse the local account SID: " +
                       FormatSystemError(GetLastError());
        return false;
    }

    constexpr DWORD maximumPasses = 4;
    for (DWORD pass = 0; pass < maximumPasses; ++pass) {
        PWTS_PROCESS_INFOW processes = nullptr;
        DWORD processCount = 0;
        if (!WTSEnumerateProcessesW(WTS_CURRENT_SERVER_HANDLE, 0, 1,
                                    &processes, &processCount)) {
            errorMessage = L"Unable to enumerate processes: " +
                           FormatSystemError(GetLastError());
            LocalFree(targetSid);
            return false;
        }
        const auto fail = [&](std::wstring message) {
            errorMessage = std::move(message);
            if (processes != nullptr) {
                WTSFreeMemory(processes);
            }
            LocalFree(targetSid);
            return false;
        };

        bool foundTargetProcess = false;
        for (DWORD i = 0; i < processCount; ++i) {
            if (processes[i].pUserSid == nullptr) {
                continue;
            }
            if (!IsValidSid(processes[i].pUserSid)) {
                return fail(L"Windows returned an invalid process owner SID.");
            }
            if (!EqualSid(processes[i].pUserSid, targetSid)) {
                continue;
            }

            const DWORD processId = processes[i].ProcessId;
            HANDLE process = OpenProcess(
                PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE |
                    SYNCHRONIZE,
                FALSE, processId);
            if (process == nullptr) {
                const DWORD status = GetLastError();
                if (status == ERROR_INVALID_PARAMETER) {
                    continue;
                }
                return fail(L"Unable to inspect or terminate process " +
                            std::to_wstring(processId) + L": " +
                            FormatSystemError(status));
            }

            HANDLE token = nullptr;
            if (!OpenProcessToken(process, TOKEN_QUERY, &token)) {
                const DWORD status = GetLastError();
                const DWORD waitResult = WaitForSingleObject(process, 0);
                CloseHandle(process);
                if (waitResult == WAIT_OBJECT_0) {
                    continue;
                }
                return fail(L"Unable to verify the owner of process " +
                            std::to_wstring(processId) + L": " +
                            FormatSystemError(status));
            }

            DWORD tokenSize = 0;
            GetTokenInformation(token, TokenUser, nullptr, 0, &tokenSize);
            const DWORD tokenQueryError = GetLastError();
            if (tokenQueryError != ERROR_INSUFFICIENT_BUFFER ||
                tokenSize == 0) {
                const DWORD waitResult = WaitForSingleObject(process, 0);
                CloseHandle(token);
                CloseHandle(process);
                if (waitResult == WAIT_OBJECT_0) {
                    continue;
                }
                return fail(L"Unable to query the owner of process " +
                            std::to_wstring(processId) + L": " +
                            FormatSystemError(tokenQueryError));
            }

            std::vector<BYTE> tokenBuffer(tokenSize);
            if (!GetTokenInformation(token, TokenUser, tokenBuffer.data(),
                                     tokenSize, &tokenSize)) {
                const DWORD status = GetLastError();
                const DWORD waitResult = WaitForSingleObject(process, 0);
                CloseHandle(token);
                CloseHandle(process);
                if (waitResult == WAIT_OBJECT_0) {
                    continue;
                }
                return fail(L"Unable to query the owner of process " +
                            std::to_wstring(processId) + L": " +
                            FormatSystemError(status));
            }
            CloseHandle(token);

            const auto* tokenUser =
                reinterpret_cast<const TOKEN_USER*>(tokenBuffer.data());
            if (!EqualSid(tokenUser->User.Sid, targetSid)) {
                CloseHandle(process);
                continue;
            }

            foundTargetProcess = true;
            if (verbose) {
                const std::wstring processName =
                    processes[i].pProcessName == nullptr
                        ? L"unknown"
                        : processes[i].pProcessName;
                std::wcout << L"[FORCE] Terminating process "
                           << StringUtils::SafeText(processName) << L" (PID "
                           << processId << L").\n";
            }
            if (!TerminateProcess(process, ERROR_CANCELLED)) {
                const DWORD terminateError = GetLastError();
                const DWORD waitResult = WaitForSingleObject(process, 0);
                if (waitResult != WAIT_OBJECT_0) {
                    CloseHandle(process);
                    return fail(L"Unable to terminate process " +
                                std::to_wstring(processId) + L": " +
                                FormatSystemError(terminateError));
                }
            } else {
                const DWORD waitResult = WaitForSingleObject(process, 10000);
                if (waitResult != WAIT_OBJECT_0) {
                    const DWORD waitError =
                        waitResult == WAIT_FAILED ? GetLastError() : 0;
                    CloseHandle(process);
                    if (waitResult == WAIT_FAILED) {
                        return fail(L"Unable to wait for process " +
                                    std::to_wstring(processId) + L": " +
                                    FormatSystemError(waitError));
                    }
                    return fail(L"Timed out waiting for process " +
                                std::to_wstring(processId) +
                                L" to terminate.");
                }
            }
            CloseHandle(process);
        }
        if (processes != nullptr) {
            WTSFreeMemory(processes);
        }

        if (!foundTargetProcess) {
            LocalFree(targetSid);
            return true;
        }
        if (pass + 1 < maximumPasses) {
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }
    }

    LocalFree(targetSid);
    errorMessage = L"Processes owned by the account continued to appear after "
                   L"repeated termination attempts.";
    return false;
}

bool WindowsUserManager::DeleteUserProfile(
    const std::wstring& sidString, const std::wstring& profileDirectory,
    std::wstring& errorMessage) {
    if (DeleteProfileW(sidString.c_str(), profileDirectory.c_str(), nullptr)) {
        return true;
    }
    const DWORD status = GetLastError();
    errorMessage = L"Unable to remove the Windows profile: " +
                   FormatSystemError(status);
    return false;
}

bool WindowsUserManager::GetProfileDirectory(
    const std::wstring& sidString, bool& profileRegistered,
    std::wstring& profileDirectory, std::wstring& errorMessage) {
    profileRegistered = false;
    profileDirectory.clear();
    const std::wstring subkey =
        L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\ProfileList\\" +
        sidString;
    HKEY key = nullptr;
    const LSTATUS openStatus = RegOpenKeyExW(
        HKEY_LOCAL_MACHINE, subkey.c_str(), 0,
        KEY_QUERY_VALUE | KEY_WOW64_64KEY, &key);
    if (openStatus == ERROR_FILE_NOT_FOUND ||
        openStatus == ERROR_PATH_NOT_FOUND) {
        return true;
    }
    if (openStatus != ERROR_SUCCESS) {
        errorMessage = L"Unable to inspect the local profile registration: " +
                       FormatSystemError(static_cast<DWORD>(openStatus));
        return false;
    }

    DWORD type = 0;
    DWORD byteCount = 0;
    LSTATUS status = RegQueryValueExW(
        key, L"ProfileImagePath", nullptr, &type, nullptr, &byteCount);
    if (status != ERROR_SUCCESS) {
        RegCloseKey(key);
        errorMessage = L"Unable to read the registered profile path: " +
                       FormatSystemError(static_cast<DWORD>(status));
        return false;
    }
    if ((type != REG_SZ && type != REG_EXPAND_SZ) ||
        byteCount < sizeof(wchar_t) ||
        byteCount > 65536 ||
        byteCount % sizeof(wchar_t) != 0) {
        RegCloseKey(key);
        errorMessage = L"The registered profile path has an invalid format.";
        return false;
    }

    std::vector<wchar_t> value(byteCount / sizeof(wchar_t) + 1, L'\0');
    status = RegQueryValueExW(
        key, L"ProfileImagePath", nullptr, &type,
        reinterpret_cast<LPBYTE>(value.data()), &byteCount);
    RegCloseKey(key);
    if (status != ERROR_SUCCESS) {
        errorMessage = L"Unable to read the registered profile path: " +
                       FormatSystemError(static_cast<DWORD>(status));
        return false;
    }

    if (type == REG_EXPAND_SZ) {
        const DWORD expandedLength =
            ExpandEnvironmentStringsW(value.data(), nullptr, 0);
        if (expandedLength == 0 || expandedLength > 32768) {
            errorMessage = L"Unable to expand the registered profile path: " +
                           FormatSystemError(GetLastError());
            return false;
        }
        std::vector<wchar_t> expanded(expandedLength);
        const DWORD expandedResult = ExpandEnvironmentStringsW(
            value.data(), expanded.data(), expandedLength);
        if (expandedResult == 0 || expandedResult > expandedLength) {
            errorMessage = L"Unable to expand the registered profile path: " +
                           FormatSystemError(GetLastError());
            return false;
        }
        profileDirectory.assign(expanded.data());
    } else {
        profileDirectory.assign(value.data());
    }
    if (profileDirectory.empty()) {
        errorMessage = L"The registered profile path is empty.";
        return false;
    }
    profileRegistered = true;
    return true;
}

bool WindowsUserManager::DeleteHomeDirectory(
    const std::wstring& homeDirectory, std::wstring& errorMessage) {
    fs::path homePath;
    if (!ValidateHomeDirectory(homeDirectory, homePath, errorMessage) ||
        !ValidateHomeTree(homePath, errorMessage)) {
        return false;
    }

    std::vector<ScopedHandle> parentHandles;
    bool parentsExist = false;
    if (!PinHomeDirectoryParents(homePath, parentHandles, parentsExist,
                                 errorMessage)) {
        return false;
    }
    return !parentsExist ||
           DeleteTreeEntryNoFollow(homePath, errorMessage);
}

NET_API_STATUS WindowsUserManager::GetHomeDirectory(
    const std::wstring& username, std::wstring& homeDirectory) {
    USER_INFO_3* userInfo = nullptr;
    const NET_API_STATUS status =
        NetUserGetInfo(nullptr, username.c_str(), 3,
                       reinterpret_cast<LPBYTE*>(&userInfo));
    if (status == NERR_Success && userInfo != nullptr &&
        userInfo->usri3_home_dir != nullptr) {
        homeDirectory = userInfo->usri3_home_dir;
    }
    if (userInfo != nullptr) {
        NetApiBufferFree(userInfo);
    }
    return status;
}

std::wstring WindowsUserManager::FormatNetError(NET_API_STATUS status) {
    switch (status) {
        case NERR_UserNotFound:
            return L"Local user account does not exist.";
        case ERROR_ACCESS_DENIED:
            return L"Access denied. Run this command in an elevated administrator prompt.";
        case ERROR_INVALID_PARAMETER:
            return L"Windows rejected an invalid account parameter.";
        default:
            return L"NetAPI error " + std::to_wstring(status) + L": " +
                   FormatSystemError(status);
    }
}
