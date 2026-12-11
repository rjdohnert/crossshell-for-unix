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
  -P               Use PCRE-compatible regular expressions
  -i, -y           Ignore case
  -v               Select non-matching lines
  -w               Match whole words
  -x               Match whole lines
  -n               Prefix line numbers
  -b               Prefix byte offsets
  -c               Print matching line counts
  -l, -L           Print names of matching / non-matching files
  -q               Suppress normal output
  -s               Suppress error messages
  -o               Print only matching text
  -m NUM           Stop after NUM matching lines per input
  -B/-A/-C NUM     Print leading/trailing/both context lines
  -r               Search directories recursively (do not follow links)
  -R, --dereference-recursive
                   Recurse and safely follow directory symlinks/junctions
      --include=GLOB
                   Search only recursively found files matching GLOB
      --exclude=GLOB, --exclude-dir=GLOB
                   Exclude recursively found files/directories matching GLOB
  -d ACTION        Directory action: read, skip, or recurse
  -D ACTION        Device action: read or skip
  -a               Process binary files as text
  -I               Ignore binary-file matches
      --binary-files=TYPE
                   TYPE is binary (default), text, or without-match
  -Z               NUL-terminate names printed by -l/-L
  -k PATH          Search only the selected JSON path
  --where EXPR     Filter JSON objects with a predicate
  --extract PATH   Output only the selected JSON path
  -j, --json-only  Ignore non-JSON input records
  -t, --text-only  Disable JSON auto-detection
      --registry KEY
                   Search values from a Windows registry key as JSON records
      --wmi QUERY
                   Search WMI query rows as JSON records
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
    auto set_directory_action = [&](const std::string& action) {
        if (action != "read" && action != "skip" && action != "recurse") {
            std::cerr << "grep: invalid action '" << action << "' for --directories\n";
            return false;
        }
        opts.directory_action = action;
        return true;
    };
    auto set_device_action = [&](const std::string& action) {
        if (action != "read" && action != "skip") {
            std::cerr << "grep: invalid action '" << action << "' for --devices\n";
            return false;
        }
        opts.devices_action = action;
        return true;
    };
    auto set_binary_action = [&](const std::string& action) {
        if (action != "binary" && action != "text" && action != "without-match") {
            std::cerr << "grep: invalid argument '" << action << "' for --binary-files\n";
            return false;
        }
        opts.binary_action = action;
        return true;
    };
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
        else if (arg.rfind("--key=", 0) == 0) opts.key_path = arg.substr(6);
        else if (arg == "--where" && i + 1 < argc) opts.where_expr = argv[++i];
        else if (arg.rfind("--where=", 0) == 0) opts.where_expr = arg.substr(8);
        else if (arg == "--extract" && i + 1 < argc) opts.extract_path = argv[++i];
        else if (arg.rfind("--extract=", 0) == 0) opts.extract_path = arg.substr(10);
        else if (arg == "-E" || arg == "--extended-regexp") {
            opts.extended_regex = true;
            opts.fixed_strings = false;
            opts.perl_regexp = false;
        }
        else if (arg == "-F" || arg == "--fixed-strings") {
            opts.fixed_strings = true;
            opts.extended_regex = false;
            opts.perl_regexp = false;
        }
        else if (arg == "-P" || arg == "--perl-regexp") {
            opts.perl_regexp = true;
            opts.fixed_strings = false;
            opts.extended_regex = false;
        } else if (arg == "-i" || arg == "-y" || arg == "--ignore-case") opts.ignore_case = true;
        else if (arg == "-v" || arg == "--invert-match") opts.invert_match = true;
        else if (arg == "-q" || arg == "--quiet" || arg == "--silent") opts.quiet = true;
        else if (arg == "-s" || arg == "--no-messages") opts.no_messages = true;
        else if (arg == "-a" || arg == "--text") {
            opts.text_mode = true;
            opts.binary_action = "text";
        }
        else if (arg == "-b" || arg == "--byte-offset") opts.byte_offset = true;
        else if (arg == "-w" || arg == "--word-regexp") opts.word_regexp = true;
        else if (arg == "-x" || arg == "--line-regexp") opts.line_regexp = true;
        else if (arg == "-n" || arg == "--line-number") opts.line_number = true;
        else if (arg == "-c" || arg == "--count") opts.count_only = true;
        else if (arg == "-l" || arg == "--files-with-matches") opts.files_with_matches = true;
        else if (arg == "-L" || arg == "--files-without-match") opts.files_without_match = true;
        else if (arg == "-o" || arg == "--only-matching") opts.only_matching = true;
        else if (arg == "-H" || arg == "--with-filename") {
            opts.with_filename = true;
            opts.no_filename = false;
        }
        else if (arg == "-h" || arg == "--no-filename") {
            opts.no_filename = true;
            opts.with_filename = false;
        }
        else if (arg == "-r" || arg == "--recursive") opts.recursive = true;
        else if (arg == "-R" || arg == "--dereference-recursive") {
            opts.recursive = true;
            opts.follow_symlinks = true;
        }
        else if (arg == "-d" || arg == "--directories") {
            if (++i >= argc) { std::cerr << "grep: option " << arg << " requires an argument\n"; return false; }
            if (!set_directory_action(argv[i])) return false;
        } else if (arg.rfind("--directories=", 0) == 0) {
            if (!set_directory_action(arg.substr(14))) return false;
        } else if (arg == "-D" || arg == "--devices") {
            if (++i >= argc) { std::cerr << "grep: option " << arg << " requires an argument\n"; return false; }
            if (!set_device_action(argv[i])) return false;
        } else if (arg.rfind("--devices=", 0) == 0) {
            if (!set_device_action(arg.substr(10))) return false;
        } else if (arg == "-I" || arg == "--binary-files=without-match") opts.binary_action = "without-match";
        else if (arg == "--binary-files") {
            if (++i >= argc) { std::cerr << "grep: option --binary-files requires an argument\n"; return false; }
            if (!set_binary_action(argv[i])) return false;
        } else if (arg.rfind("--binary-files=", 0) == 0) {
            if (!set_binary_action(arg.substr(15))) return false;
        } else if (arg == "-Z" || arg == "--null") opts.null_output = true;
        else if (arg == "-U" || arg == "--binary") {
            std::cerr << "grep: binary data mode is unsupported\n";
            return false;
        } else if ((arg == "--include" || arg == "--exclude" || arg == "--exclude-dir") && i + 1 < argc) {
            const std::string value = argv[++i];
            if (arg == "--include") opts.include_globs.push_back(value);
            else if (arg == "--exclude") opts.exclude_globs.push_back(value);
            else opts.exclude_dir_globs.push_back(value);
        } else if (arg.rfind("--include=", 0) == 0) opts.include_globs.push_back(arg.substr(10));
        else if (arg.rfind("--exclude=", 0) == 0) opts.exclude_globs.push_back(arg.substr(10));
        else if (arg.rfind("--exclude-dir=", 0) == 0) opts.exclude_dir_globs.push_back(arg.substr(14));
        else if (arg == "-j" || arg == "--json-only") opts.json_mode = true;
        else if (arg == "-t" || arg == "--text-only") opts.text_only = true;
        else if ((arg == "--registry" || arg == "--wmi") && i + 1 < argc) {
            opts.object_sources.push_back((arg == "--registry" ? "registry:" : "wmi:") + std::string(argv[++i]));
        } else if (arg.rfind("--registry=", 0) == 0) {
            opts.object_sources.push_back("registry:" + arg.substr(11));
        } else if (arg.rfind("--wmi=", 0) == 0) {
            opts.object_sources.push_back("wmi:" + arg.substr(6));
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
        } else if (arg.rfind("--before-context=", 0) == 0 ||
                   arg.rfind("--after-context=", 0) == 0 ||
                   arg.rfind("--context=", 0) == 0) {
            const size_t equals = arg.find('=');
            int value = 0;
            if (!GrepSafe::ParseInteger(arg.substr(equals + 1), value) || value < 0) {
                std::cerr << "grep: invalid non-negative numeric value for "
                          << arg.substr(0, equals) << "\n";
                return false;
            }
            if (arg.rfind("--before-context=", 0) == 0) opts.before_context = value;
            else if (arg.rfind("--after-context=", 0) == 0) opts.after_context = value;
            else opts.before_context = opts.after_context = value;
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
                    case 'E':
                        opts.extended_regex = true;
                        opts.fixed_strings = false;
                        opts.perl_regexp = false;
                        break;
                    case 'F':
                        opts.fixed_strings = true;
                        opts.extended_regex = false;
                        opts.perl_regexp = false;
                        break;
                    case 'P':
                        opts.perl_regexp = true;
                        opts.fixed_strings = false;
                        opts.extended_regex = false;
                        break;
                    case 'q': opts.quiet = true; break;
                    case 's': opts.no_messages = true; break;
                    case 'I': opts.binary_action = "without-match"; break;
                    case 'a': opts.text_mode = true; opts.binary_action = "text"; break;
                    case 'b': opts.byte_offset = true; break;
                    case 'v': opts.invert_match = true; break;
                    case 'w': opts.word_regexp = true; break;
                    case 'x': opts.line_regexp = true; break;
                    case 'n': opts.line_number = true; break;
                    case 'c': opts.count_only = true; break;
                    case 'l': opts.files_with_matches = true; break;
                    case 'L': opts.files_without_match = true; break;
                    case 'o': opts.only_matching = true; break;
                    case 'H': opts.with_filename = true; opts.no_filename = false; break;
                    case 'h': opts.no_filename = true; opts.with_filename = false; break;
                    case 'r': opts.recursive = true; break;
                    case 'R':
                        opts.recursive = true;
                        opts.follow_symlinks = true;
                        break;
                    case 'j': opts.json_mode = true; break;
                    case 't': opts.text_only = true; break;
                    case 'Z': opts.null_output = true; break;
                    case 'e': case 'f': case 'k': case 'm': case 'A': case 'B': case 'C':
                    case 'd': case 'D': {
                        const std::string value = j + 1 < arg.size() ? arg.substr(j + 1) :
                            (i + 1 < argc ? argv[++i] : "");
                        if (value.empty()) { std::cerr << "grep: option -" << option << " requires an argument\n"; return false; }
                        if (option == 'e') opts.patterns.push_back(value);
                        else if (option == 'f') {
                            if (!add_pattern_file(value)) return false;
                        } else if (option == 'k') opts.key_path = value;
                        else if (option == 'd') {
                            if (!set_directory_action(value)) return false;
                        } else if (option == 'D') {
                            if (!set_device_action(value)) return false;
                        }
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
