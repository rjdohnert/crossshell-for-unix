#include "cli.hpp"

#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

namespace FoldUtility {
namespace {

std::size_t parse_width(std::wstring_view text) {
    if (text.empty()) {
        throw std::runtime_error("width must be a positive integer");
    }

    std::size_t value = 0;
    for (wchar_t character : text) {
        if (character < L'0' || character > L'9') {
            throw std::runtime_error("width must be a positive integer");
        }

        const auto digit = static_cast<std::size_t>(character - L'0');
        if (value > (std::numeric_limits<std::size_t>::max() - digit) / 10) {
            throw std::runtime_error("width is too large");
        }
        value = value * 10 + digit;
    }

    if (value == 0) {
        throw std::runtime_error("width must be greater than zero");
    }
    return value;
}

}

Options CommandLine::parse(int argc, wchar_t* argv[]) {
    Options options;

    for (int index = 1; index < argc; ++index) {
        const std::wstring_view argument(argv[index]);

        if (argument == L"-h" || argument == L"--help" || argument == L"/?") {
            options.show_help = true;
            return options;
        }
        if (argument == L"-v" || argument == L"-V" || argument == L"--version") {
            options.show_version = true;
            return options;
        }
        if (argument == L"--") {
            while (++index < argc) {
                options.files.emplace_back(argv[index]);
            }
            break;
        }
        if (argument == L"--bytes" || argument == L"-b") {
            options.count_bytes = true;
            continue;
        }
        if (argument == L"--spaces" || argument == L"-s") {
            options.break_at_spaces = true;
            continue;
        }
        if (argument == L"--json") {
            options.output_format = OutputFormat::json;
            continue;
        }
        if (argument == L"--csv") {
            options.output_format = OutputFormat::csv;
            continue;
        }
        if (argument == L"--table") {
            options.output_format = OutputFormat::table;
            continue;
        }
        if (argument == L"--pipe") {
            if (index + 1 >= argc || argv[index + 1][0] == L'\0') {
                throw std::runtime_error("option --pipe requires a non-empty command");
            }
            options.pipe_command = argv[++index];
            continue;
        }
        if (argument.rfind(L"--pipe=", 0) == 0) {
            options.pipe_command.assign(argument.substr(7));
            if (options.pipe_command.empty()) {
                throw std::runtime_error("option --pipe requires a non-empty command");
            }
            continue;
        }
        if (argument == L"--width" || argument == L"-w") {
            if (index + 1 >= argc) {
                throw std::runtime_error("option -w requires a width");
            }
            options.width = parse_width(argv[++index]);
            continue;
        }
        if (argument.rfind(L"--width=", 0) == 0) {
            options.width = parse_width(argument.substr(8));
            continue;
        }
        if (argument.size() > 2 && argument.rfind(L"-w", 0) == 0) {
            options.width = parse_width(argument.substr(2));
            continue;
        }
        if (argument.size() > 1 && argument[0] == L'-' &&
            argument[1] >= L'0' && argument[1] <= L'9') {
            options.width = parse_width(argument.substr(1));
            continue;
        }

        if (argument.size() > 1 && argument[0] == L'-' && argument[1] != L'-') {
            bool consumed_width = false;
            for (std::size_t position = 1; position < argument.size(); ++position) {
                switch (argument[position]) {
                case L'b':
                    options.count_bytes = true;
                    break;
                case L's':
                    options.break_at_spaces = true;
                    break;
                case L'w':
                    if (position + 1 < argument.size()) {
                        options.width = parse_width(argument.substr(position + 1));
                    } else if (index + 1 < argc) {
                        options.width = parse_width(argv[++index]);
                    } else {
                        throw std::runtime_error("option -w requires a width");
                    }
                    consumed_width = true;
                    break;
                default:
                    throw std::runtime_error("unknown option; use --help for usage");
                }
                if (consumed_width) {
                    break;
                }
            }
            continue;
        }

        if (argument.size() > 1 && argument[0] == L'-') {
            throw std::runtime_error("unknown option; use --help for usage");
        }
        options.files.emplace_back(argument);
    }

    return options;
}

void CommandLine::print_help() {
    std::wcout
        << L"fold - wrap input lines to a specified display width\n\n"
        << L"Usage: fold [OPTIONS] [FILE...]\n"
        << L"Read standard input when no file is specified or when FILE is '-'.\n\n"
        << L"Options:\n"
        << L"  -b, --bytes          Count bytes instead of display columns.\n"
        << L"  -s, --spaces         Prefer a space or tab when wrapping.\n"
        << L"  -w, --width WIDTH    Set the line width (default: 80).\n"
        << L"      --json           Write folded lines as a JSON array.\n"
        << L"      --csv            Write folded lines as CSV records.\n"
        << L"      --table          Write folded lines with a table header.\n"
        << L"      --pipe COMMAND  Send formatted output to a Windows command.\n"
        << L"  -h, --help           Display this help.\n"
        << L"  -V, --version        Display version information.\n\n"
        << L"The command supplied to --pipe is executed by the Windows command\n"
        << L"processor. Use this option only with commands you trust.\n";
}

void CommandLine::print_version() {
    std::wcout << L"fold 7.0.0\nCopyright (C) 2026, Roberto J Dohnert.\n";
}

}
