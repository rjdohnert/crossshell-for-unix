#pragma once

#include "id_types.hpp"

class IdOptionsParser {
public:
    static bool Parse(int argc, wchar_t* argv[], IdOptions& options, std::wstring& error);
    static void PrintUsage();
    static void PrintVersion();
};
