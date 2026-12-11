/*
 * BSD 3-Clause License
 *
 * Copyright (c) 2026, Roberto J Dohnert
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice, this
 *    list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright notice,
 *    this list of conditions and the following disclaimer in the documentation
 *    and/or other materials provided with the distribution.
 * 3. Neither the name of the project nor the names of its contributors may be
 *    used to endorse or promote products derived from this software without
 *    specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 *
 * CrossShell for UNIX
 */

#include "build_engine.hpp"
#include "types.hpp"
#include "utils.hpp"
#include "help.hpp"
#include <iostream>
#include <thread>
#include <atomic>
#include <mutex>
#include <filesystem>
#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <sstream>
#include <system_error>

namespace fs = std::filesystem;
using std::string;
using std::vector;
using std::pair;
using std::thread;
using std::cout;
using std::cerr;
using std::lock_guard;
using std::mutex;

namespace BuildModule {

static string object_file_name(const string& source) {
    uint64_t hash = UINT64_C(14695981039346656037);
    for (unsigned char ch : fs::path(source).generic_string()) {
        hash ^= ch;
        hash *= UINT64_C(1099511628211);
    }

    string stem = fs::path(source).stem().string();
    for (char& ch : stem) {
        if (!std::isalnum(static_cast<unsigned char>(ch)) && ch != '_') ch = '_';
    }
    if (stem.empty()) stem = "source";

    std::ostringstream suffix;
    suffix << std::hex << std::setw(16) << std::setfill('0') << hash;
    return stem + "_" + suffix.str() + OBJ_EXT;
}

static bool parse_job_count(const string& value, int& jobs) {
    if (value.empty()) return false;
    int parsed = 0;
    const char* begin = value.data();
    const char* end = begin + value.size();
    auto result = std::from_chars(begin, end, parsed);
    if (result.ec != std::errc{} || result.ptr != end || parsed < 1 || parsed > 256)
        return false;
    jobs = parsed;
    return true;
}

int run_native_build(const vector<string>& args) {
    unsigned int hardwareJobs = thread::hardware_concurrency();
    int jobs = hardwareJobs == 0 ? 4 : static_cast<int>(std::min(hardwareJobs, 256u));
    bool verbose = false;
    bool clean = false;

    for (size_t i = 0; i < args.size(); ++i) {
        const string& arg = args[i];
        if (arg == "-h" || arg == "--help") { print_build_help(); return EXIT_SUCCESS; }
        else if (arg == "-v" || arg == "--verbose") verbose = true;
        else if (arg == "-c" || arg == "--clean") clean = true;
        else if (arg == "-j" || arg == "--jobs") {
            if (i + 1 >= args.size()) {
                cerr << "build: error: missing job count for " << arg << "\n";
                return EXIT_FAILURE;
            }
            if (!parse_job_count(args[++i], jobs)) {
                cerr << "build: error: invalid job count '" << args[i] << "' (expected 1-256)\n";
                return EXIT_FAILURE;
            }
        } else if (arg.rfind("--jobs=", 0) == 0) {
            if (!parse_job_count(arg.substr(7), jobs)) {
                cerr << "build: error: invalid job count '" << arg.substr(7)
                     << "' (expected 1-256)\n";
                return EXIT_FAILURE;
            }
        } else if (arg.rfind("-j", 0) == 0 && arg.size() > 2) {
            string value = arg.substr(2);
            if (value.front() == '=') value.erase(0, 1);
            if (!parse_job_count(value, jobs)) {
                cerr << "build: error: invalid job count '" << value
                     << "' (expected 1-256)\n";
                return EXIT_FAILURE;
            }
        } else {
            cerr << "build: error: unrecognized option or argument '" << arg << "'\n";
            return EXIT_FAILURE;
        }
    }

    CompilerType compiler = detect_compiler();
    if (compiler == CompilerType::UNKNOWN) {
        cerr << "build: error: no supported compiler detected.\n";
        return EXIT_FAILURE;
    }

    BuildTarget target;
    std::error_code ec;
    fs::directory_iterator entry(".", ec);
    if (ec) {
        cerr << "build: error: cannot scan source directory: " << ec.message() << "\n";
        return EXIT_FAILURE;
    }
    const fs::directory_iterator end;
    while (entry != end) {
        bool isRegularFile = entry->is_regular_file(ec);
        if (ec) {
            cerr << "build: error: cannot inspect '" << entry->path().string()
                 << "': " << ec.message() << "\n";
            return EXIT_FAILURE;
        }
        const auto extension = entry->path().extension();
        if (isRegularFile && (extension == ".cpp" || extension == ".c")) {
            target.sources.push_back(entry->path().string());
        }
        entry.increment(ec);
        if (ec) {
            cerr << "build: error: source scan failed: " << ec.message() << "\n";
            return EXIT_FAILURE;
        }
    }
    std::sort(target.sources.begin(), target.sources.end());

    if (target.sources.empty()) {
        cerr << "build: error: no source files (.cpp/.c) found in current directory.\n";
        return EXIT_FAILURE;
    }

    if (clean) {
        cout << "build: Cleaning build output directory '" << target.output_dir << "'...\n";
        ec.clear();
        fs::remove_all(target.output_dir, ec);
        if (ec) {
            cerr << "build: error: could not clean '" << target.output_dir << "': " << ec.message() << "\n";
            return EXIT_FAILURE;
        }
    }

    ec.clear();
    fs::create_directories(target.output_dir, ec);
    if (ec) {
        cerr << "build: error: cannot create output directory '" << target.output_dir
             << "': " << ec.message() << "\n";
        return EXIT_FAILURE;
    }

    vector<string> objects;
    vector<pair<string, string>> tasks;

    for (const auto& src : target.sources) {
        string obj = (fs::path(target.output_dir) / object_file_name(src)).string();
        objects.push_back(obj);
        ec.clear();
        bool objectExists = fs::exists(obj, ec);
        if (ec) {
            cerr << "build: error: cannot inspect object '" << obj << "': " << ec.message() << "\n";
            return EXIT_FAILURE;
        }
        if (!objectExists) {
            tasks.push_back({src, obj});
            continue;
        }
        auto sourceTime = fs::last_write_time(src, ec);
        if (ec) {
            cerr << "build: error: cannot read timestamp for '" << src << "': " << ec.message() << "\n";
            return EXIT_FAILURE;
        }
        auto objectTime = fs::last_write_time(obj, ec);
        if (ec) {
            cerr << "build: error: cannot read timestamp for '" << obj << "': " << ec.message() << "\n";
            return EXIT_FAILURE;
        }
        if (sourceTime > objectTime) {
            tasks.push_back({src, obj});
        }
    }

    string out_binary = (fs::path(target.output_dir) / (target.name + EXE_EXT)).string();
    ec.clear();
    bool binaryExists = fs::exists(out_binary, ec);
    if (ec) {
        cerr << "build: error: cannot inspect target '" << out_binary << "': " << ec.message() << "\n";
        return EXIT_FAILURE;
    }
    bool needs_link = !binaryExists || !tasks.empty();
    if (!needs_link) {
        for (const auto& obj : objects) {
            ec.clear();
            auto objectTime = fs::last_write_time(obj, ec);
            if (ec) {
                cerr << "build: error: cannot read timestamp for '" << obj << "': " << ec.message() << "\n";
                return EXIT_FAILURE;
            }
            auto binaryTime = fs::last_write_time(out_binary, ec);
            if (ec) {
                cerr << "build: error: cannot read timestamp for '" << out_binary
                     << "': " << ec.message() << "\n";
                return EXIT_FAILURE;
            }
            if (objectTime > binaryTime) {
                needs_link = true;
                break;
            }
        }
    }

    if (!needs_link && tasks.empty()) {
        cout << "build: Target is up to date.\n";
        return EXIT_SUCCESS;
    }

    string vcvars_bat = find_vcvars_bat_path();
    if (compiler == CompilerType::MSVC && !vcvars_bat.empty()) {
#if defined(PLATFORM_WINDOWS)
        string vcvars_error;
        if (!initialize_msvc_environment(vcvars_bat, vcvars_error)) {
            if (!find_compiler_path("clang++").empty()) {
                cerr << "build: warning: MSVC environment initialization failed ("
                     << vcvars_error << "); falling back to Clang++\n";
                compiler = CompilerType::CLANG;
            } else if (!find_compiler_path("g++").empty()) {
                cerr << "build: warning: MSVC environment initialization failed ("
                     << vcvars_error << "); falling back to GCC\n";
                compiler = CompilerType::GCC;
            } else {
                cerr << "build: error: failed to initialize MSVC environment from "
                     << vcvars_bat << ": " << vcvars_error << "\n";
                return EXIT_FAILURE;
            }
        }
#endif
    }

    string compiler_exe;
    if (compiler == CompilerType::MSVC) compiler_exe = find_compiler_path("cl");
    else if (compiler == CompilerType::CLANG) compiler_exe = find_compiler_path("clang++");
    else if (compiler == CompilerType::GCC) compiler_exe = find_compiler_path("g++");
    else if (compiler == CompilerType::XLC) compiler_exe = find_compiler_path("xlc++");
    if (compiler_exe.empty()) {
        cerr << "build: error: could not resolve the selected compiler executable.\n";
        return EXIT_FAILURE;
    }

    const int workerCount = tasks.empty()
        ? 0
        : std::min(jobs, static_cast<int>(tasks.size()));
    cout << "build: Compiling " << tasks.size() << " file(s) using " << workerCount << " worker thread(s)...\n";
    std::atomic<size_t> idx(0);
    std::atomic<bool> failed(false);

    auto worker = [&]() {
        while (true) {
            size_t i = idx.fetch_add(1);
            if (i >= tasks.size() || failed.load()) break;

            const auto& [src, obj] = tasks[i];
            vector<string> commandArgs;
            if (compiler == CompilerType::MSVC) {
                commandArgs = {"/nologo", "/EHsc", "/O2", "/c", src, "/Fo" + obj};
            } else {
                commandArgs = {"-O2", "-c", src, "-o", obj};
            }

            {
                lock_guard<mutex> lock(global_log_mutex);
                cout << "  [" << (i + 1) << "/" << tasks.size() << "] " << src << "\n";
                if (verbose) {
                    cout << "    " << compiler_exe;
                    for (const auto& arg : commandArgs) cout << " " << shell_quote(arg);
                    cout << "\n";
                }
            }

            string out;
            if (run_cmd_argv(compiler_exe, commandArgs, out) != 0) {
                lock_guard<mutex> lock(global_log_mutex);
                cerr << "Compilation Error in " << src << ":\n" << out;
                if (out.empty()) cerr << "compiler process failed to start or returned no diagnostics\n";
                if (!out.empty() && out.back() != '\n') cerr << "\n";
                failed.store(true);
            }
        }
    };

    vector<thread> threads;
    try {
        for (int j = 0; j < workerCount; ++j) threads.emplace_back(worker);
    } catch (const std::system_error& error) {
        cerr << "build: error: cannot start compilation worker: " << error.what() << "\n";
        failed.store(true);
    }
    for (auto& t : threads) t.join();

    if (failed.load()) return EXIT_FAILURE;

    vector<string> linkArgs;
    if (compiler == CompilerType::MSVC) {
        linkArgs = {"/nologo", "/Fe" + out_binary};
    } else {
        linkArgs = {"-o", out_binary};
    }
    linkArgs.insert(linkArgs.end(), objects.begin(), objects.end());

    cout << "build: Linking " << out_binary << "...\n";
    if (verbose) {
        cout << "    " << compiler_exe;
        for (const auto& arg : linkArgs) cout << " " << shell_quote(arg);
        cout << "\n";
    }
    string link_out;
    if (run_cmd_argv(compiler_exe, linkArgs, link_out) == 0) {
        cout << "build: Successfully built " << out_binary << "\n";
        return EXIT_SUCCESS;
    } else {
        cerr << "Linker Error:\n" << link_out;
        if (link_out.empty()) cerr << "linker process failed to start or returned no diagnostics\n";
        if (!link_out.empty() && link_out.back() != '\n') cerr << "\n";
        return EXIT_FAILURE;
    }
}

} // namespace BuildModule
