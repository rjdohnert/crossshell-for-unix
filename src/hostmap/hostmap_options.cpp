#include "hostmap_options.hpp"

#include <iostream>

bool HostmapOptionsParser::Parse(int argc, char* argv[], HostmapOptions& options,
                                 std::string& error) {
    bool explicitSelection = false;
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
        } else if (!positionalOnly && (argument == "-a" || argument == "--all")) {
            options.showSystem = options.showCpu = options.showMemory = options.showNetwork = true;
            explicitSelection = true;
        } else if (!positionalOnly && (argument == "-s" || argument == "--sys")) {
            options.showSystem = true;
            explicitSelection = true;
        } else if (!positionalOnly && (argument == "-c" || argument == "--cpu")) {
            options.showCpu = true;
            explicitSelection = true;
        } else if (!positionalOnly && (argument == "-m" || argument == "--mem")) {
            options.showMemory = true;
            explicitSelection = true;
        } else if (!positionalOnly && (argument == "-n" || argument == "--net")) {
            options.showNetwork = true;
            explicitSelection = true;
        } else if (!positionalOnly && (argument == "-j" || argument == "--json")) {
            options.format = HostmapFormat::Json;
        } else if (!positionalOnly && argument == "--csv") {
            options.format = HostmapFormat::Csv;
        } else if (!positionalOnly && argument == "--table") {
            options.format = HostmapFormat::Table;
        } else if (!positionalOnly && argument == "--pipe") {
            if (i + 1 >= argc || !argv[i + 1] || argv[i + 1][0] == '\0') {
                error = "hostmap: --pipe requires a non-empty command";
                return false;
            }
            options.pipeCommand = argv[++i];
        } else if (!positionalOnly && argument.rfind("--pipe=", 0) == 0) {
            options.pipeCommand = argument.substr(7);
            if (options.pipeCommand.empty()) {
                error = "hostmap: --pipe requires a non-empty command";
                return false;
            }
        } else {
            error = positionalOnly ? "hostmap: unexpected operand: " + argument
                                   : "hostmap: unrecognized option: " + argument;
            return false;
        }
    }

    if (!explicitSelection) {
        options.showSystem = options.showCpu = options.showMemory = options.showNetwork = true;
    }
    return true;
}

void HostmapOptionsParser::PrintHelp() {
    std::cout << R"(Usage: hostmap [OPTIONS]
Display Windows system, processor, memory, and network adapter information.

Sections (when none are specified, all are shown):
  -a, --all       Show all sections.
  -s, --sys       Show system and operating-system information.
  -c, --cpu       Show processor and topology information.
  -m, --mem       Show physical memory and page-file metrics.
  -n, --net       Show network adapters, addresses, gateways, and DNS servers.

Output:
  --json          Emit selected sections as JSON.
  --csv           Emit selected values as section/key/value CSV rows.
  --table         Emit selected values as a tab-separated table.
  --pipe COMMAND  Send output to COMMAND and report its exit status.
  -h, --help      Display this help.
  -V, --version   Display version information.
)";
}

void HostmapOptionsParser::PrintVersion() {
    std::cout << "hostmap 5.0.0\n";
}
