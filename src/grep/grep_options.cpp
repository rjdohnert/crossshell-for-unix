#include "grep.hpp"

#ifdef _WIN32
#include <io.h>
#endif

void OptionParser::DisplayHelp() {
    std::cout << R"(grep - search input for matching lines

Usage: grep [OPTIONS] PATTERN [FILE...]
       grep [OPTIONS] -e PATTERN... [FILE...]

Options:
  -e PATTERN       Add a pattern (repeatable)
  -f FILE          Read patterns from FILE (repeatable; one pattern per line)
  -E               Use extended regular expressions (ERE; default is BRE)
  -F               Treat patterns as fixed strings
  -i, -y           Ignore case
  -v               Select non-matching lines
  -w               Match whole words
  -x               Match whole lines
  -n               Prefix line numbers
  -b               Prefix byte offsets
  -c               Print matching line counts
  -l, -L           Print names of matching / non-matching files
  -q               Suppress normal output
  -o               Print only matching text
  -m NUM           Stop after NUM matching lines per input
  -B/-A/-C NUM     Print leading/trailing/both context lines
  -r, -R           Search directories recursively
  -k PATH          Search only the selected JSON path
  --where EXPR     Filter JSON objects with a predicate
  --extract PATH   Output only the selected JSON path
  -j, --json-only  Ignore non-JSON input records
  -t, --text-only  Disable JSON auto-detection
  -h, -H           Suppress / force file-name prefixes
  --color=WHEN     WHEN is always, never, or auto
  --help           Display this help
  -V, --version    Display version information
)";
}

void OptionParser::DisplayVersion() {
    std::cout << "grep version 2.0.0\n"
              << "Copyright (c) 2026, Roberto J. Dohnert\n";
}

bool OptionParser::Parse(int argc, char* argv[], GrepOptions& opts, bool& exit_early) const {
    exit_early = false;
    bool end_options = false;
    auto add_pattern_file = [&](const std::string& path) {
        std::ifstream input(path);
        if (!input.is_open()) {
            if (!opts.no_messages) std::cerr << "grep: " << path << ": cannot open pattern file\n";
            return false;
        }
        std::string line;
        while (std::getline(input, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            opts.patterns.push_back(line);
        }
        if (input.bad()) {
            if (!opts.no_messages) std::cerr << "grep: " << path << ": error reading pattern file\n";
            return false;
        }
        return true;
    };

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (end_options) {
            if (opts.patterns.empty() && opts.where_expr.empty()) opts.patterns.push_back(arg);
            else opts.file_paths.push_back(arg);
            continue;
        }
        if (arg == "--") {
            end_options = true;
            continue;
        }
        if (arg == "--help" || arg == "-?") { DisplayHelp(); exit_early = true; return true; }
        if (arg == "--version" || arg == "-V") { DisplayVersion(); exit_early = true; return true; }

        if ((arg == "-e" || arg == "--regexp") && i + 1 < argc) {
            opts.patterns.push_back(argv[++i]);
        } else if (arg.rfind("--regexp=", 0) == 0) {
            opts.patterns.push_back(arg.substr(9));
        } else if ((arg == "-f" || arg == "--file") && i + 1 < argc) {
            if (!add_pattern_file(argv[++i])) return false;
        } else if (arg.rfind("--file=", 0) == 0) {
            if (!add_pattern_file(arg.substr(7))) return false;
        } else if ((arg == "-k" || arg == "--key") && i + 1 < argc) opts.key_path = argv[++i];
        else if (arg == "--where" && i + 1 < argc) opts.where_expr = argv[++i];
        else if (arg == "--extract" && i + 1 < argc) opts.extract_path = argv[++i];
        else if (arg == "-E" || arg == "--extended-regexp") opts.extended_regex = true;
        else if (arg == "-F" || arg == "--fixed-strings") opts.fixed_strings = true;
        else if (arg == "-P" || arg == "--perl-regexp") {
            std::cerr << "grep: Perl-compatible regular expressions are not supported\n";
            return false;
        } else if (arg == "-i" || arg == "-y" || arg == "--ignore-case") opts.ignore_case = true;
        else if (arg == "-v" || arg == "--invert-match") opts.invert_match = true;
        else if (arg == "-q" || arg == "--quiet" || arg == "--silent") opts.quiet = true;
        else if (arg == "-s" || arg == "--no-messages") opts.no_messages = true;
        else if (arg == "-a" || arg == "--text") opts.text_mode = true;
        else if (arg == "-b" || arg == "--byte-offset") opts.byte_offset = true;
        else if (arg == "-w" || arg == "--word-regexp") opts.word_regexp = true;
        else if (arg == "-x" || arg == "--line-regexp") opts.line_regexp = true;
        else if (arg == "-n" || arg == "--line-number") opts.line_number = true;
        else if (arg == "-c" || arg == "--count") opts.count_only = true;
        else if (arg == "-l" || arg == "--files-with-matches") opts.files_with_matches = true;
        else if (arg == "-L" || arg == "--files-without-match") opts.files_without_match = true;
        else if (arg == "-o" || arg == "--only-matching") opts.only_matching = true;
        else if (arg == "-H" || arg == "--with-filename") opts.with_filename = true;
        else if (arg == "-h" || arg == "--no-filename") opts.no_filename = true;
        else if (arg == "-r" || arg == "-R" || arg == "--recursive") opts.recursive = true;
        else if (arg == "-d" || arg == "--directories") {
            if (++i >= argc) { std::cerr << "grep: missing directory action\n"; return false; }
            opts.directory_action = argv[i];
        } else if (arg == "-D" || arg == "--devices") {
            if (++i >= argc) { std::cerr << "grep: missing device action\n"; return false; }
            opts.devices_action = argv[i];
        } else if (arg == "-I" || arg == "--binary-files=without-match") opts.binary_files_without_match = true;
        else if (arg == "-Z" || arg == "--null") opts.null_output = true;
        else if (arg == "-U" || arg == "--binary") opts.binary_mode = true;
        else if (arg == "-j" || arg == "--json-only") opts.json_mode = true;
        else if (arg == "-t" || arg == "--text-only") opts.text_only = true;
        else if ((arg == "--registry" || arg == "--wmi") && i + 1 < argc) {
            opts.object_sources.push_back((arg == "--registry" ? "registry:" : "wmi:") + std::string(argv[++i]));
        } else if (arg == "--color" || arg == "--color=always") {
            opts.color = true;
            opts.color_explicit = true;
        } else if (arg == "--color=never") {
            opts.color = false;
            opts.color_explicit = true;
        } else if (arg == "--color=auto") {
            opts.color_explicit = false;
        } else if (arg.rfind("--max-count=", 0) == 0) {
            int value = 0;
            if (!GrepSafe::ParseInteger(arg.substr(12), value) || value < 0) {
                std::cerr << "grep: invalid non-negative numeric value for --max-count\n";
                return false;
            }
            opts.max_count = value;
        } else if ((arg == "-m" || arg == "--max-count" || arg == "-B" || arg == "--before-context" ||
                    arg == "-A" || arg == "--after-context" || arg == "-C" || arg == "--context") &&
                   i + 1 < argc) {
            int value = 0;
            if (!GrepSafe::ParseInteger(argv[++i], value) || value < 0) {
                std::cerr << "grep: invalid non-negative numeric value for " << arg << "\n";
                return false;
            }
            if (arg == "-m" || arg == "--max-count") opts.max_count = value;
            else if (arg == "-B" || arg == "--before-context") opts.before_context = value;
            else if (arg == "-A" || arg == "--after-context") opts.after_context = value;
            else opts.before_context = opts.after_context = value;
        } else if (arg.size() > 1 && arg[0] == '-' && arg[1] != '-') {
            bool stop_cluster = false;
            for (size_t j = 1; j < arg.size() && !stop_cluster; ++j) {
                const char option = arg[j];
                switch (option) {
                    case 'i': case 'y': opts.ignore_case = true; break;
                    case 'E': opts.extended_regex = true; break;
                    case 'F': opts.fixed_strings = true; break;
                    case 'q': opts.quiet = true; break;
                    case 's': opts.no_messages = true; break;
                    case 'a': opts.text_mode = true; break;
                    case 'b': opts.byte_offset = true; break;
                    case 'v': opts.invert_match = true; break;
                    case 'w': opts.word_regexp = true; break;
                    case 'x': opts.line_regexp = true; break;
                    case 'n': opts.line_number = true; break;
                    case 'c': opts.count_only = true; break;
                    case 'l': opts.files_with_matches = true; break;
                    case 'L': opts.files_without_match = true; break;
                    case 'o': opts.only_matching = true; break;
                    case 'H': opts.with_filename = true; break;
                    case 'h': opts.no_filename = true; break;
                    case 'r': case 'R': opts.recursive = true; break;
                    case 'j': opts.json_mode = true; break;
                    case 't': opts.text_only = true; break;
                    case 'Z': opts.null_output = true; break;
                    case 'U': opts.binary_mode = true; break;
                    case 'e': case 'f': case 'k': case 'm': case 'A': case 'B': case 'C': {
                        const std::string value = j + 1 < arg.size() ? arg.substr(j + 1) :
                            (i + 1 < argc ? argv[++i] : "");
                        if (value.empty()) { std::cerr << "grep: option -" << option << " requires an argument\n"; return false; }
                        if (option == 'e') opts.patterns.push_back(value);
                        else if (option == 'f') {
                            if (!add_pattern_file(value)) return false;
                        } else if (option == 'k') opts.key_path = value;
                        else {
                            int parsed = 0;
                            if (!GrepSafe::ParseInteger(value, parsed) || parsed < 0) {
                                std::cerr << "grep: invalid non-negative numeric value for -" << option << "\n";
                                return false;
                            }
                            if (option == 'm') opts.max_count = parsed;
                            else if (option == 'A') opts.after_context = parsed;
                            else if (option == 'B') opts.before_context = parsed;
                            else opts.before_context = opts.after_context = parsed;
                        }
                        stop_cluster = true;
                        break;
                    }
                    default:
                        std::cerr << "grep: unknown option -- '" << option << "'\n";
                        return false;
                }
            }
        } else if (arg == "-") {
            opts.file_paths.push_back(arg);
        } else if (!arg.empty() && arg[0] != '-') {
            if (opts.patterns.empty() && opts.where_expr.empty()) opts.patterns.push_back(arg);
            else opts.file_paths.push_back(arg);
        } else {
            std::cerr << "grep: unknown option '" << arg << "'\n";
            return false;
        }
    }

    if (!opts.color_explicit) {
#ifdef _WIN32
        opts.color = _isatty(_fileno(stdout)) != 0;
#else
        opts.color = isatty(fileno(stdout)) != 0;
#endif
    }
    return true;
}
