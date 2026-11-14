#pragma once

#include "hostmap_types.hpp"

class HostmapOptionsParser {
public:
    static bool Parse(int argc, char* argv[], HostmapOptions& options, std::string& error);
    static void PrintHelp();
    static void PrintVersion();
};
