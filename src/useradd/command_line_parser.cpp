#include "command_line_parser.hpp"

#include "string_utils.hpp"

bool CommandLineParser::Parse(int argc, wchar_t* argv[],
                              UserAddOptions& options, std::wstring& error) {
    bool positionalOnly = false;
    bool sawCreateHomeOption = false;
    bool sawUserGroupOption = false;
    bool sawNoUserGroupOption = false;

    for (int i = 1; i < argc; ++i) {
        std::wstring argument = argv[i] == nullptr ? L"" : argv[i];
        if (!positionalOnly && argument == L"--") {
            positionalOnly = true;
            continue;
        }

        if (!positionalOnly && (argument == L"-h" || argument == L"--help" ||
                                argument == L"/?")) {
            options.helpRequested = true;
            return true;
        }
        if (!positionalOnly && argument == L"--version") {
            options.versionRequested = true;
            return true;
        }

        std::wstring option = argument;
        std::wstring inlineValue;
        bool hasInlineValue = false;
        if (!positionalOnly && argument.rfind(L"--", 0) == 0) {
            const size_t equals = argument.find(L'=');
            if (equals != std::wstring::npos) {
                option = argument.substr(0, equals);
                inlineValue = argument.substr(equals + 1);
                hasInlineValue = true;
            }
        }

        const auto readValue = [&](std::wstring& value) -> bool {
            if (hasInlineValue) {
                value = inlineValue;
                return true;
            }
            if (i + 1 >= argc || argv[i + 1] == nullptr ||
                argv[i + 1][0] == L'-') {
                error = L"Option " + option + L" requires a value.";
                return false;
            }
            value = argv[++i];
            return true;
        };
        const auto rejectValueForFlag = [&]() -> bool {
            if (hasInlineValue) {
                error = L"Option " + option + L" does not accept a value.";
                return true;
            }
            return false;
        };

        if (!positionalOnly && (option == L"-p" || option == L"--password")) {
            error = L"Plaintext command-line passwords are disabled. Use --stdin-password.";
            return false;
        }
        if (!positionalOnly &&
            (option == L"-r" || option == L"--system" ||
             option == L"-s" || option == L"--shell" ||
             option == L"-u" || option == L"--uid" ||
             option == L"--gid")) {
            error = L"Option " + option +
                    L" is not supported for Windows local accounts.";
            return false;
        }

        if (!positionalOnly &&
            (option == L"-c" || option == L"--comment")) {
            if (!readValue(options.account.comment)) {
                return false;
            }
        } else if (!positionalOnly &&
                   (option == L"-d" || option == L"--home-dir")) {
            if (!readValue(options.account.homeDir)) {
                return false;
            }
        } else if (!positionalOnly &&
                   (option == L"-e" || option == L"--expiredate")) {
            std::wstring value;
            if (!readValue(value) ||
                !StringUtils::ParseExpirationDate(value,
                                                   options.account.accountExpires,
                                                   error)) {
                return false;
            }
        } else if (!positionalOnly &&
                   (option == L"-f" ||
                    option == L"--force-password-change")) {
            if (rejectValueForFlag()) {
                return false;
            }
            options.account.mustChangePassword = true;
        } else if (!positionalOnly &&
                   (option == L"-g" || option == L"--group")) {
            if (!readValue(options.account.primaryGroup)) {
                return false;
            }
            if (StringUtils::Trim(options.account.primaryGroup).empty()) {
                error = L"Local group name cannot be empty.";
                return false;
            }
            options.account.primaryGroup =
                StringUtils::Trim(options.account.primaryGroup);
        } else if (!positionalOnly &&
                   (option == L"-G" || option == L"--groups")) {
            std::wstring value;
            if (!readValue(value) ||
                !StringUtils::ParseGroupList(
                    value, options.account.supplementaryGroups, error)) {
                return false;
            }
        } else if (!positionalOnly &&
                   (option == L"-k" || option == L"--skel")) {
            if (!readValue(options.account.skeletonDir)) {
                return false;
            }
        } else if (!positionalOnly &&
                   (option == L"-m" || option == L"--create-home")) {
            if (rejectValueForFlag()) {
                return false;
            }
            if (sawCreateHomeOption && !options.account.createHomeDir) {
                error = L"Options -m and -M cannot be used together.";
                return false;
            }
            sawCreateHomeOption = true;
            options.account.createHomeDir = true;
        } else if (!positionalOnly &&
                   (option == L"-M" || option == L"--no-create-home")) {
            if (rejectValueForFlag()) {
                return false;
            }
            if (sawCreateHomeOption && options.account.createHomeDir) {
                error = L"Options -m and -M cannot be used together.";
                return false;
            }
            sawCreateHomeOption = true;
            options.account.createHomeDir = false;
        } else if (!positionalOnly &&
                   (option == L"-N" || option == L"--no-user-group")) {
            if (rejectValueForFlag()) {
                return false;
            }
            sawNoUserGroupOption = true;
            options.account.createUserGroup = false;
        } else if (!positionalOnly &&
                   (option == L"-U" || option == L"--user-group")) {
            if (rejectValueForFlag()) {
                return false;
            }
            sawUserGroupOption = true;
            options.account.createUserGroup = true;
        } else if (!positionalOnly &&
                   (option == L"--disabled" ||
                    option == L"--never-expires" ||
                    option == L"--pipe" ||
                    option == L"--stdin-password" ||
                    option == L"-v" || option == L"--verbose")) {
            if (rejectValueForFlag()) {
                return false;
            }
            if (option == L"--disabled") {
                options.account.accountDisabled = true;
            } else if (option == L"--never-expires") {
                options.account.passwordNeverExpires = true;
            } else if (option == L"--pipe") {
                options.pipeMode = true;
            } else if (option == L"--stdin-password") {
                options.stdinPassword = true;
            } else {
                options.verbose = true;
            }
        } else if (!positionalOnly &&
                   (option == L"--full-name")) {
            if (!readValue(options.account.fullName)) {
                return false;
            }
        } else if (!positionalOnly && !argument.empty() &&
                   argument[0] == L'-') {
            error = L"Unknown option: " + StringUtils::SafeText(argument);
            return false;
        } else {
            if (!options.account.username.empty()) {
                error = L"Only one login name may be specified.";
                return false;
            }
            options.account.username = argument;
        }
    }

    if (sawUserGroupOption && sawNoUserGroupOption) {
        error = L"Options -U and -N cannot be used together.";
        return false;
    }
    if (options.account.mustChangePassword &&
        options.account.passwordNeverExpires) {
        error = L"--force-password-change cannot be combined with --never-expires.";
        return false;
    }
    if (options.pipeMode && !options.account.username.empty()) {
        error = L"--pipe cannot be combined with a login name.";
        return false;
    }
    if (options.pipeMode && options.stdinPassword) {
        error = L"--stdin-password cannot be combined with --pipe.";
        return false;
    }
    if (options.pipeMode && !options.account.homeDir.empty()) {
        error = L"--home-dir cannot be used with --pipe.";
        return false;
    }
    if (options.stdinPassword && options.account.username.empty()) {
        error = L"--stdin-password requires one login name.";
        return false;
    }
    if (!options.account.skeletonDir.empty() &&
        !options.account.createHomeDir) {
        error = L"--skel requires home-directory creation; remove -M.";
        return false;
    }
    return true;
}

void CommandLineParser::PrintHelp() {
    std::wcout << LR"(useradd(1)              CrossShell for UNIX Reference Manual                   useradd(1)

    NAME
        useradd - create a local Windows user account

    SYNOPSIS
        useradd [OPTIONS] LOGIN
        useradd --pipe [OPTIONS]

    DESCRIPTION
        Creates a local Windows user account. Passwords are never accepted as
        command-line arguments. Windows assigns the account's SID; Unix UID,
        GID, login shell, and system-account semantics are not supported.

    OPTIONS
        -c, --comment COMMENT
            Set the account comment.

        --full-name NAME
            Set the account's full name.

        -d, --home-dir PATH
            Set an absolute local home-directory path.

        -e, --expiredate YYYY-MM-DD|NEVER
            Set the account expiration date.

        -f, --force-password-change
            Require a password change at next logon.

        -g, --group GROUP
            Add the account to a local group in addition to Users.

        -G, --groups GROUP1,GROUP2
            Add the account to supplementary local groups.

        -k, --skel DIRECTORY
            Copy files from a skeleton directory into the new home directory.

        -m, --create-home
            Create and secure the home directory (default).

        -M, --no-create-home
            Do not create the home directory.

        -N, --no-user-group
            Do not create a same-name local group (default).

        -U, --user-group
            Create a same-name local group and add the user to it.

        --disabled
            Create the account disabled; local password policy still applies.

        --never-expires
            Set the account password to never expire.

        --stdin-password
            Read the password from a hidden console prompt or redirected stdin.

        --pipe
            Read records as username:password:[comment]:[group1,group2].
            Fields may be quoted with double quotes; double quotes inside a
            quoted field are escaped by doubling them.

        -v, --verbose
            Show account creation progress without displaying passwords.

        -h, --help, /?
            Display this reference manual and exit.

        --version
            Display version information.

    SECURITY
        Do not put passwords in command arguments or shell history. The --pipe
        record format contains plaintext passwords on stdin and should only be
        used with a protected input source. Accounts are provisioned disabled
        until group and home-directory setup succeeds.

    EXAMPLES
        useradd --stdin-password -G Developers -c "Jane Doe" jdoe
            Create an account with a hidden password prompt.

        useradd --disabled -M svc_runner
            Create a disabled account without a home directory.

        type users.txt | useradd --pipe --verbose
            Create accounts from protected, colon-delimited records.

    CrossShell for UNIX                                                     useradd(1)
    )";
}

void CommandLineParser::PrintVersion() {
    std::wcout << L"useradd 3.0.0\n";
    std::wcout << L"Copyright (C) 2026, Roberto J Dohnert.\n";
}
