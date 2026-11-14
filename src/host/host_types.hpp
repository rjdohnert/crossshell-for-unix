#pragma once

#include <string>
#include <vector>

enum class OutputFormat {
    Standard,
    Json,
    Csv,
    Table
};

struct HostOptions {
    std::wstring target;
    std::wstring server;
    std::vector<std::wstring> queryTypes;
    bool queryAll = false;
    OutputFormat format = OutputFormat::Standard;
    std::wstring pipeCommand;
    bool showHelp = false;
    bool showVersion = false;
};

struct ResolvedRecord {
    std::wstring query;
    std::wstring type;
    std::wstring value;
};
