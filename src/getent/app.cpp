#include "app.hpp"

#include "cli.hpp"
#include "database.hpp"
#include "options.hpp"
#include "registry.hpp"
#include "util.hpp"

#include <windows.h>

#include <iostream>
#include <string>
#include <string_view>

namespace getent {
namespace {

constexpr std::size_t kMaxStdinLine = 64 * 1024;

bool set_utf8_console(std::string& error) {
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (output == nullptr || output == INVALID_HANDLE_VALUE || !GetConsoleMode(output, &mode)) {
        return true;
    }
    if (!SetConsoleOutputCP(CP_UTF8)) {
        error = "cannot set console output to UTF-8: " + format_win_error(GetLastError());
        return false;
    }
    return true;
}

void report_error(std::string_view error) {
    std::cerr << "getent: " << error << '\n';
}

int run_lookup(Database& database, std::string_view key, std::ostream& out, bool& not_found) {
    if (key.find('\0') != std::string_view::npos) {
        report_error("query key contains a NUL byte");
        return 3;
    }
    std::string error;
    std::wstring validated_key;
    if (!to_wide(key, validated_key, error)) {
        report_error(error);
        return 3;
    }
    const LookupResult result = database.lookup(key, out, error);
    if (result == LookupResult::found) {
        return 0;
    }
    if (result == LookupResult::not_found) {
        not_found = true;
        return 0;
    }
    report_error(error.empty() ? "database lookup failed" : error);
    return 3;
}

int run_stdin_queries(Database& database, std::ostream& out, bool& not_found) {
    std::string line;
    auto process_line = [&]() {
        for (const auto& key : split_words(line)) {
            const int status = run_lookup(database, key, out, not_found);
            if (status != 0) {
                return status;
            }
        }
        line.clear();
        return 0;
    };

    char character = '\0';
    while (std::cin.get(character)) {
        if (character == '\0') {
            report_error("standard input contains a NUL byte");
            return 3;
        }
        if (character == '\n') {
            const int status = process_line();
            if (status != 0) {
                return status;
            }
            continue;
        }
        if (line.size() == kMaxStdinLine) {
            report_error("standard input line exceeds the 64 KiB limit");
            return 3;
        }
        line.push_back(character);
    }
    if (!std::cin.eof()) {
        report_error("failed while reading standard input");
        return 3;
    }
    const int status = process_line();
    if (status != 0) {
        return status;
    }
    return 0;
}

}

int run(int argc, wchar_t* argv[]) {
    std::ios_base::sync_with_stdio(false);
    std::cin.tie(nullptr);

    std::string error;
    if (!set_utf8_console(error)) {
        report_error(error);
        return 3;
    }

    Registry registry;
    Options options;
    if (!parse_arguments(argc, argv, options, error)) {
        report_error(error);
        std::cerr << "Try 'getent --help' for more information.\n";
        return 1;
    }
    if (options.show_help) {
        print_help(std::cout, registry);
        return 0;
    }
    if (options.show_version) {
        print_version(std::cout);
        return 0;
    }
    if (options.database.empty()) {
        report_error("missing database operand");
        std::cerr << "Try 'getent --help' for more information.\n";
        return 1;
    }

    Database* database = registry.find(options.database);
    if (database == nullptr) {
        report_error("unknown database: " + options.database);
        return 1;
    }
    if (options.queries.empty()) {
        if (!database->enumerate(std::cout, error)) {
            report_error(error.empty() ? "database enumeration failed" : error);
            return 3;
        }
        return std::cout ? 0 : 3;
    }

    bool not_found = false;
    bool failed = false;
    for (const Query& query : options.queries) {
        if (query.from_stdin) {
            if (run_stdin_queries(*database, std::cout, not_found) != 0) {
                failed = true;
            }
        } else if (run_lookup(*database, query.key, std::cout, not_found) != 0) {
            failed = true;
        }
    }
    if (!std::cout) {
        report_error("failed to write query results");
        return 3;
    }
    if (failed) {
        return 3;
    }
    return not_found ? 2 : 0;
}

}
