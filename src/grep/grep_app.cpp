#include "grep.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

#ifdef _WIN32
bool IsWindowsDeviceName(const fs::path& path) {
    std::string name = path.filename().string();
    const size_t dot = name.find('.');
    if (dot != std::string::npos) name.resize(dot);
    std::transform(name.begin(), name.end(), name.begin(),
        [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
    if (name == "CON" || name == "PRN" || name == "AUX" || name == "NUL" ||
        name == "CLOCK$") return true;
    if (name.size() == 4 &&
        ((name.rfind("COM", 0) == 0) || (name.rfind("LPT", 0) == 0)) &&
        name.back() >= '1' && name.back() <= '9') return true;
    return false;
}

#else
bool IsWindowsDeviceName(const fs::path&) { return false; }
#endif

} // namespace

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
    bool traversed_directory = false;
    const bool requested_files = !options.file_paths.empty() || !options.object_sources.empty();
    if (options.recursive && options.file_paths.empty() && options.object_sources.empty()) {
        options.file_paths.push_back(".");
    }
    for (const auto& path_string : options.file_paths) {
        std::error_code error;
        const fs::file_status status = fs::status(path_string, error);
        if (!error && fs::is_directory(status)) {
            if (options.directory_action == "skip") continue;
            if (options.directory_action == "recurse" || options.recursive) {
                traversed_directory = true;
                std::vector<std::string> traversal_errors;
                if (!processor.CollectFilesRecursive(path_string, final_files, traversal_errors)) {
                    has_io_error = true;
                }
                if (!options.no_messages) {
                    for (const auto& traversal_error : traversal_errors) {
                        std::cerr << "grep: " << traversal_error << '\n';
                    }
                }
            } else {
                if (!options.no_messages) std::cerr << "grep: " << path_string << ": Is a directory\n";
                has_io_error = true;
            }
        } else {
            const bool is_device = IsWindowsDeviceName(path_string) ||
                (!error && status.type() != fs::file_type::not_found &&
                 !fs::is_regular_file(status));
            if (is_device) {
                if (options.devices_action == "skip") continue;
            }
            final_files.push_back(path_string);
        }
    }
    final_files.insert(final_files.end(), options.object_sources.begin(), options.object_sources.end());

    const bool show_filename = options.with_filename ||
        ((final_files.size() > 1 || traversed_directory) && !options.no_filename);
    bool selected = false;
    auto process_stream = [&](std::istream& stream, const std::string& filename,
                              bool display_filename) {
        const StreamResult result = processor.ProcessStream(stream, filename, display_filename);
        selected = selected || result.selected;
        if (result.io_error) has_io_error = true;
    };
    if (final_files.empty() && !requested_files) {
        process_stream(std::cin, "(standard input)", options.with_filename);
    } else {
        for (const auto& filename : final_files) {
            if (filename.rfind("registry:", 0) == 0 || filename.rfind("wmi:", 0) == 0) {
                std::string content, error;
                if (!GrepWindowsObjectLoader::LoadObjectInput(filename, content, error)) {
                    if (!options.no_messages) std::cerr << "grep: " << error << '\n';
                    has_io_error = true;
                    continue;
                }
                std::istringstream object_stream(std::move(content));
                process_stream(object_stream, filename, show_filename);
                continue;
            }
            if (filename == "-") {
                process_stream(std::cin, "(standard input)", show_filename);
                continue;
            }
            std::ifstream input(filename, std::ios::binary);
            if (!input.is_open()) {
                if (!options.no_messages) {
                    std::cerr << "grep: " << filename << ": cannot open file\n";
                }
                has_io_error = true;
                continue;
            }
            process_stream(input, filename, show_filename);
        }
    }
    if (has_io_error) return 2;
    return selected ? 0 : 1;
}
