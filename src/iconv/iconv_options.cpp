#include "iconv_options.hpp"

#include <iostream>

namespace {

bool ReadValue(int argc, char* argv[], int& index, const std::string& option,
               std::string& value, std::string& error) {
    if (index + 1 >= argc || !argv[index + 1] || argv[index + 1][0] == '\0') {
        error = "iconv: option requires a value: " + option;
        return false;
    }
    value = argv[++index];
    return true;
}

}

bool IconvOptionsParser::Parse(int argc, char* argv[], IconvOptions& options, std::string& error) {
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
        } else if (!positionalOnly && (argument == "-l" || argument == "--list")) {
            options.listEncodings = true;
        } else if (!positionalOnly && argument == "-c") {
            options.discardInvalid = true;
        } else if (!positionalOnly && (argument == "-s" || argument == "--silent")) {
            options.silent = true;
        } else if (!positionalOnly && (argument == "-f" || argument == "--from-code")) {
            if (!ReadValue(argc, argv, i, argument, options.fromCode, error)) return false;
        } else if (!positionalOnly && argument.rfind("--from-code=", 0) == 0) {
            options.fromCode = argument.substr(12);
            if (options.fromCode.empty()) {
                error = "iconv: --from-code requires a non-empty encoding";
                return false;
            }
        } else if (!positionalOnly && (argument == "-t" || argument == "--to-code")) {
            if (!ReadValue(argc, argv, i, argument, options.toCode, error)) return false;
        } else if (!positionalOnly && argument.rfind("--to-code=", 0) == 0) {
            options.toCode = argument.substr(10);
            if (options.toCode.empty()) {
                error = "iconv: --to-code requires a non-empty encoding";
                return false;
            }
        } else if (!positionalOnly && (argument == "-o" || argument == "--output")) {
            if (!ReadValue(argc, argv, i, argument, options.outputFile, error)) return false;
        } else if (!positionalOnly && argument.rfind("--output=", 0) == 0) {
            options.outputFile = argument.substr(9);
            if (options.outputFile.empty()) {
                error = "iconv: --output requires a non-empty path";
                return false;
            }
        } else if (!positionalOnly && argument.rfind("-f", 0) == 0 && argument.size() > 2) {
            options.fromCode = argument.substr(2);
        } else if (!positionalOnly && argument.rfind("-t", 0) == 0 && argument.size() > 2) {
            options.toCode = argument.substr(2);
        } else if (!positionalOnly && argument.rfind("-o", 0) == 0 && argument.size() > 2) {
            options.outputFile = argument.substr(2);
        } else if (!positionalOnly && argument == "--json") {
            options.format = IconvFormat::Json;
        } else if (!positionalOnly && argument == "--csv") {
            options.format = IconvFormat::Csv;
        } else if (!positionalOnly && argument == "--table") {
            options.format = IconvFormat::Table;
        } else if (!positionalOnly && argument == "--pipe") {
            if (!ReadValue(argc, argv, i, argument, options.pipeCommand, error)) return false;
        } else if (!positionalOnly && argument.rfind("--pipe=", 0) == 0) {
            options.pipeCommand = argument.substr(7);
            if (options.pipeCommand.empty()) {
                error = "iconv: --pipe requires a non-empty command";
                return false;
            }
        } else if (!positionalOnly && !argument.empty() && argument[0] == '-') {
            error = "iconv: unrecognized option: " + argument;
            return false;
        } else {
            options.inputFiles.push_back(argument);
        }
    }

    if (options.listEncodings) {
        if (!options.inputFiles.empty() || !options.outputFile.empty() ||
            options.pipeCommand.size() || options.format != IconvFormat::Plain) {
            error = "iconv: --list cannot be combined with conversion operands or output options";
            return false;
        }
        return true;
    }
    if (!options.outputFile.empty() && !options.pipeCommand.empty()) {
        error = "iconv: --output and --pipe are mutually exclusive";
        return false;
    }
    if (options.inputFiles.empty()) options.inputFiles.push_back("-");
    return true;
}

void IconvOptionsParser::PrintHelp() {
    std::cout << R"(Usage: iconv [OPTIONS] [FILE...]
Convert text between supported character encodings.

Options:
  -f, --from-code ENCODING  Input encoding (default UTF-8).
  -t, --to-code ENCODING    Output encoding (default UTF-8).
  -o, --output FILE         Write to FILE instead of standard output.
  -c                        Discard invalid or unrepresentable characters.
  -s, --silent              Suppress conversion diagnostics.
  -l, --list                List supported encodings.
      --json|--csv|--table  Emit structured output (data is base64 encoded).
      --pipe COMMAND        Send output to COMMAND and report its exit status.
      --                    Stop option parsing.
  -h, --help                Display this help.
  -V, --version             Display version information.

Encoding suffixes //IGNORE and //TRANSLIT are accepted. TRANSLIT uses Windows
best-fit conversion where available.
)";
}

void IconvOptionsParser::PrintVersion() {
    std::cout << "iconv 3.0.0\n";
}
