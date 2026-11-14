#pragma once

#include <string>
#include <vector>

struct LessOptions {
    bool showLineNumbers{false};
    bool quiet{false};
    bool showHelp{false};
    bool showVersion{false};
    std::vector<std::string> files;

    static bool parse(int argc, char* argv[], LessOptions& options);
    static void printHelp();
};
