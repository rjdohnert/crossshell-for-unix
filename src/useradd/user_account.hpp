#pragma once

#include "useradd.hpp"

struct UserAccount {
    std::wstring username;
    std::wstring password;
    std::wstring comment;
    std::wstring fullName;
    std::wstring homeDir;
    std::wstring skeletonDir;
    std::wstring primaryGroup = L"Users";
    std::vector<std::wstring> supplementaryGroups;
    DWORD accountExpires = TIMEQ_FOREVER;
    bool createHomeDir = true;
    bool createUserGroup = false;
    bool passwordNeverExpires = false;
    bool accountDisabled = false;
    bool mustChangePassword = false;

    ~UserAccount() {
        if (!password.empty()) {
            SecureZeroMemory(password.data(),
                             password.size() * sizeof(wchar_t));
        }
    }
};
