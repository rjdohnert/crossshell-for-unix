#include "head_options.hpp"

#include <cctype>
#include <cstdlib>
#include <iostream>
#include <sstream>

void HeadOptions::printUsage(const char*) {
    std::cout << R"HELP(head(1)                 CrossShell for UNIX Reference Manual                  head(1)

    NAME
        head - Output the first part of files or standard input.

    SYNOPSIS
        head [OPTIONS] [FILE...]

    OPTIONS
        -n, --lines NUM
            Print the first NUM lines (default: 10).
        -NUM
            Traditional shorthand for -n NUM.
        -c, --bytes NUM
            Print the first NUM bytes.
        -q, --quiet
            Suppress file-name headers.
        -v, --verbose
            Always print file-name headers.
        --json, --csv, --table
            Format the selected content as a JSON object, CSV row, or table.
        --pipe COMMAND
            Stream the formatted output to COMMAND and return its failure status.
        --
            End option processing.
        -h, --help
            Display this help.
        -V, --version
            Display version information.
)HELP";
}

void HeadOptions::printVersion() {
    std::cout << "head 1.0\n";
}

bool HeadOptions::parseInt(const std::string& str, long long& value) {
    if (str.empty()) return false;
    std::stringstream stream(str);
    stream >> value;
    return !stream.fail() && stream.eof() && value >= 0;
}

bool HeadOptions::parse(int argc, char* argv[], HeadOptions& options) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--") {
            for (int j = i + 1; j < argc; ++j) options.files.push_back(argv[j]);
            break;
        }
        if (arg == "-") {
            options.files.push_back(arg);
        } else if (arg == "--json") {
            options.outputFormat = 1;
        } else if (arg == "--csv") {
            options.outputFormat = 2;
        } else if (arg == "--table") {
            options.outputFormat = 3;
        } else if (arg == "--pipe") {
            if (i + 1 >= argc || argv[i + 1][0] == '\0') {
                std::cerr << "head: option requires a non-empty command -- --pipe\n";
                return false;
            }
            options.pipeCommand = argv[++i];
        } else if (arg == "--help" || arg == "-h" || arg == "/?") {
            printUsage(argv[0]);
            std::exit(0);
        } else if (arg == "--version" || arg == "-V") {
            printVersion();
            std::exit(0);
        } else if (arg == "-q" || arg == "--quiet") {
            options.quiet = true;
            options.verbose = false;
        } else if (arg == "-v" || arg == "--verbose") {
            options.verbose = true;
            options.quiet = false;
        } else if (arg.rfind("--lines=", 0) == 0) {
            long long value = 0;
            const std::string value_text = arg.substr(8);
            if (!parseInt(value_text, value)) {
                std::cerr << "head: illegal line count -- " << value_text << '\n';
                return false;
            }
            options.lineCount = value;
            options.useBytes = false;
        } else if (arg.rfind("--bytes=", 0) == 0) {
            long long value = 0;
            const std::string value_text = arg.substr(8);
            if (!parseInt(value_text, value)) {
                std::cerr << "head: illegal byte count -- " << value_text << '\n';
                return false;
            }
            options.byteCount = value;
            options.useBytes = true;
        } else if (arg == "-n" || arg == "--lines" || arg == "-c" || arg == "--bytes") {
            if (i + 1 >= argc) {
                std::cerr << "head: option requires an argument -- " << arg << '\n';
                return false;
            }
            long long value = 0;
            const std::string value_text = argv[++i];
            if (!parseInt(value_text, value)) {
                std::cerr << "head: illegal " << ((arg == "-n" || arg == "--lines") ? "line" : "byte")
                          << " count -- " << value_text << '\n';
                return false;
            }
            if (arg == "-n" || arg == "--lines") {
                options.lineCount = value;
                options.useBytes = false;
            } else {
                options.byteCount = value;
                options.useBytes = true;
            }
        } else if (arg.size() > 1 && arg[0] == '-') {
            if (std::isdigit(static_cast<unsigned char>(arg[1]))) {
                long long value = 0;
                if (!parseInt(arg.substr(1), value)) {
                    std::cerr << "head: illegal line count -- " << arg.substr(1) << '\n';
                    return false;
                }
                options.lineCount = value;
                options.useBytes = false;
                continue;
            }
            for (size_t j = 1; j < arg.size(); ++j) {
                const char option = arg[j];
                if (option == 'h') {
                    printUsage(argv[0]);
                    std::exit(0);
                }
                if (option == 'q') {
                    options.quiet = true;
                    options.verbose = false;
                } else if (option == 'v') {
                    options.verbose = true;
                    options.quiet = false;
                } else if (option == 'n' || option == 'c') {
                    std::string value_text;
                    if (j + 1 < arg.size()) {
                        value_text = arg.substr(j + 1);
                        j = arg.size();
                    } else if (i + 1 < argc) {
                        value_text = argv[++i];
                    } else {
                        std::cerr << "head: option requires an argument -- " << option << '\n';
                        return false;
                    }
                    long long value = 0;
                    if (!parseInt(value_text, value)) {
                        std::cerr << "head: illegal " << (option == 'n' ? "line" : "byte")
                                  << " count -- " << value_text << '\n';
                        return false;
                    }
                    if (option == 'n') {
                        options.lineCount = value;
                        options.useBytes = false;
                    } else {
                        options.byteCount = value;
                        options.useBytes = true;
                    }
                } else {
                    std::cerr << "head: unknown option -- " << option << '\n';
                    printUsage(argv[0]);
                    return false;
                }
            }
        } else {
            options.files.push_back(arg);
        }
    }

    if (options.files.empty()) options.files.push_back("-");
    return true;
}
