#pragma once

#include "delete_options.hpp"

class CommandLineParser {
public:
    static bool Parse(int argc, wchar_t* argv[], DeleteOptions& options,
                      std::wstring& error, bool& helpRequested,
                      bool& versionRequested);
    static void PrintHelp();
    static void PrintVersion();
};
