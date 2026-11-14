#include "arg_parser.hpp"

#include <charconv>
#include <cctype>
#include <iostream>
#include <limits>
#include <string_view>
#include <system_error>
#include <vector>

namespace CmpUtil {
namespace {

void printInvalidSize(const std::string& text) {
    std::cerr << "cmp: invalid byte count: '" << text << "'\n";
}

bool isOption(const std::string& argument) {
    return argument.size() > 1 && argument[0] == '-';
}

}

bool ArgParser::parse_size(const std::string& text, uint64_t& value) {
    if (text.empty()) return false;

    uint64_t multiplier = 1;
    std::string_view number(text);
    const char suffix = static_cast<char>(
        std::tolower(static_cast<unsigned char>(number.back())));
    if (suffix == 'k' || suffix == 'm' || suffix == 'g') {
        number.remove_suffix(1);
        multiplier = suffix == 'k' ? 1024ULL :
            (suffix == 'm' ? 1024ULL * 1024ULL : 1024ULL * 1024ULL * 1024ULL);
    }
    if (number.empty() || number.front() == '+' || number.front() == '-' ||
        std::isspace(static_cast<unsigned char>(number.front()))) return false;

    int base = 10;
    if (number.size() > 2 && number[0] == '0' &&
        (number[1] == 'x' || number[1] == 'X')) {
        base = 16;
        number.remove_prefix(2);
    } else if (number.size() > 1 && number[0] == '0') {
        base = 8;
        number.remove_prefix(1);
    }
    if (number.empty()) {
        if (text == "0") {
            value = 0;
            return true;
        }
        return false;
    }

    uint64_t parsed = 0;
    const char* begin = number.data();
    const char* end = begin + number.size();
    const auto result = std::from_chars(begin, end, parsed, base);
    if (result.ec != std::errc{} || result.ptr != end ||
        parsed > (std::numeric_limits<uint64_t>::max)() / multiplier) return false;
    value = parsed * multiplier;
    return true;
}

bool ArgParser::parse(int argc, char* argv[], Options& options) {
    options = Options{};
    std::vector<std::string> positional;
    bool optionsEnded = false;

    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (!optionsEnded && argument == "--") {
            optionsEnded = true;
            continue;
        }
        if (!optionsEnded &&
            (argument == "--help" || argument == "-h" || argument == "-?")) {
            options.show_help = true;
            return true;
        }
        if (!optionsEnded &&
            (argument == "--version" || argument == "-v" || argument == "-V")) {
            options.show_version = true;
            return true;
        }
        if (!optionsEnded &&
            (argument == "-b" || argument == "--print-bytes")) {
            options.print_bytes = true;
        } else if (!optionsEnded &&
            (argument == "-l" || argument == "--verbose")) {
            options.verbose_all = true;
        } else if (!optionsEnded &&
            (argument == "-s" || argument == "-q" ||
             argument == "--silent" || argument == "--quiet")) {
            options.silent = true;
        } else if (!optionsEnded && (argument == "-n" || argument == "--bytes")) {
            if (i + 1 >= argc) {
                std::cerr << "cmp: option requires an argument -- 'n'\n";
                return false;
            }
            const std::string value = argv[++i];
            if (!parse_size(value, options.limit_bytes)) {
                printInvalidSize(value);
                return false;
            }
        } else if (!optionsEnded &&
            (argument.rfind("-n=", 0) == 0 || argument.rfind("--bytes=", 0) == 0)) {
            const std::string value = argument.substr(argument.find('=') + 1);
            if (!parse_size(value, options.limit_bytes)) {
                printInvalidSize(value);
                return false;
            }
        } else if (!optionsEnded &&
            (argument == "-i" || argument == "--ignore-initial")) {
            if (i + 1 >= argc) {
                std::cerr << "cmp: option requires an argument -- 'i'\n";
                return false;
            }
            const std::string value = argv[++i];
            if (!parse_skip(value, options)) {
                printInvalidSize(value);
                return false;
            }
        } else if (!optionsEnded &&
            (argument.rfind("-i=", 0) == 0 ||
             argument.rfind("--ignore-initial=", 0) == 0)) {
            const std::string value = argument.substr(argument.find('=') + 1);
            if (!parse_skip(value, options)) {
                printInvalidSize(value);
                return false;
            }
        } else if (!optionsEnded && argument.rfind("--", 0) == 0) {
            std::cerr << "cmp: unrecognized option '" << argument << "'\n";
            return false;
        } else if (!optionsEnded && isOption(argument)) {
            for (size_t j = 1; j < argument.size(); ++j) {
                switch (argument[j]) {
                case 'b': options.print_bytes = true; break;
                case 'l': options.verbose_all = true; break;
                case 's':
                case 'q': options.silent = true; break;
                default:
                    std::cerr << "cmp: invalid option -- '" << argument[j] << "'\n";
                    return false;
                }
            }
        } else {
            positional.push_back(argument);
        }
    }

    if (positional.size() < 2) {
        if (positional.empty()) {
            std::cerr << "cmp: missing operand\n";
        } else {
            std::cerr << "cmp: missing operand after '" << positional.front() << "'\n";
        }
        std::cerr << "Try 'cmp --help' for more information.\n";
        return false;
    }
    if (positional.size() > 4) {
        std::cerr << "cmp: too many operands\nTry 'cmp --help' for more information.\n";
        return false;
    }

    options.file1 = positional[0];
    options.file2 = positional[1];
    if (positional.size() > 2 && !parse_size(positional[2], options.skip1)) {
        printInvalidSize(positional[2]);
        return false;
    }
    if (positional.size() > 3 && !parse_size(positional[3], options.skip2)) {
        printInvalidSize(positional[3]);
        return false;
    }
    return true;
}

bool ArgParser::parse_skip(const std::string& text, Options& options) {
    const size_t colon = text.find(':');
    if (colon == std::string::npos) {
        uint64_t skip = 0;
        if (!parse_size(text, skip)) return false;
        options.skip1 = skip;
        options.skip2 = skip;
        return true;
    }
    if (text.find(':', colon + 1) != std::string::npos) return false;

    uint64_t skip1 = 0;
    uint64_t skip2 = 0;
    if (!parse_size(text.substr(0, colon), skip1) ||
        !parse_size(text.substr(colon + 1), skip2)) return false;
    options.skip1 = skip1;
    options.skip2 = skip2;
    return true;
}

}
