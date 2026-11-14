#pragma once

#include <string>
#include <vector>

struct GroupInfo {
    std::wstring name;
    std::wstring sid;
    bool isLocal = true;
};

struct CommandOptions {
    std::vector<std::wstring> usernames;
    std::wstring delimiter = L" ";
    bool showSid = false;
    bool showType = false;
    bool quiet = false;
    bool verbose = false;
    bool showHelp = false;
    bool showVersion = false;
    bool readFromStdin = false;
};

struct GroupQueryResult {
    bool success = false;
    unsigned long errorCode = 0;
    std::wstring errorMessage;
    std::vector<GroupInfo> groups;
};
