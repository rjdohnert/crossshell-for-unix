#pragma once

#include "user_account.hpp"

class WindowsUserManager {
public:
    static int CreateAccount(const UserAccount& user,
                             std::wstring& errorMessage);

private:
    static NET_API_STATUS AddUserToGroup(const std::wstring& username,
                                         const std::wstring& groupName);
    static std::wstring FormatNetError(NET_API_STATUS status);
};
