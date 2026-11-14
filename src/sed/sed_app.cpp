#include "sed_app.hpp"
#include <atomic>
#include <chrono>

int SedApplication::Run(int argc, char* argv[]) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    std::ios_base::sync_with_stdio(false);
    std::cin.tie(nullptr);

    SedOptions opts;
    bool exitEarly = false;
    if (!m_parser.Parse(argc, argv, opts, exitEarly)) {
        return 2;
    }
    if (exitEarly) {
        return 0;
    }

    std::vector<SedCommand> compiled_commands;
    for (const auto& s : opts.scripts) {
        std::vector<SedCommand> cmds;
        std::string parse_error;
        if (!m_scriptParser.parse(s, cmds, parse_error)) {
            std::cerr << "sed: " << parse_error << '\n';
            return 2;
        }
        compiled_commands.insert(compiled_commands.end(), cmds.begin(), cmds.end());
    }

    SedEngine engine(compiled_commands, opts);
    if (!engine.valid()) {
        std::cerr << engine.error() << '\n';
        return 2;
    }

    int exit_status = 0;
    auto process_stream = [&](std::istream& input, std::ostream& output) {
        std::string process_error;
        if (!engine.ProcessStream(input, output, process_error)) {
            std::cerr << process_error << '\n';
            exit_status = 2;
            return false;
        }
        return true;
    };

    opts.files.insert(opts.files.end(), opts.object_sources.begin(), opts.object_sources.end());
    if (opts.files.empty()) {
        process_stream(std::cin, std::cout);
    } else {
        for (const auto& filepath : opts.files) {
            if (engine.finished()) break;
            if (filepath.rfind("registry:", 0) == 0 || filepath.rfind("wmi:", 0) == 0) {
                std::string content, error;
                if (!SedWindowsObjectLoader::LoadObjectInput(filepath, content, error)) {
                    std::cerr << "sed: " << error << "\n";
                    exit_status = 2;
                    continue;
                }
                std::istringstream input(std::move(content));
                process_stream(input, std::cout);
                continue;
            }
            if (opts.in_place) {
                std::error_code ec;
                fs::path target_path(filepath);
                fs::file_status st = fs::status(target_path, ec);
                if (ec || !fs::exists(st) || !fs::is_regular_file(st)) {
                    std::cerr << "sed: cannot operate on non-regular file " << filepath << "\n";
                    exit_status = 2;
                    continue;
                }
                if (fs::symlink_status(target_path, ec).type() == fs::file_type::symlink) {
                    if (!opts.follow_symlinks) {
                        std::cerr << "sed: refusing to modify symlink " << filepath << "\n";
                        exit_status = 2;
                        continue;
                    }
                    target_path = fs::canonical(target_path, ec);
                    if (ec) {
                        std::cerr << "sed: cannot resolve symlink " << filepath << ": " << ec.message() << "\n";
                        exit_status = 2;
                        continue;
                    }
                }

                std::ifstream in(target_path, std::ios::binary);
                if (!in.is_open()) {
                    std::cerr << "sed: cannot open file " << filepath << "\n";
                    exit_status = 2;
                    continue;
                }

                static std::atomic<unsigned long long> temp_counter{0};
                const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
                fs::path temp_path = target_path;
                temp_path += ".sed-tmp-" + std::to_string(stamp) + "-" +
                             std::to_string(temp_counter.fetch_add(1, std::memory_order_relaxed));
                std::ofstream out(temp_path, std::ios::binary);
                if (!out.is_open()) {
                    std::cerr << "sed: cannot create temporary file for " << filepath << "\n";
                    exit_status = 2;
                    continue;
                }

                const bool processed = process_stream(in, out);
                in.close();
                out.flush();
                out.close();
                if (!processed || in.bad() || out.fail()) {
                    if (processed) {
                        std::cerr << "sed: failed writing temporary file for " << filepath << "\n";
                    }
                    fs::remove(temp_path, ec);
                    exit_status = 2;
                    continue;
                }

                fs::permissions(temp_path, st.permissions(), fs::perm_options::replace, ec);
                if (ec) {
                    std::cerr << "sed: cannot preserve file permissions for " << filepath << ": " << ec.message() << "\n";
                    fs::remove(temp_path, ec);
                    exit_status = 2;
                    continue;
                }

                if (!opts.backup_suffix.empty()) {
                    fs::path backup_path = target_path;
                    backup_path += opts.backup_suffix;
                    fs::copy_file(target_path, backup_path, fs::copy_options::overwrite_existing, ec);
                    if (ec) {
                        std::cerr << "sed: cannot create backup file " << backup_path << ": " << ec.message() << "\n";
                        fs::remove(temp_path, ec);
                        exit_status = 2;
                        continue;
                    }
                }

                ec.clear();
#ifdef _WIN32
                if (!MoveFileExW(temp_path.c_str(), target_path.c_str(),
                                 MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                    ec = std::error_code(static_cast<int>(GetLastError()), std::system_category());
                }
#else
                fs::rename(temp_path, target_path, ec);
#endif
                if (ec) {
                    std::cerr << "sed: cannot replace " << filepath << ": " << ec.message() << "\n";
                    fs::remove(temp_path, ec);
                    exit_status = 2;
                }
            } else {
                std::ifstream in(filepath, std::ios::binary);
                if (!in.is_open()) {
                    std::cerr << "sed: cannot open file " << filepath << "\n";
                    exit_status = 2;
                    continue;
                }
                process_stream(in, std::cout);
            }
        }
    }

    return exit_status;
}
