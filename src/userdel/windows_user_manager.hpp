#pragma once

#include "delete_options.hpp"

class WindowsUserManager {
public:
    static int DeleteAccount(const DeleteOptions& options,
                             std::wstring& errorMessage);

private:
    static bool PrepareUserSessions(const std::wstring& username, bool force,
                                    bool verbose,
                                    std::wstring& errorMessage);
    static bool TerminateUserProcesses(const std::wstring& sidString,
                                       bool verbose,
                                       std::wstring& errorMessage);
    static bool DeleteHomeDirectory(const std::wstring& homeDirectory,
                                    std::wstring& errorMessage);
    static bool GetProfileDirectory(const std::wstring& sidString,
                                    bool& profileRegistered,
                                    std::wstring& profileDirectory,
                                    std::wstring& errorMessage);
    static bool DeleteUserProfile(const std::wstring& sidString,
                                  const std::wstring& profileDirectory,
                                  std::wstring& errorMessage);
    static NET_API_STATUS GetHomeDirectory(const std::wstring& username,
                                           std::wstring& homeDirectory);
    static std::wstring FormatNetError(NET_API_STATUS status);
};
