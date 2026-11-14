#define WIN32_LEAN_AND_MEAN
#include "groups_query.hpp"

#include <windows.h>
#include <lm.h>
#include <sddl.h>

#include <algorithm>
#include <memory>
#include <vector>

namespace {
struct NetApiBufferDeleter {
    void operator()(void* buffer) const noexcept {
        if (buffer != nullptr) NetApiBufferFree(buffer);
    }
};

using NetApiBuffer = std::unique_ptr<void, NetApiBufferDeleter>;

std::wstring FormatMessageForModule(DWORD code, DWORD flags, HMODULE module) {
    wchar_t* buffer = nullptr;
    const DWORD length = FormatMessageW(
        flags | FORMAT_MESSAGE_ALLOCATE_BUFFER |
            FORMAT_MESSAGE_IGNORE_INSERTS,
        module, code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);
    std::wstring message = length != 0 && buffer != nullptr
        ? std::wstring(buffer, length)
        : std::wstring();
    if (buffer != nullptr) LocalFree(buffer);
    while (!message.empty() &&
           (message.back() == L'\r' || message.back() == L'\n' ||
            message.back() == L' ')) {
        message.pop_back();
    }
    return message;
}

std::wstring ResolveErrorMessage(DWORD code) {
    if (code == NERR_UserNotFound || code == ERROR_NO_SUCH_USER) {
        return L"no such user";
    }
    if (code == ERROR_MORE_DATA) {
        return L"Windows returned incomplete membership data";
    }

    std::wstring netMessagesPath(32768, L'\0');
    const UINT systemDirectoryLength = GetSystemDirectoryW(
        netMessagesPath.data(), static_cast<UINT>(netMessagesPath.size()));
    if (systemDirectoryLength != 0 &&
        systemDirectoryLength < netMessagesPath.size()) {
        netMessagesPath.resize(systemDirectoryLength);
        netMessagesPath += L"\\netmsg.dll";
        HMODULE netMessages = LoadLibraryW(netMessagesPath.c_str());
        if (netMessages != nullptr) {
            std::wstring message = FormatMessageForModule(
                code, FORMAT_MESSAGE_FROM_HMODULE, netMessages);
            FreeLibrary(netMessages);
            if (!message.empty()) return message;
        }
    }

    const std::wstring message =
        FormatMessageForModule(code, FORMAT_MESSAGE_FROM_SYSTEM, nullptr);
    if (!message.empty()) return message;
    return L"Windows account-management error " + std::to_wstring(code);
}

bool HasControlCharacter(const std::wstring& value) {
    for (wchar_t character : value) {
        if (character < 0x20 || (character >= 0x7f && character <= 0x9f)) {
            return true;
        }
    }
    return false;
}

bool LookupGroupSid(const std::wstring& groupName, std::wstring& sid,
                    DWORD& errorCode) {
    sid.clear();
    DWORD sidSize = 0;
    DWORD domainSize = 0;
    SID_NAME_USE nameUse{};
    SetLastError(ERROR_SUCCESS);
    const BOOL initialLookup = LookupAccountNameW(
        nullptr, groupName.c_str(), nullptr, &sidSize, nullptr, &domainSize,
        &nameUse);
    errorCode = GetLastError();
    if (initialLookup || errorCode != ERROR_INSUFFICIENT_BUFFER ||
        sidSize == 0) {
        if (initialLookup) errorCode = ERROR_INVALID_DATA;
        return false;
    }

    std::vector<BYTE> sidBuffer(sidSize);
    std::vector<wchar_t> domainBuffer(
        static_cast<size_t>((std::max<DWORD>)(domainSize, 1)));
    if (!LookupAccountNameW(nullptr, groupName.c_str(), sidBuffer.data(),
                            &sidSize, domainBuffer.data(), &domainSize,
                            &nameUse)) {
        errorCode = GetLastError();
        return false;
    }
    if (!IsValidSid(sidBuffer.data())) {
        errorCode = ERROR_INVALID_SID;
        return false;
    }

    LPWSTR stringSid = nullptr;
    if (!ConvertSidToStringSidW(sidBuffer.data(), &stringSid)) {
        errorCode = GetLastError();
        return false;
    }
    sid = stringSid;
    LocalFree(stringSid);
    errorCode = ERROR_SUCCESS;
    return true;
}

bool GroupLess(const GroupInfo& left, const GroupInfo& right) {
    const int comparison = CompareStringOrdinal(
        left.name.c_str(), -1, right.name.c_str(), -1, TRUE);
    if (comparison == CSTR_LESS_THAN) return true;
    if (comparison == CSTR_GREATER_THAN) return false;
    if (comparison == CSTR_EQUAL) {
        return left.isLocal && !right.isLocal;
    }
    return left.name < right.name;
}

bool SameGroup(const GroupInfo& left, const GroupInfo& right) {
    return left.isLocal == right.isLocal &&
           CompareStringOrdinal(left.name.c_str(), -1, right.name.c_str(), -1,
                                TRUE) == CSTR_EQUAL;
}

GroupQueryResult Failure(DWORD code) {
    return {false, code, ResolveErrorMessage(code), {}};
}
}

bool GetCurrentUsername(std::wstring& username, unsigned long& errorCode) {
    std::vector<wchar_t> buffer(UNLEN + 1);
    DWORD length = static_cast<DWORD>(buffer.size());
    if (!GetUserNameW(buffer.data(), &length)) {
        errorCode = GetLastError();
        return false;
    }
    username.assign(buffer.data());
    errorCode = ERROR_SUCCESS;
    return true;
}

std::wstring GroupQueryErrorMessage(unsigned long errorCode) {
    return ResolveErrorMessage(static_cast<DWORD>(errorCode));
}

GroupQueryResult QueryUserGroups(const std::wstring& username, bool fetchSids) {
    if (username.empty() || HasControlCharacter(username) ||
        username.find(L'\0') != std::wstring::npos) {
        return Failure(ERROR_INVALID_PARAMETER);
    }

    LPLOCALGROUP_USERS_INFO_0 localRaw = nullptr;
    DWORD localEntriesRead = 0;
    DWORD localTotalEntries = 0;
    NET_API_STATUS status = NetUserGetLocalGroups(
        nullptr, username.c_str(), 0, LG_INCLUDE_INDIRECT,
        reinterpret_cast<LPBYTE*>(&localRaw), MAX_PREFERRED_LENGTH,
        &localEntriesRead, &localTotalEntries);
    NetApiBuffer localBuffer(localRaw);
    if (status != NERR_Success) return Failure(status);
    if (localEntriesRead != localTotalEntries ||
        (localEntriesRead != 0 && localRaw == nullptr)) {
        return Failure(ERROR_MORE_DATA);
    }

    LPGROUP_USERS_INFO_0 globalRaw = nullptr;
    DWORD globalEntriesRead = 0;
    DWORD globalTotalEntries = 0;
    status = NetUserGetGroups(
        nullptr, username.c_str(), 0,
        reinterpret_cast<LPBYTE*>(&globalRaw), MAX_PREFERRED_LENGTH,
        &globalEntriesRead, &globalTotalEntries);
    NetApiBuffer globalBuffer(globalRaw);
    if (status != NERR_Success) return Failure(status);
    if (globalEntriesRead != globalTotalEntries ||
        (globalEntriesRead != 0 && globalRaw == nullptr)) {
        return Failure(ERROR_MORE_DATA);
    }

    std::vector<GroupInfo> groups;
    groups.reserve(static_cast<size_t>(localEntriesRead) + globalEntriesRead);
    auto addGroup = [&](LPCWSTR name, bool isLocal) -> GroupQueryResult {
        GroupInfo group{name, L"", isLocal};
        if (fetchSids) {
            DWORD sidError = ERROR_SUCCESS;
            if (!LookupGroupSid(group.name, group.sid, sidError)) {
                GroupQueryResult failure = Failure(sidError);
                failure.errorMessage =
                    L"cannot resolve SID for group '" + group.name +
                    L"': " + failure.errorMessage;
                return failure;
            }
        }
        groups.push_back(std::move(group));
        return {true, ERROR_SUCCESS, {}, {}};
    };

    for (DWORD i = 0; i < localEntriesRead; ++i) {
        GroupQueryResult added = addGroup(localRaw[i].lgrui0_name, true);
        if (!added.success) return added;
    }
    for (DWORD i = 0; i < globalEntriesRead; ++i) {
        GroupQueryResult added = addGroup(globalRaw[i].grui0_name, false);
        if (!added.success) return added;
    }

    std::sort(groups.begin(), groups.end(), GroupLess);
    groups.erase(std::unique(groups.begin(), groups.end(), SameGroup),
                 groups.end());
    return {true, ERROR_SUCCESS, {}, std::move(groups)};
}
