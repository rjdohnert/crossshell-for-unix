#include "grep.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

int GrepApplication::Run(int argc, char* argv[]) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    if (output != INVALID_HANDLE_VALUE) {
        DWORD mode = 0;
        if (GetConsoleMode(output, &mode)) SetConsoleMode(output, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    }
#endif
    std::ios_base::sync_with_stdio(false);
    std::cin.tie(nullptr);

    GrepOptions options;
    if (argc > 0) {
        const std::string executable = fs::path(argv[0]).filename().string();
        if (executable == "egrep" || executable == "egrep.exe") options.extended_regex = true;
        if (executable == "fgrep" || executable == "fgrep.exe") options.fixed_strings = true;
    }

    bool exit_early = false;
    if (!parser.Parse(argc, argv, options, exit_early)) return 2;
    if (exit_early) return 0;
    if (options.patterns.empty() && options.where_expr.empty()) {
        std::cerr << "grep: no pattern or predicate expression provided.\n"
                  << "Try 'grep --help' for more information.\n";
        return 2;
    }

    GrepEngine engine(options);
    if (!engine.valid()) {
        if (!options.no_messages) std::cerr << engine.error() << '\n';
        return 2;
    }
    StreamProcessor processor(options, engine);
    std::vector<std::string> final_files;
    bool has_io_error = false;
    if (options.recursive && options.file_paths.empty() && options.object_sources.empty()) {
        options.file_paths.push_back(".");
    }
    for (const auto& path_string : options.file_paths) {
        std::error_code error;
        if (fs::is_directory(path_string, error)) {
            if (options.directory_action == "skip") continue;
            if (options.directory_action == "recurse" || options.recursive) {
                processor.CollectFilesRecursive(path_string, final_files);
            } else {
                if (!options.no_messages && !options.quiet) std::cerr << "grep: " << path_string << ": Is a directory\n";
                has_io_error = true;
            }
        } else {
            final_files.push_back(path_string);
        }
    }
    final_files.insert(final_files.end(), options.object_sources.begin(), options.object_sources.end());

    const bool show_filename = options.with_filename ||
        (final_files.size() > 1 && !options.no_filename);
    long long total_matches = 0;
    if (final_files.empty()) {
        total_matches += processor.ProcessStream(std::cin, "(standard input)", options.with_filename);
    } else {
        for (const auto& filename : final_files) {
            if (filename.rfind("registry:", 0) == 0 || filename.rfind("wmi:", 0) == 0) {
                std::string content, error;
                if (!GrepWindowsObjectLoader::LoadObjectInput(filename, content, error)) {
                    if (!options.no_messages && !options.quiet) std::cerr << "grep: " << error << '\n';
                    has_io_error = true;
                    continue;
                }
                std::istringstream object_stream(std::move(content));
                total_matches += processor.ProcessStream(object_stream, filename, show_filename);
                continue;
            }
            if (filename == "-") {
                total_matches += processor.ProcessStream(std::cin, "(standard input)", show_filename);
                continue;
            }
            std::ifstream input(filename, std::ios::binary);
            if (!input.is_open()) {
                if (!options.no_messages && !options.quiet) std::cerr << "grep: " << filename << ": No such file or directory\n";
                has_io_error = true;
                continue;
            }
            total_matches += processor.ProcessStream(input, filename, show_filename);
        }
    }
    if (has_io_error) return 2;
    return total_matches > 0 ? 0 : 1;
}
