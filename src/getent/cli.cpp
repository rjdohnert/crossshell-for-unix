#include "cli.hpp"

#include "registry.hpp"
#include "util.hpp"

#include <ostream>
#include <string>
#include <string_view>
#include <utility>

namespace getent {
namespace {

bool starts_with_dash(std::string_view value) {
    return !value.empty() && value.front() == '-';
}

}

bool parse_arguments(int argc, wchar_t* argv[], Options& options, std::string& error) {
    bool positional_only = false;
    for (int index = 1; index < argc; ++index) {
        if (argv[index] == nullptr) {
            error = "invalid null command-line argument";
            return false;
        }
        std::string argument;
        if (!to_utf8(argv[index], argument, error)) {
            error = "cannot decode command-line argument: " + error;
            return false;
        }
        if (!positional_only && argument == "--") {
            positional_only = true;
            continue;
        }
        if (!positional_only &&
            (argument == "-h" || argument == "--help" || argument == "/?")) {
            options.show_help = true;
            return true;
        }
        if (!positional_only &&
            (argument == "-v" || argument == "-V" || argument == "--version")) {
            options.show_version = true;
            return true;
        }
        if (argument.empty()) {
            error = options.database.empty() ? "database name cannot be empty" : "query key cannot be empty";
            return false;
        }
        if (options.database.empty()) {
            if (!positional_only && starts_with_dash(argument)) {
                error = "unknown option: " + argument;
                return false;
            }
            options.database = lower_ascii(argument);
            continue;
        }
        if (!positional_only && starts_with_dash(argument) && argument != "-") {
            error = "unknown option: " + argument + " (use -- before keys beginning with '-')";
            return false;
        }
        if (!positional_only && argument == "-") {
            options.queries.push_back({true, {}});
        } else {
            options.queries.push_back({false, std::move(argument)});
        }
    }
    return true;
}

void print_help(std::ostream& out, const Registry& registry) {
    out << "getent - get entries from administrative databases\n\n"
        << "Usage: getent [OPTIONS] DATABASE [KEY...]\n\n"
        << "Options:\n"
        << "  -h, --help       Display this help.\n"
        << "  -v, -V, --version Display version information.\n"
        << "  -                Read whitespace-separated query keys from standard input.\n"
        << "  --               Treat subsequent arguments as keys, including leading '-'.\n\n"
        << "Databases:";
    for (const auto& name : registry.names()) {
        out << ' ' << name;
    }
    out << "\n\n"
        << "Without keys, getent enumerates the selected database. Input is read from\n"
        << "standard input only when '-' is explicitly supplied.\n"
        << "Windows account UIDs and GIDs use the final SID subauthority; passwd GID\n"
        << "comes from the Windows account's primary-group field. Windows paths are\n"
        << "escaped in colon-delimited records, and unavailable POSIX fields are empty.\n"
        << "The networks database reports configured networks and adapter subnet\n"
        << "addresses in address/prefix form.\n";
}

void print_version(std::ostream& out) {
    out << "getent 3.0.0\n"
        << "Copyright (C) 2026, Roberto J Dohnert.\n";
}

}
