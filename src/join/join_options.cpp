#include "join_options.hpp"

#include <climits>
#include <iostream>
#include <string>

namespace {
bool parsePositiveInt(const wchar_t* text, int& value) {
    if (!text || !*text) return false;
    int parsed = 0;
    for (const wchar_t* p = text; *p; ++p) {
        if (*p < L'0' || *p > L'9') return false;
        const int digit = *p - L'0';
        if (parsed > (INT_MAX - digit) / 10) return false;
        parsed = parsed * 10 + digit;
    }
    if (parsed <= 0) return false;
    value = parsed;
    return true;
}

bool parseFileNumber(const wchar_t* text, int& value) {
    if (!parsePositiveInt(text, value) || (value != 1 && value != 2)) {
        std::wcerr << L"join: file number must be 1 or 2\n";
        return false;
    }
    return true;
}
}

void JoinOptions::printHelp() {
    std::wcout << LR"(join(1)             CrossShell for UNIX Reference Manual                 join(1)

    NAME
        join - join lines of two files on a common field

    SYNOPSIS
        join [OPTIONS] FILE1 FILE2

    OPTIONS
        -1 FIELD, -2 FIELD
            Join on the specified 1-based field of FILE1 or FILE2.

        -j FIELD
            Set both join fields.

        -t CHAR
            Use a single character as input and output field separator.

        -a FILENO
            Print unpairable lines from file 1 or 2.

        -v FILENO
            Print only unpairable lines from file 1 or 2.

        --json, --csv, --table
            Format the complete joined output as JSON, CSV, or a table.

        --pipe COMMAND
            Send output through the specified pipe command.

        -h, --help
            Display this reference manual.

        -V, --version
            Display version information.
)"; 
}

bool JoinOptions::parse(int argc, wchar_t* argv[], JoinOptions& opts) {
    std::wstring files[2];
    int fileCount = 0;
    for (int i = 1; i < argc; ++i) {
        const std::wstring arg = argv[i];
        auto requireValue = [&](const wchar_t* option) {
            if (i + 1 < argc) return true;
            std::wcerr << L"join: " << option << L" requires an argument\n";
            return false;
        };
        auto parseField = [&](int& field, const wchar_t* option) {
            if (!requireValue(option)) return false;
            if (!parsePositiveInt(argv[++i], field)) {
                std::wcerr << L"join: " << option << L" requires a positive integer\n";
                return false;
            }
            return true;
        };

        if (arg == L"-h" || arg == L"--help" || arg == L"/?") {
            opts.showHelp = true;
            return true;
        } else if (arg == L"-V" || arg == L"--version") {
            opts.showVersion = true;
            return true;
        } else if (arg == L"-1") {
            if (!parseField(opts.field1, L"-1")) return false;
        } else if (arg == L"-2") {
            if (!parseField(opts.field2, L"-2")) return false;
        } else if (arg == L"-j") {
            int field = 0;
            if (!parseField(field, L"-j")) return false;
            opts.field1 = opts.field2 = field;
        } else if (arg == L"-t") {
            if (!requireValue(L"-t")) return false;
            const std::wstring delimiter = argv[++i];
            if (delimiter.size() != 1) {
                std::wcerr << L"join: -t requires exactly one character\n";
                return false;
            }
            opts.delim = delimiter.front();
        } else if (arg == L"-a" || arg == L"-v") {
            if (!requireValue(arg.c_str())) return false;
            int fileNumber = 0;
            if (!parseFileNumber(argv[++i], fileNumber)) return false;
            bool& flag = arg == L"-a"
                ? (fileNumber == 1 ? opts.includeUnpaired1 : opts.includeUnpaired2)
                : (fileNumber == 1 ? opts.unpairedOnly1 : opts.unpairedOnly2);
            flag = true;
        } else if (arg == L"--json") {
            opts.outputFormat = 1;
        } else if (arg == L"--csv") {
            opts.outputFormat = 2;
        } else if (arg == L"--table") {
            opts.outputFormat = 3;
        } else if (arg == L"--pipe") {
            if (!requireValue(L"--pipe")) return false;
            opts.pipeCommand = argv[++i];
            if (opts.pipeCommand.empty()) {
                std::wcerr << L"join: --pipe command must not be empty\n";
                return false;
            }
        } else if (arg.size() > 1 && arg[0] == L'-' && arg != L"-") {
            std::wcerr << L"join: unknown option " << arg << L"\n";
            return false;
        } else if (fileCount < 2) {
            files[fileCount++] = arg;
        } else {
            std::wcerr << L"join: requires exactly two files\n";
            return false;
        }
    }

    if (fileCount != 2) {
        std::wcerr << L"join: requires exactly two files\n";
        return false;
    }
    if (files[0] == L"-" && files[1] == L"-") {
        std::wcerr << L"join: standard input may be specified only once\n";
        return false;
    }
    opts.file1 = std::move(files[0]);
    opts.file2 = std::move(files[1]);
    return true;
}
