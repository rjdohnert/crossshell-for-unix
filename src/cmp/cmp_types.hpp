#pragma once

#include <cstdint>
#include <limits>
#include <string>

namespace CmpUtil {

enum class ExitCode : int {
    Identical = 0,
    Differ = 1,
    Error = 2
};

struct Options {
    std::string file1;
    std::string file2;
    uint64_t skip1 = 0;
    uint64_t skip2 = 0;
    uint64_t limit_bytes = (std::numeric_limits<uint64_t>::max)();
    bool verbose_all = false;
    bool print_bytes = false;
    bool silent = false;
    bool show_help = false;
    bool show_version = false;
};

}
