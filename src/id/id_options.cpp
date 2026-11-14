#include "id_options.hpp"

#include <iostream>

namespace {

bool SetShortFlag(wchar_t flag, IdOptions& options) {
    switch (flag) {
    case L'u': options.optUser = true; return true;
    case L'g': options.optGroup = true; return true;
    case L'G': options.optGroups = true; return true;
    case L'n': options.optName = true; return true;
    case L'r': options.realId = true; return true;
    default: return false;
    }
}

}

bool IdOptionsParser::Parse(int argc, wchar_t* argv[], IdOptions& options, std::wstring& error) {
    bool positionalOnly = false;
    for (int i = 1; i < argc; ++i) {
        const std::wstring argument = argv[i] ? argv[i] : L"";
        if (!positionalOnly && argument == L"--") {
            positionalOnly = true;
            continue;
        }
        if (!positionalOnly && (argument == L"-h" || argument == L"--help" || argument == L"/?")) {
            options.showHelp = true;
            return true;
        }
        if (!positionalOnly && (argument == L"-V" || argument == L"--version")) {
            options.showVersion = true;
            return true;
        }
        if (!positionalOnly && (argument == L"--json" || argument == L"--csv" || argument == L"--table")) {
            options.format = argument == L"--json" ? IdOutputFormat::Json :
                             argument == L"--csv" ? IdOutputFormat::Csv : IdOutputFormat::Table;
            continue;
        }
        if (!positionalOnly && argument == L"--pipe") {
            if (i + 1 >= argc || !argv[i + 1] || !argv[i + 1][0]) {
                error = L"id: --pipe requires a command";
                return false;
            }
            options.pipeCommand = argv[++i];
            continue;
        }
        if (!positionalOnly && argument.rfind(L"--pipe=", 0) == 0) {
            options.pipeCommand = argument.substr(7);
            if (options.pipeCommand.empty()) {
                error = L"id: --pipe requires a command";
                return false;
            }
            continue;
        }
        if (!positionalOnly && argument == L"-u") { options.optUser = true; continue; }
        if (!positionalOnly && (argument == L"-g" || argument == L"--group")) { options.optGroup = true; continue; }
        if (!positionalOnly && (argument == L"-G" || argument == L"--groups")) { options.optGroups = true; continue; }
        if (!positionalOnly && (argument == L"-n" || argument == L"--name")) { options.optName = true; continue; }
        if (!positionalOnly && (argument == L"--user")) { options.optUser = true; continue; }
        if (!positionalOnly && (argument == L"-r" || argument == L"--real")) { options.realId = true; continue; }
        if (!positionalOnly && argument.size() > 2 && argument[0] == L'-' && argument[1] != L'-') {
            for (size_t j = 1; j < argument.size(); ++j) {
                if (!SetShortFlag(argument[j], options)) {
                    error = L"id: invalid option -- " + std::wstring(1, argument[j]);
                    return false;
                }
            }
            continue;
        }
        if (!positionalOnly && !argument.empty() && argument[0] == L'-') {
            error = L"id: invalid option -- " + argument;
            return false;
        }
        if (!options.targetUser.empty()) {
            error = L"id: extra operand '" + argument + L"'";
            return false;
        }
        options.targetUser = argument;
    }

    if (options.optName && !options.optUser && !options.optGroup && !options.optGroups) {
        error = L"id: -n requires -u, -g, or -G";
        return false;
    }
    const int selectedFormats = static_cast<int>(options.optUser) + static_cast<int>(options.optGroup) +
                                static_cast<int>(options.optGroups);
    if (selectedFormats > 1) {
        error = L"id: -u, -g, and -G cannot be combined";
        return false;
    }
    return true;
}

void IdOptionsParser::PrintUsage() {
    std::wcout << LR"(Usage: id [OPTIONS] [USER]
Print identity and group information for the current Windows token or USER.

  -u, --user       Print the user SID.
  -g, --group      Print the primary group SID.
  -G, --groups     Print all available group SIDs.
  -n, --name       Print names instead of SIDs with -u, -g, or -G.
  -r, --real       Compatibility option; Windows tokens expose no separate real ID.
      --json|--csv|--table  Format output.
      --pipe COMMAND        Send output to COMMAND and check its exit status.
      --                    Stop option parsing.
  -h, --help       Display this help.
  -V, --version    Display version information.
)";
}

void IdOptionsParser::PrintVersion() {
    std::wcout << L"id 2.0.0\n";
}
