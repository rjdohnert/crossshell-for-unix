#include "install_options.hpp"

#include <charconv>
#include <iostream>
#include <limits>

namespace {

bool ParseSigned(const std::string& value, int& result) {
    if (value.empty()) return false;
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result);
    return parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size();
}

bool ParseUnsigned(const std::string& value, uintmax_t& result) {
    if (value.empty() || value[0] == '-') return false;
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result);
    return parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size();
}

bool ReadOptionValue(int argc, char* argv[], int& index, const std::string& argument,
                     const std::string& name, std::string& value, std::string& error) {
    if (argument == name) {
        if (index + 1 >= argc || !argv[index + 1]) {
            error = "install: option requires a value: " + name;
            return false;
        }
        value = argv[++index];
    } else {
        value = argument.substr(name.size() + 1);
    }
    if (value.empty()) {
        error = "install: option requires a non-empty value: " + name;
        return false;
    }
    return true;
}

bool IsOption(const std::string& argument, const std::string& name) {
    return argument == name || argument.rfind(name + "=", 0) == 0;
}

}

bool InstallOptionsParser::Parse(int argc, char* argv[], InstallOptions& options, std::string& error) {
    std::vector<std::string> positional;
    bool positionalOnly = false;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i] ? argv[i] : "";
        if (!positionalOnly && argument == "--") {
            positionalOnly = true;
            continue;
        }
        if (!positionalOnly && (argument == "-h" || argument == "--help")) {
            options.showHelp = true;
            return true;
        }
        if (!positionalOnly && (argument == "-V" || argument == "--version")) {
            options.showVersion = true;
            return true;
        }
        if (positionalOnly || argument.empty() || argument[0] != '-') {
            positional.push_back(argument);
            continue;
        }

        if (argument == "-s" || argument == "--subdirs") options.subdirs = true;
        else if (argument == "-e" || argument == "--all-subdirs") options.allSubdirs = true;
        else if (argument == "-m" || argument == "--mirror") options.mirror = true;
        else if (argument == "--purge") options.purge = true;
        else if (argument == "--move-files") options.moveFiles = true;
        else if (argument == "--move-all") options.moveAll = true;
        else if (argument == "--create-zero") options.createZero = true;
        else if (argument == "--exclude-changed") options.excludeChanged = true;
        else if (argument == "--exclude-newer") options.excludeNewer = true;
        else if (argument == "--exclude-older") options.excludeOlder = true;
        else if (argument == "-n" || argument == "-L" || argument == "--dry-run") options.dryRun = true;
        else if (argument == "-v" || argument == "--verbose") options.verbose = true;
        else if (argument == "--no-progress") options.noProgress = true;
        else if (argument == "--no-file-list") options.noFileList = true;
        else if (argument == "--no-dir-list") options.noDirList = true;
        else if (argument == "--no-header") options.noHeader = true;
        else if (argument == "--no-summary") options.noSummary = true;
        else if (argument == "-l" || IsOption(argument, "--level")) {
            std::string value;
            if (!ReadOptionValue(argc, argv, i, argument, argument == "-l" ? "-l" : "--level", value, error)) return false;
            if (!ParseSigned(value, options.maxLevel) || options.maxLevel < 0 || options.maxLevel > 1024) {
                error = "install: level must be an integer from 0 through 1024";
                return false;
            }
        } else if (argument == "-r" || IsOption(argument, "--retries")) {
            std::string value;
            if (!ReadOptionValue(argc, argv, i, argument, argument == "-r" ? "-r" : "--retries", value, error)) return false;
            if (!ParseSigned(value, options.retries) || options.retries < 0 || options.retries > 100) {
                error = "install: retries must be an integer from 0 through 100";
                return false;
            }
        } else if (argument == "-w" || IsOption(argument, "--wait")) {
            std::string value;
            if (!ReadOptionValue(argc, argv, i, argument, argument == "-w" ? "-w" : "--wait", value, error)) return false;
            if (!ParseSigned(value, options.waitSeconds) || options.waitSeconds < 0 || options.waitSeconds > 3600) {
                error = "install: wait must be an integer from 0 through 3600";
                return false;
            }
        } else if (argument == "-j" || argument == "-t" || IsOption(argument, "--threads")) {
            std::string value;
            const std::string name = argument == "-j" ? "-j" : argument == "-t" ? "-t" : "--threads";
            if (!ReadOptionValue(argc, argv, i, argument, name, value, error)) return false;
            if (!ParseSigned(value, options.threads) || options.threads < 1 || options.threads > 64) {
                error = "install: threads must be an integer from 1 through 64";
                return false;
            }
        } else if (IsOption(argument, "--exclude-files")) {
            std::string value;
            if (!ReadOptionValue(argc, argv, i, argument, "--exclude-files", value, error)) return false;
            options.excludeFiles.push_back(value);
        } else if (IsOption(argument, "--exclude-dirs")) {
            std::string value;
            if (!ReadOptionValue(argc, argv, i, argument, "--exclude-dirs", value, error)) return false;
            options.excludeDirs.push_back(value);
        } else if (IsOption(argument, "--max-size")) {
            std::string value;
            if (!ReadOptionValue(argc, argv, i, argument, "--max-size", value, error) ||
                !ParseUnsigned(value, options.maxSize)) {
                if (error.empty()) error = "install: max-size must be a non-negative integer";
                return false;
            }
        } else if (IsOption(argument, "--min-size")) {
            std::string value;
            if (!ReadOptionValue(argc, argv, i, argument, "--min-size", value, error) ||
                !ParseUnsigned(value, options.minSize)) {
                if (error.empty()) error = "install: min-size must be a non-negative integer";
                return false;
            }
        } else {
            error = "install: unrecognized option '" + argument + "'";
            return false;
        }
    }

    if (positional.size() < 2) {
        error = "install: expected source and destination directories";
        return false;
    }
    options.source = positional[0];
    options.destination = positional[1];
    if (positional.size() > 2) {
        options.fileSpecs.assign(positional.begin() + 2, positional.end());
    }
    if (options.source.empty() || options.destination.empty()) {
        error = "install: source and destination directories cannot be empty";
        return false;
    }
    if (options.minSize > options.maxSize) {
        error = "install: min-size cannot be greater than max-size";
        return false;
    }
    if (options.createZero && (options.moveFiles || options.moveAll)) {
        error = "install: --create-zero cannot be combined with move options";
        return false;
    }
    return true;
}

void InstallOptionsParser::PrintHelp() {
    std::cout << R"(Usage: install [OPTIONS] SOURCE DESTINATION [PATTERN...]
Copy or move files and directory trees.

  -s, --subdirs             Copy non-empty subdirectories.
  -e, --all-subdirs         Copy all subdirectories, including empty ones.
  -m, --mirror              Copy all subdirectories and purge destination extras.
      --purge               Remove destination entries absent from the source.
  -l N, --level N           Limit traversal depth (0 means source root only).
      --move-files          Delete successfully copied source files.
      --move-all            Delete copied files and empty source directories.
      --create-zero         Create empty destination files; source files remain.
      --exclude-changed     Skip same-time files with different sizes.
      --exclude-newer       Skip files newer than destination copies.
      --exclude-older       Skip files older than destination copies.
      --exclude-files PAT   Exclude matching file names.
      --exclude-dirs PAT    Exclude matching directory names.
      --max-size N          Exclude files larger than N bytes.
      --min-size N          Exclude files smaller than N bytes.
  -r N, --retries N         Retry count (0..100; default 3).
  -w N, --wait N            Retry delay in seconds (0..3600; default 5).
  -j N, -t N, --threads N   Worker count (1..64; default 1).
  -n, -L, --dry-run         Show planned work without changing files.
  -v, --verbose             Include skipped and identical files.
      --no-file-list        Suppress individual file names.
      --no-dir-list         Suppress directory names.
      --no-header           Suppress the job header.
      --no-summary          Suppress the final summary.
  -h, --help                Display this help.
  -V, --version             Display version information.
)";
}

void InstallOptionsParser::PrintVersion() {
    std::cout << "install 3.0.0\n";
}
