#ifndef CROSSSHELL_HEAD_OPTIONS_HPP
#define CROSSSHELL_HEAD_OPTIONS_HPP

#include <string>
#include <vector>

class HeadOptions {
public:
    long long lineCount = 10;
    long long byteCount = 0;
    bool useBytes = false;
    bool quiet = false;
    bool verbose = false;
    int outputFormat = 0;
    std::string pipeCommand;
    std::vector<std::string> files;

    static void printUsage(const char* progName);
    static void printVersion();
    static bool parseInt(const std::string& str, long long& value);
    static bool parse(int argc, char* argv[], HeadOptions& options);
};

#endif
