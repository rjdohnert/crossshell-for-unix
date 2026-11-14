#pragma once

#include "host_types.hpp"

class HostOptionsParser {
public:
    static bool Parse(int argc, wchar_t* argv[], HostOptions& options, std::wstring& error);
    static void PrintUsage(const wchar_t* programName);
    static void PrintVersion();
};
