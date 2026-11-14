#define WIN32_LEAN_AND_MEAN
#include "id_identity.hpp"

#include <Windows.h>
#include <lm.h>
#include <sddl.h>

#include <algorithm>
#include <vector>

namespace {

class ScopedHandle {
public:
    explicit ScopedHandle(HANDLE handle = nullptr) : handle_(handle) {}
    ~ScopedHandle() { if (handle_ && handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_); }
    ScopedHandle(const ScopedHandle&) = delete;
    ScopedHandle& operator=(const ScopedHandle&) = delete;
    HANDLE* Receive() {
        if (handle_ && handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_);
        handle_ = nullptr;
        return &handle_;
    }
    HANDLE Get() const { return handle_; }
private:
    HANDLE handle_;
};

class NetBuffer {
public:
    ~NetBuffer() { if (buffer_) NetApiBufferFree(buffer_); }
    BYTE** Receive() { return &buffer_; }
    void* Get() const { return buffer_; }
private:
    BYTE* buffer_ = nullptr;
};

std::wstring WinError(const wchar_t* operation, DWORD code) {
    return std::wstring(operation) + L" (Windows error " + std::to_wstring(code) + L")";
}

bool GetTokenBuffer(HANDLE token, TOKEN_INFORMATION_CLASS informationClass, std::vector<BYTE>& buffer,
                    std::wstring& error) {
    DWORD required = 0;
    SetLastError(ERROR_SUCCESS);
    GetTokenInformation(token, informationClass, nullptr, 0, &required);
    const DWORD queryError = GetLastError();
    if (required == 0 || queryError != ERROR_INSUFFICIENT_BUFFER) {
        error = WinError(L"GetTokenInformation size query failed", queryError);
        return false;
    }
    buffer.resize(required);
    if (!GetTokenInformation(token, informationClass, buffer.data(), required, &required)) {
        error = WinError(L"GetTokenInformation failed", GetLastError());
        return false;
    }
    return true;
}

bool ResolveSid(PSID sid, AccountInfo& info, std::wstring& error) {
    if (!sid || !IsValidSid(sid)) {
        error = L"Windows returned an invalid account SID";
        return false;
    }
    LPWSTR sidText = nullptr;
    if (!ConvertSidToStringSidW(sid, &sidText)) {
        error = WinError(L"ConvertSidToStringSid failed", GetLastError());
        return false;
    }
    info.sidString = sidText;
    LocalFree(sidText);

    DWORD nameLength = 0;
    DWORD domainLength = 0;
    SID_NAME_USE use{};
    SetLastError(ERROR_SUCCESS);
    LookupAccountSidW(nullptr, sid, nullptr, &nameLength, nullptr, &domainLength, &use);
    const DWORD lookupError = GetLastError();
    if (lookupError != ERROR_INSUFFICIENT_BUFFER) {
        info.accountName = info.sidString;
        return true;
    }
    std::vector<wchar_t> name(nameLength);
    std::vector<wchar_t> domain(domainLength);
    if (!LookupAccountSidW(nullptr, sid, name.data(), &nameLength, domain.data(), &domainLength, &use)) {
        info.accountName = info.sidString;
        return true;
    }
    info.accountName.assign(name.data());
    if (domainLength > 1 && domain[0] != L'\0') info.accountName = std::wstring(domain.data()) + L"\\" + info.accountName;
    return true;
}

bool LookupName(const std::wstring& name, std::vector<BYTE>& sidBuffer, std::wstring& error) {
    DWORD sidSize = 0;
    DWORD domainSize = 0;
    SID_NAME_USE use{};
    SetLastError(ERROR_SUCCESS);
    LookupAccountNameW(nullptr, name.c_str(), nullptr, &sidSize, nullptr, &domainSize, &use);
    const DWORD queryError = GetLastError();
    if (queryError != ERROR_INSUFFICIENT_BUFFER || sidSize == 0) {
        error = WinError(L"account lookup failed", queryError);
        return false;
    }
    sidBuffer.resize(sidSize);
    std::vector<wchar_t> domain(domainSize);
    if (!LookupAccountNameW(nullptr, name.c_str(), sidBuffer.data(), &sidSize, domain.data(), &domainSize, &use)) {
        error = WinError(L"account lookup failed", GetLastError());
        return false;
    }
    return true;
}

bool AddGroupByName(const std::wstring& name, UserTokenData& data, std::wstring& error) {
    std::vector<BYTE> sid;
    if (!LookupName(name, sid, error)) return false;
    AccountInfo group;
    if (!ResolveSid(sid.data(), group, error)) return false;
    const auto duplicate = std::find_if(data.groups.begin(), data.groups.end(),
        [&group](const AccountInfo& existing) { return existing.sidString == group.sidString; });
    if (duplicate == data.groups.end()) data.groups.push_back(std::move(group));
    return true;
}

void AddUniqueGroup(AccountInfo group, UserTokenData& data) {
    const auto duplicate = std::find_if(data.groups.begin(), data.groups.end(),
        [&group](const AccountInfo& existing) { return existing.sidString == group.sidString; });
    if (duplicate == data.groups.end()) data.groups.push_back(std::move(group));
}

bool ResolvePrimaryGroup(PSID userSid, DWORD primaryGroupRid, AccountInfo& group, std::wstring& error) {
    std::vector<BYTE> domainSid(SECURITY_MAX_SID_SIZE);
    DWORD domainSidSize = static_cast<DWORD>(domainSid.size());
    if (!GetWindowsAccountDomainSid(userSid, domainSid.data(), &domainSidSize)) {
        error = WinError(L"could not resolve the account domain SID", GetLastError());
        return false;
    }
    PSID domain = domainSid.data();
    PUCHAR subAuthorityCount = GetSidSubAuthorityCount(domain);
    if (!subAuthorityCount || *subAuthorityCount >= SID_MAX_SUB_AUTHORITIES) {
        error = L"account domain SID has no room for a primary-group identifier";
        return false;
    }
    const DWORD newCount = static_cast<DWORD>(*subAuthorityCount) + 1;
    *subAuthorityCount = static_cast<UCHAR>(newCount);
    *GetSidSubAuthority(domain, newCount - 1) = primaryGroupRid;
    return ResolveSid(domain, group, error);
}

bool ResolveAccountGroups(const std::wstring& suppliedName, const std::wstring& server,
                          const std::wstring& accountName, PSID userSid,
                          UserTokenData& data, std::wstring& error) {
    NetBuffer userInfoBuffer;
    const NET_API_STATUS userStatus = NetUserGetInfo(
        server.empty() ? nullptr : server.c_str(), accountName.c_str(), 4, userInfoBuffer.Receive());
    if (userStatus != NERR_Success || !userInfoBuffer.Get()) {
        error = L"cannot query primary group for '" + suppliedName + L"' (NetUserGetInfo status " +
                std::to_wstring(userStatus) + L")";
        return false;
    }
    const auto* userInfo = static_cast<const USER_INFO_4*>(userInfoBuffer.Get());
    if (!ResolvePrimaryGroup(userSid, userInfo->usri4_primary_group_id, data.primaryGroup, error)) return false;
    data.groups.push_back(data.primaryGroup);

    NetBuffer globalGroups;
    DWORD entriesRead = 0;
    DWORD totalEntries = 0;
    NET_API_STATUS status = NetUserGetGroups(
        server.empty() ? nullptr : server.c_str(), accountName.c_str(), 0, globalGroups.Receive(),
        MAX_PREFERRED_LENGTH, &entriesRead, &totalEntries);
    if (status != NERR_Success) {
        error = L"cannot query global groups for '" + suppliedName + L"' (NetUserGetGroups status " +
                std::to_wstring(status) + L")";
        return false;
    }
    const auto* global = static_cast<const GROUP_USERS_INFO_0*>(globalGroups.Get());
    for (DWORD i = 0; global && i < entriesRead; ++i) {
        if (!AddGroupByName(global[i].grui0_name, data, error)) return false;
    }

    NetBuffer localGroups;
    entriesRead = 0;
    totalEntries = 0;
    status = NetUserGetLocalGroups(
        server.empty() ? nullptr : server.c_str(), accountName.c_str(), 0, LG_INCLUDE_INDIRECT,
        localGroups.Receive(), MAX_PREFERRED_LENGTH, &entriesRead, &totalEntries);
    if (status != NERR_Success) {
        error = L"cannot query local groups for '" + suppliedName + L"' (NetUserGetLocalGroups status " +
                std::to_wstring(status) + L")";
        return false;
    }
    const auto* local = static_cast<const LOCALGROUP_USERS_INFO_0*>(localGroups.Get());
    for (DWORD i = 0; local && i < entriesRead; ++i) {
        if (!AddGroupByName(local[i].lgrui0_name, data, error)) return false;
    }
    return true;
}

bool ResolveServer(const std::wstring& suppliedName, std::wstring& accountName,
                   std::wstring& server, NetBuffer& dcBuffer, std::wstring& error) {
    const size_t separator = suppliedName.find_last_of(L'\\');
    if (separator == std::wstring::npos) {
        accountName = suppliedName;
        return true;
    }
    const std::wstring domain = suppliedName.substr(0, separator);
    accountName = suppliedName.substr(separator + 1);
    if (domain.empty() || domain == L".") return true;

    LPBYTE dcName = nullptr;
    const NET_API_STATUS status = NetGetAnyDCName(nullptr, domain.c_str(), &dcName);
    if (status != NERR_Success) {
        error = L"cannot locate a domain controller for '" + domain + L"' (NetGetAnyDCName status " +
                std::to_wstring(status) + L")";
        return false;
    }
    *dcBuffer.Receive() = dcName;
    server = reinterpret_cast<const wchar_t*>(dcBuffer.Get());
    return true;
}

}

bool IdIdentity::GetCurrentProcessData(UserTokenData& data, std::wstring& error) {
    ScopedHandle token;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, token.Receive())) {
        error = WinError(L"OpenProcessToken failed", GetLastError());
        return false;
    }

    std::vector<BYTE> userBuffer;
    if (!GetTokenBuffer(token.Get(), TokenUser, userBuffer, error)) return false;
    const auto* user = reinterpret_cast<const TOKEN_USER*>(userBuffer.data());
    if (!ResolveSid(user->User.Sid, data.user, error)) return false;

    std::vector<BYTE> primaryBuffer;
    if (!GetTokenBuffer(token.Get(), TokenPrimaryGroup, primaryBuffer, error)) return false;
    const auto* primary = reinterpret_cast<const TOKEN_PRIMARY_GROUP*>(primaryBuffer.data());
    if (!ResolveSid(primary->PrimaryGroup, data.primaryGroup, error)) return false;
    AddUniqueGroup(data.primaryGroup, data);

    std::vector<BYTE> groupsBuffer;
    if (!GetTokenBuffer(token.Get(), TokenGroups, groupsBuffer, error)) return false;
    const auto* groups = reinterpret_cast<const TOKEN_GROUPS*>(groupsBuffer.data());
    for (DWORD i = 0; i < groups->GroupCount; ++i) {
        if ((groups->Groups[i].Attributes & SE_GROUP_ENABLED) == 0) continue;
        AccountInfo group;
        if (!ResolveSid(groups->Groups[i].Sid, group, error)) return false;
        AddUniqueGroup(std::move(group), data);
    }
    return true;
}

bool IdIdentity::GetUserDataByName(const std::wstring& username, UserTokenData& data, std::wstring& error) {
    std::vector<BYTE> userSid;
    if (!LookupName(username, userSid, error)) return false;
    if (!ResolveSid(userSid.data(), data.user, error)) return false;

    std::wstring accountName;
    std::wstring server;
    NetBuffer dcBuffer;
    if (!ResolveServer(username, accountName, server, dcBuffer, error)) return false;
    return ResolveAccountGroups(username, server, accountName, userSid.data(), data, error);
}
