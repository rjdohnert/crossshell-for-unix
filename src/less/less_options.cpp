#include "less_options.hpp"

#include <iostream>

void LessOptions::printHelp() {
    std::cout << R"(less(1)             CrossShell for UNIX Reference Manual                 less(1)

    NAME
        less - terminal pager for viewing text files interactively

    SYNOPSIS
        less [OPTIONS] [FILE...]

    OPTIONS
        -N, --LINE-NUMBERS
            Display line numbers.

        -q, --quiet
            Operate quietly.

        -h, --help
            Display this reference manual.

        -V, --version
            Display version information.

    NAVIGATION
        j, Down, Enter      Scroll down one line.
        k, Up, y             Scroll up one line.
        f, Space, PgDn       Scroll forward one window.
        b, PgUp              Scroll backward one window.
        g, Home               Go to the beginning.
        G, End                Go to the end.
        /pattern, ?pattern   Search forward or backward.
        n, N                 Repeat the last search.
        q, Q                 Exit the pager.
)";
}

bool LessOptions::parse(int argc, char* argv[], LessOptions& options) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "-h" || arg == "--help" || arg == "/?") {
            options.showHelp = true;
            return true;
        }
        if (arg == "-V" || arg == "--version") {
            options.showVersion = true;
            return true;
        }
        if (arg == "-N" || arg == "--LINE-NUMBERS") {
            options.showLineNumbers = true;
        } else if (arg == "-q" || arg == "--quiet") {
            options.quiet = true;
        } else if (arg.size() > 1 && arg[0] == '-' && arg != "-") {
            std::cerr << "less: unrecognized option: " << arg << "\n";
            return false;
        } else {
            options.files.push_back(arg);
        }
    }
    if (options.files.empty()) options.files.push_back("-");
    return true;
}
