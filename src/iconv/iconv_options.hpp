#pragma once

#include "iconv_types.hpp"

class IconvOptionsParser {
public:
    static bool Parse(int argc, char* argv[], IconvOptions& options, std::string& error);
    static void PrintHelp();
    static void PrintVersion();
};
