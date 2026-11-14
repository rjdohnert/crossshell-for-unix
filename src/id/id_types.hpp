#pragma once

#include <string>
#include <vector>

struct AccountInfo {
    std::wstring sidString;
    std::wstring accountName;
};

struct UserTokenData {
    AccountInfo user;
    AccountInfo primaryGroup;
    std::vector<AccountInfo> groups;
};

enum class IdOutputFormat {
    Standard,
    Json,
    Csv,
    Table
};

struct IdOptions {
    bool optUser = false;
    bool optGroup = false;
    bool optGroups = false;
    bool optName = false;
    bool realId = false;
    std::wstring targetUser;
    std::wstring pipeCommand;
    IdOutputFormat format = IdOutputFormat::Standard;
    bool showHelp = false;
    bool showVersion = false;
};
