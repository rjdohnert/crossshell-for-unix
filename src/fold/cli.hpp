#pragma once

#include "options.hpp"

namespace FoldUtility {

class CommandLine {
public:
    static Options parse(int argc, wchar_t* argv[]);
    static void print_help();
    static void print_version();
};

}
