#include "command_line_parser.hpp"

#include "string_utils.hpp"

bool CommandLineParser::Parse(int argc, wchar_t* argv[],
                              DeleteOptions& options, std::wstring& error,
                              bool& helpRequested, bool& versionRequested) {
    bool positionalOnly = false;
    bool loginSpecified = false;
    for (int i = 1; i < argc; ++i) {
        const std::wstring argument =
            argv[i] == nullptr ? L"" : std::wstring(argv[i]);
        if (!positionalOnly && argument == L"--") {
            positionalOnly = true;
            continue;
        }
        if (!positionalOnly &&
            (argument == L"-h" || argument == L"--help" ||
             argument == L"/?")) {
            helpRequested = true;
            return true;
        }
        if (!positionalOnly &&
            (argument == L"-V" || argument == L"--version")) {
            versionRequested = true;
            return true;
        }
        if (!positionalOnly &&
            (argument == L"-R" || argument == L"--root")) {
            error = L"Option " + argument +
                    L" is not supported on Windows; profile paths are resolved "
                    L"from the account SID.";
            return false;
        }
        if (!positionalOnly &&
            (argument == L"-Z" || argument == L"--selinux-user")) {
            error = L"Option " + argument +
                    L" is not supported on Windows.";
            return false;
        }
        if (!positionalOnly &&
            (argument == L"-f" || argument == L"--force")) {
            options.force = true;
            continue;
        }
        if (!positionalOnly &&
            (argument == L"-r" || argument == L"--remove")) {
            options.removeHomeAndProfile = true;
            continue;
        }
        if (!positionalOnly &&
            (argument == L"-v" || argument == L"--verbose")) {
            options.verbose = true;
            continue;
        }
        if (!positionalOnly && argument == L"--pipe") {
            options.pipeMode = true;
            continue;
        }
        if (!positionalOnly && !argument.empty() &&
            argument[0] == L'-') {
            error = L"Unrecognized option: " + StringUtils::SafeText(argument);
            return false;
        }

        if (loginSpecified) {
            error = L"Only one login name may be specified.";
            return false;
        }
        options.username = argument;
        loginSpecified = true;
    }

    if (options.pipeMode && !options.username.empty()) {
        error = L"--pipe cannot be combined with a login name.";
        return false;
    }
    return true;
}

void CommandLineParser::PrintHelp() {
    std::wcout << LR"(userdel(1)              CrossShell for UNIX Reference Manual                   userdel(1)

    NAME
        userdel - delete a local Windows user account

    SYNOPSIS
        userdel [OPTIONS] LOGIN
        userdel --pipe [OPTIONS]

    DESCRIPTION
        Deletes a local Windows account. Account names are resolved against the
        local computer, not a similarly named domain account.

    OPTIONS
        -f, --force
            Log off local sessions and terminate accessible processes owned by
            the account before deletion. Failure to do so aborts deletion.

        -r, --remove
            Remove the Windows user profile and the account's configured home
            directory after the account is deleted.

        --pipe
            Read one username or comma-separated usernames per input line.

        -v, --verbose
            Show progress and cleanup results.

        -h, --help, /?
            Display this reference manual and exit.

        -V, --version
            Display version information.

    SECURITY
        Names are validated before use. Profile deletion uses the local account
        SID and Windows profile APIs; it does not construct deletion paths from
        the supplied login name. The --root and --selinux-user options are not
        supported on Windows and are rejected.

    BATCH INPUT
        Blank lines and lines whose first non-whitespace character is # are
        ignored. Other lines contain a single username or a comma-separated
        list of usernames. Colon-delimited records are rejected. Input is UTF-8
        and each line is limited to 64 KiB. Any invalid or failed entry results
        in a nonzero exit status.

    EXIT STATUS
        0          All requested operations succeeded.
        1          The local account does not exist.
        2          Invalid syntax, account name, or unsafe path.
        4          Access, Windows API, or post-deletion cleanup failure.

    EXAMPLES
        userdel testuser
            Delete a local account while retaining its profile.

        userdel -r testuser
            Delete a local account and its profile/home directory.

        userdel -f -r loggedin_user
            Log off the user's sessions, stop its processes, and remove it.

        type deprovision_list.txt | userdel -r --verbose
            Delete users listed one per line or comma-separated.

    CrossShell for UNIX                                                     userdel(1)
    )";
}

void CommandLineParser::PrintVersion() {
    std::wcout << L"userdel 3.0.0\n";
    std::wcout << L"Copyright (C) 2026, Roberto J Dohnert.\n";
}
