#pragma once

#include "user_account.hpp"

struct UserAddOptions {
    UserAccount account;
    bool verbose = false;
    bool pipeMode = false;
    bool stdinPassword = false;
    bool helpRequested = false;
    bool versionRequested = false;
};

class CommandLineParser {
public:
    static bool Parse(int argc, wchar_t* argv[], UserAddOptions& options,
                      std::wstring& error);
    static void PrintHelp();
    static void PrintVersion();
};
