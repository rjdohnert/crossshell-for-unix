#pragma once

#include <string>

struct JoinOptions {
    int field1{1};
    int field2{1};
    wchar_t delim{L'\0'};
    bool includeUnpaired1{false};
    bool includeUnpaired2{false};
    bool unpairedOnly1{false};
    bool unpairedOnly2{false};
    bool showHelp{false};
    bool showVersion{false};
    std::wstring file1;
    std::wstring file2;
    int outputFormat{0};
    std::wstring pipeCommand;

    static bool parse(int argc, wchar_t* argv[], JoinOptions& options);
    static void printHelp();
};
