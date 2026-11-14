#pragma once

#include "install_types.hpp"

#include <string>

class InstallOptionsParser {
public:
    static bool Parse(int argc, char* argv[], InstallOptions& options, std::string& error);
    static void PrintHelp();
    static void PrintVersion();
};
