#pragma once

#include "userdel.hpp"

class SecurityUtils {
public:
    static bool GetLocalComputerName(std::wstring& computerName,
                                     std::wstring& error);
    static bool GetUserSidString(const std::wstring& username,
                                 std::wstring& sidString,
                                 std::wstring& error);
    static bool IsCurrentUser(const std::wstring& sidString,
                              std::wstring& error);
};
