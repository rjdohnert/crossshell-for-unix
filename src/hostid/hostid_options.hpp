#pragma once

#include "hostid_types.hpp"

class HostidOptionsParser {
public:
    static bool Parse(int argc, char* argv[], HostidOptions& options, std::string& error);
    static void PrintUsage();
    static void PrintVersion();
};
