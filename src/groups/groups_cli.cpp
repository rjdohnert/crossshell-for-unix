#include "groups_cli.hpp"

#include <iostream>
#include <utility>

namespace {
bool ReadDelimiter(int& index, int argc, wchar_t* argv[],
                   std::wstring& delimiter, std::wstring& error) {
    if (index + 1 >= argc || argv[index + 1] == nullptr ||
        argv[index + 1][0] == L'-') {
        error = L"--delimiter requires an argument; use --delimiter=VALUE "
                L"for values beginning with '-'";
        return false;
    }
    delimiter = argv[++index];
    if (delimiter == L"\\n") delimiter = L"\n";
    if (delimiter == L"\\t") delimiter = L"\t";
    return true;
}
}

bool CommandLineParser::Parse(int argc, wchar_t* argv[],
                              CommandOptions& options,
                              std::wstring& error) {
    options = CommandOptions{};
    error.clear();
    bool positionalOnly = false;

    for (int i = 1; i < argc; ++i) {
        if (argv[i] == nullptr) {
            error = L"invalid null argument";
            return false;
        }
        const std::wstring argument = argv[i];
        if (argument.empty()) {
            error = L"empty arguments are not valid";
            return false;
        }
        if (!positionalOnly && argument == L"--") {
            positionalOnly = true;
            continue;
        }
        if (!positionalOnly &&
            (argument == L"-h" || argument == L"--help" ||
             argument == L"/?" || argument == L"-?")) {
            options.showHelp = true;
            return true;
        }
        if (!positionalOnly &&
            (argument == L"-V" || argument == L"--version")) {
            options.showVersion = true;
            return true;
        }
        if (!positionalOnly &&
            (argument == L"-s" || argument == L"--sid")) {
            options.showSid = true;
            continue;
        }
        if (!positionalOnly &&
            (argument == L"-t" || argument == L"--type")) {
            options.showType = true;
            continue;
        }
        if (!positionalOnly &&
            (argument == L"-q" || argument == L"--quiet")) {
            options.quiet = true;
            continue;
        }
        if (!positionalOnly &&
            (argument == L"-v" || argument == L"--verbose")) {
            options.verbose = true;
            continue;
        }
        if (!positionalOnly &&
            (argument == L"-d" || argument == L"--delimiter")) {
            if (!ReadDelimiter(i, argc, argv, options.delimiter, error)) {
                return false;
            }
            continue;
        }
        if (!positionalOnly &&
            argument.compare(0, 12, L"--delimiter=") == 0) {
            options.delimiter = argument.substr(12);
            if (options.delimiter == L"\\n") options.delimiter = L"\n";
            if (options.delimiter == L"\\t") options.delimiter = L"\t";
            continue;
        }
        if (!positionalOnly && argument == L"-") {
            if (!options.usernames.empty() || options.readFromStdin) {
                error = L"standard input cannot be combined with usernames";
                return false;
            }
            options.readFromStdin = true;
            continue;
        }
        if (!positionalOnly && argument[0] == L'-') {
            error = L"unrecognized option";
            return false;
        }
        if (options.readFromStdin) {
            error = L"standard input cannot be combined with usernames";
            return false;
        }
        options.usernames.push_back(argument);
    }
    return true;
}

void CommandLineParser::PrintHelp() {
    std::wcout << LR"(groups(1)               CrossShell for UNIX Reference Manual                groups(1)

NAME
    groups - display a user's local and global group memberships

SYNOPSIS
    groups [OPTIONS] [USERNAME...]
    groups [OPTIONS] -
    type USERS.txt | groups [OPTIONS]
    Get-Content USERS.txt | groups [OPTIONS]

DESCRIPTION
    Lists the local groups (including indirect memberships) and global groups
    returned by the Windows account-management APIs. With no username, queries
    the current Windows user when standard input is a terminal; redirected
    standard input is read as a username list.

OPTIONS
    -d, --delimiter DELIM
        Separate group entries with DELIM. The default is one space.
        The values \n and \t produce a newline or tab.

    -s, --sid
        Display the Security Identifier for each group. Failure to resolve a
        requested SID is reported as an error instead of silently omitting it.

    -t, --type
        Append [Local] or [Global] to each group name.

    -q, --quiet
        Suppress informational diagnostics; membership results are still printed.

    -v, --verbose
        Display query progress on standard error.

    -h, --help, /?, -?
        Display this help.

    -V, --version
        Display version information.

    --
        Treat remaining arguments as usernames, including names beginning with -.

    -
        Explicitly read UTF-8 usernames from standard input.

INPUT
    Each nonblank line contains a username, optionally as the first field of a
    comma-, semicolon-, or tab-delimited record. The first field may use CSV
    quoting with doubled quotes. Lines whose first non-whitespace character is
    # are comments. A UTF-8 BOM is accepted. Records are limited to 64 KiB.

EXIT STATUS
    0    All user queries succeeded.
    1    A requested user does not exist.
    2    Invalid options, operands, or input records.
    4    Windows account-management, SID lookup, or input/output failure.

EXAMPLES
    groups
        Display memberships for the current user.

    groups DOMAIN\User -s -t
        Display the user's groups, types, and SIDs.

    Get-Content .\users.txt | groups -v
        Query one user per UTF-8 input record.

CrossShell for UNIX                                                       groups(1)
)";
}

void CommandLineParser::PrintVersion() {
    std::wcout << L"groups 3.0.0 (CrossShell for UNIX)\n";
}
