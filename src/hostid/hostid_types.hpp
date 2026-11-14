#pragma once

#include <string>

enum class HostidOutputFormat {
    Standard,
    Json,
    Csv,
    Table
};

struct HostidOptions {
    HostidOutputFormat format = HostidOutputFormat::Standard;
    std::string pipeCommand;
    bool showHelp = false;
    bool showVersion = false;
};

struct HostIdentity {
    unsigned int value = 0;
    std::wstring source;
};
