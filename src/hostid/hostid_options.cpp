#include "hostid_options.hpp"

#include <iostream>

bool HostidOptionsParser::Parse(int argc, char* argv[], HostidOptions& options, std::string& error) {
    bool positionalOnly = false;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i] ? argv[i] : "";
        if (!positionalOnly && argument == "--") {
            positionalOnly = true;
        } else if (!positionalOnly && (argument == "-h" || argument == "--help" || argument == "/?")) {
            options.showHelp = true;
            return true;
        } else if (!positionalOnly && (argument == "-V" || argument == "--version")) {
            options.showVersion = true;
            return true;
        } else if (!positionalOnly && argument == "--json") {
            options.format = HostidOutputFormat::Json;
        } else if (!positionalOnly && argument == "--csv") {
            options.format = HostidOutputFormat::Csv;
        } else if (!positionalOnly && argument == "--table") {
            options.format = HostidOutputFormat::Table;
        } else if (!positionalOnly && argument == "--pipe") {
            if (i + 1 >= argc || !argv[i + 1] || argv[i + 1][0] == '\0') {
                error = "hostid: --pipe requires a non-empty command";
                return false;
            }
            options.pipeCommand = argv[++i];
        } else if (!positionalOnly && argument.rfind("--pipe=", 0) == 0) {
            options.pipeCommand = argument.substr(7);
            if (options.pipeCommand.empty()) {
                error = "hostid: --pipe requires a non-empty command";
                return false;
            }
        } else if (positionalOnly || argument.empty() || argument[0] != '-') {
            error = "hostid: unexpected operand: " + argument;
            return false;
        } else {
            error = "hostid: unrecognized option: " + argument;
            return false;
        }
    }
    return true;
}

void HostidOptionsParser::PrintUsage() {
    std::cout << R"(Usage: hostid [OPTIONS]
Print a stable numeric identifier for this Windows host.

The ID is a 32-bit FNV-1a hash of the Windows MachineGuid, with the computer
name used only when MachineGuid cannot be read.

Options:
  --json                 Emit a JSON object.
  --csv                  Emit CSV output.
  --table                Emit a one-column table.
  --pipe COMMAND         Send output to COMMAND and report its exit status.
  -h, --help             Display this help.
  -V, --version          Display version information.
)";
}

void HostidOptionsParser::PrintVersion() {
    std::cout << "hostid 1.1.0\n";
}
