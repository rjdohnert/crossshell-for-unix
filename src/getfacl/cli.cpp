#include "cli.hpp"

#include <ostream>
#include <string_view>

namespace Getfacl {
namespace {

bool ApplyShortOption(wchar_t option, Options& options) {
    switch (option) {
        case L'a':
            options.showAccess = true;
            options.showInheritable = false;
            return true;
        case L'c': options.omitHeader = true; return true;
        case L'd':
            options.showAccess = false;
            options.showInheritable = true;
            return true;
        case L'n': options.numericIds = true; return true;
        case L's': options.skipBaseOnly = true; return true;
        case L'R': options.recursive = true; return true;
        case L'L': options.followSymlinks = true; return true;
        case L'P': options.followSymlinks = false; return true;
        case L't': options.tabular = true; return true;
        default: return false;
    }
}

}  // namespace

bool ParseArguments(int argc, wchar_t* argv[], Options& options,
                    std::wstring& error) {
    bool positionalOnly = false;
    for (int i = 1; i < argc; ++i) {
        if (argv[i] == nullptr) {
            error = L"command line contains a null argument";
            return false;
        }
        const std::wstring_view argument(argv[i]);

        if (!positionalOnly && argument == L"--") {
            positionalOnly = true;
            continue;
        }
        if (!positionalOnly &&
            (argument == L"-h" || argument == L"--help" ||
             argument == L"/?")) {
            options.showHelp = true;
            return true;
        }
        if (!positionalOnly &&
            (argument == L"-v" || argument == L"-V" ||
             argument == L"--version")) {
            options.showVersion = true;
            return true;
        }
        if (!positionalOnly &&
            (argument == L"-a" || argument == L"--access")) {
            ApplyShortOption(L'a', options);
            continue;
        }
        if (!positionalOnly &&
            (argument == L"-c" || argument == L"--omit-header")) {
            ApplyShortOption(L'c', options);
            continue;
        }
        if (!positionalOnly &&
            (argument == L"-d" || argument == L"--default")) {
            ApplyShortOption(L'd', options);
            continue;
        }
        if (!positionalOnly &&
            (argument == L"-n" || argument == L"--numeric")) {
            ApplyShortOption(L'n', options);
            continue;
        }
        if (!positionalOnly &&
            (argument == L"-s" || argument == L"--skip-base")) {
            ApplyShortOption(L's', options);
            continue;
        }
        if (!positionalOnly &&
            (argument == L"-R" || argument == L"--recursive")) {
            ApplyShortOption(L'R', options);
            continue;
        }
        if (!positionalOnly &&
            (argument == L"-L" || argument == L"--logical")) {
            ApplyShortOption(L'L', options);
            continue;
        }
        if (!positionalOnly &&
            (argument == L"-P" || argument == L"--physical")) {
            ApplyShortOption(L'P', options);
            continue;
        }
        if (!positionalOnly &&
            (argument == L"-t" || argument == L"--tabular")) {
            ApplyShortOption(L't', options);
            continue;
        }
        if (!positionalOnly && argument == L"-") {
            options.readStdin = true;
            continue;
        }
        if (!positionalOnly && argument.size() > 1 &&
            argument.front() == L'-') {
            if (argument.size() > 2 && argument[1] != L'-') {
                for (size_t j = 1; j < argument.size(); ++j) {
                    if (!ApplyShortOption(argument[j], options)) {
                        error = L"unknown option: -";
                        error.push_back(argument[j]);
                        return false;
                    }
                }
                continue;
            }
            error = L"unrecognized option: ";
            error.append(argument);
            return false;
        }
        options.paths.emplace_back(argument);
    }
    return true;
}

void PrintHelp(std::ostream& output) {
    output << R"(getfacl(1)          CrossShell for UNIX Reference Manual                getfacl(1)

NAME
    getfacl - inspect Windows file and directory DACLs

SYNOPSIS
    getfacl [OPTIONS] FILE...
    getfacl - < paths.txt

DESCRIPTION
    Reports the owner, group, DACL state, and ACEs for each target. The
    permission triplets are a POSIX-like summary; the Windows ACE type, flags,
    complete access mask, SID, and raw ACE bytes are also reported so that
    permissions not representable as POSIX rwx are not silently discarded.
    Windows DACL inheritance is not a POSIX default ACL.

OPTIONS
    -a, --access
        Display all DACL entries (default).

    -d, --default
        Display only ACEs marked to inherit to child files or directories.

    -c, --omit-header
        Omit file, owner, group, and table-column headers.

    -n, --numeric
        Print numeric SIDs while retaining the correct user/group type.

    -s, --skip-base
        Skip files whose DACL contains only simple allow ACEs for the owner,
        group, or Everyone SID.

    -R, --recursive
        Inspect the target and its descendants.

    -L, --logical
        Follow directory symlinks during recursion and inspect symlink targets.

    -P, --physical
        Do not recurse into directory symlinks; inspect the link itself.

    -t, --tabular
        Display tab-separated ACE columns.

    -
        Read UTF-8 file paths, one per line, from standard input.

    -h, --help, /?
        Display this manual.

    -v, -V, --version
        Display version information.

EXAMPLES
    getfacl file.txt
    getfacl -R -n C:\Projects
    getfacl -d C:\Projects
    getfacl - < paths.txt

CrossShell for UNIX                                                   getfacl(1)
)";
}

void PrintVersion(std::ostream& output) {
    output << "getfacl 4.0.0\n"
           << "Copyright (C) 2026, Roberto J Dohnert.\n";
}

}  // namespace Getfacl
