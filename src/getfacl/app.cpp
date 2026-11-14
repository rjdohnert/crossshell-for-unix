#include "app.hpp"

#include "cli.hpp"
#include "format.hpp"
#include "win_acl.hpp"

#include <fcntl.h>
#include <io.h>

#include <filesystem>
#include <iostream>
#include <limits>
#include <set>
#include <string>

namespace Getfacl {
namespace {

constexpr size_t maximumInputLine = 128 * 1024;
constexpr size_t maximumWindowsPath = 32767;

struct WindowsPathLess {
    bool operator()(const std::wstring& left,
                    const std::wstring& right) const {
        return CompareStringOrdinal(
                   left.data(), static_cast<int>(left.size()), right.data(),
                   static_cast<int>(right.size()), TRUE) == CSTR_LESS_THAN;
    }
};

std::string PathForMessage(const fs::path& path) {
    std::wstring displayPath = path.native();
    if (displayPath.size() > 512) {
        displayPath.resize(512);
        displayPath.append(L"...");
    }
    std::string result;
    if (!ToUtf8(displayPath, result)) {
        return "<unprintable path>";
    }
    return result;
}

bool ReadBoundedLine(std::istream& input, std::string& line, bool& tooLong) {
    line.clear();
    tooLong = false;
    char character = 0;
    while (input.get(character)) {
        if (character == '\n') {
            return true;
        }
        if (line.size() < maximumInputLine) {
            line.push_back(character);
        } else {
            tooLong = true;
        }
    }
    return !input.bad() && (!line.empty() || tooLong);
}

void ReportPathError(const fs::path& path, const std::string& error) {
    std::cerr << "getfacl: " << PathForMessage(path) << ": " << error << "\n";
}

bool InspectAndPrint(const fs::path& path, const Options& options) {
    FileAclInfo info;
    std::string error;
    if (!InspectAcl(path, options.numericIds, options.followSymlinks, info,
                    error)) {
        ReportPathError(path, error);
        return false;
    }
    FormatAcl(std::cout, info, options);
    return true;
}

bool ProcessPath(const fs::path& path, const Options& options) {
    if (path.native().size() >= maximumWindowsPath) {
        ReportPathError(path, "path exceeds the Windows path length limit");
        return false;
    }

    std::error_code errorCode;
    const fs::file_status linkStatus = fs::symlink_status(path, errorCode);
    if (errorCode) {
        ReportPathError(path, "unable to inspect path (" +
                                  std::to_string(errorCode.value()) + ")");
        return false;
    }
    if (linkStatus.type() == fs::file_type::not_found) {
        ReportPathError(path, "no such file or directory");
        return false;
    }

    fs::file_status targetStatus = linkStatus;
    if (options.followSymlinks || !fs::is_symlink(linkStatus)) {
        targetStatus = fs::status(path, errorCode);
        if (errorCode) {
            ReportPathError(path, "unable to inspect target (" +
                                      std::to_string(errorCode.value()) + ")");
            return false;
        }
    }

    const bool isDirectory = fs::is_directory(targetStatus);
    if (!options.recursive || !isDirectory) {
        return InspectAndPrint(path, options);
    }

    bool succeeded = InspectAndPrint(path, options);
    std::error_code iteratorError;
    const auto directoryOptions =
        options.followSymlinks
            ? fs::directory_options::follow_directory_symlink
            : fs::directory_options::none;
    fs::recursive_directory_iterator iterator(path, directoryOptions,
                                               iteratorError);
    const fs::recursive_directory_iterator end;
    if (iteratorError) {
        ReportPathError(path, "unable to enumerate directory (" +
                                  std::to_string(iteratorError.value()) + ")");
        return false;
    }

    std::set<std::wstring, WindowsPathLess> visitedDirectories;
    if (options.followSymlinks) {
        const fs::path canonicalRoot = fs::canonical(path, errorCode);
        if (errorCode) {
            ReportPathError(path, "unable to resolve recursive directory (" +
                                      std::to_string(errorCode.value()) + ")");
            return false;
        }
        visitedDirectories.insert(canonicalRoot.native());
    }

    while (iterator != end) {
        const fs::path currentPath = iterator->path();
        if (!InspectAndPrint(currentPath, options)) {
            succeeded = false;
        }

        if (options.followSymlinks) {
            std::error_code statusError;
            const bool currentIsDirectory = iterator->is_directory(statusError);
            if (statusError) {
                ReportPathError(currentPath,
                                "unable to inspect directory entry (" +
                                    std::to_string(statusError.value()) + ")");
                succeeded = false;
                iterator.disable_recursion_pending();
            } else if (currentIsDirectory) {
                const fs::path canonicalPath =
                    fs::canonical(currentPath, statusError);
                if (statusError) {
                    ReportPathError(
                        currentPath,
                        "unable to resolve recursive directory (" +
                            std::to_string(statusError.value()) + ")");
                    succeeded = false;
                    iterator.disable_recursion_pending();
                } else if (!visitedDirectories
                                .insert(canonicalPath.native())
                                .second) {
                    iterator.disable_recursion_pending();
                }
            }
        }

        iterator.increment(iteratorError);
        if (iteratorError) {
            ReportPathError(currentPath,
                            "directory traversal failed (" +
                                std::to_string(iteratorError.value()) + ")");
            iteratorError.clear();
            succeeded = false;
        }
    }
    return succeeded;
}

int ReadPathsFromStdin(const Options& options) {
    if (_setmode(_fileno(stdin), _O_BINARY) == -1) {
        std::cerr << "getfacl: unable to configure standard input\n";
        return EXIT_FAILURE;
    }

    bool succeeded = true;
    std::string line;
    bool tooLong = false;
    while (ReadBoundedLine(std::cin, line, tooLong)) {
        if (tooLong) {
            std::cerr << "getfacl: input path exceeds the 128 KiB limit\n";
            succeeded = false;
            continue;
        }
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }

        std::wstring widePath;
        if (!ToWide(line, widePath)) {
            std::cerr << "getfacl: standard input contains invalid UTF-8\n";
            succeeded = false;
            continue;
        }
        if (widePath.find(L'\0') != std::wstring::npos) {
            std::cerr << "getfacl: standard input path contains a null character\n";
            succeeded = false;
            continue;
        }
        if (!ProcessPath(fs::path(widePath), options)) {
            succeeded = false;
        }
    }
    if (std::cin.bad()) {
        std::cerr << "getfacl: error reading standard input\n";
        succeeded = false;
    }
    return succeeded ? EXIT_SUCCESS : EXIT_FAILURE;
}

}  // namespace

int App::Run(int argc, wchar_t* argv[]) {
    std::ios_base::sync_with_stdio(false);
    std::cin.tie(nullptr);

    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD consoleMode = 0;
    if (output != INVALID_HANDLE_VALUE &&
        GetConsoleMode(output, &consoleMode)) {
        SetConsoleOutputCP(CP_UTF8);
    }
    HANDLE errorOutput = GetStdHandle(STD_ERROR_HANDLE);
    if (errorOutput != INVALID_HANDLE_VALUE &&
        GetConsoleMode(errorOutput, &consoleMode)) {
        SetConsoleOutputCP(CP_UTF8);
    }

    try {
        Options options;
        std::wstring parseError;
        if (!ParseArguments(argc, argv, options, parseError)) {
            std::string message;
            if (!ToUtf8(parseError, message)) {
                message = "invalid command-line option";
            }
            std::cerr << "getfacl: " << message << "\n";
            std::cerr << "Try 'getfacl --help' for more information.\n";
            return EXIT_FAILURE;
        }
        if (options.showHelp) {
            PrintHelp(std::cout);
            return EXIT_SUCCESS;
        }
        if (options.showVersion) {
            PrintVersion(std::cout);
            return EXIT_SUCCESS;
        }
        if (options.paths.empty() && !options.readStdin &&
            !_isatty(_fileno(stdin))) {
            options.readStdin = true;
        }
        if (options.paths.empty() && !options.readStdin) {
            std::cerr << "getfacl: missing operand\n"
                         "Try 'getfacl --help' for more information.\n";
            return EXIT_FAILURE;
        }

        int result = EXIT_SUCCESS;
        if (options.readStdin && ReadPathsFromStdin(options) != EXIT_SUCCESS) {
            result = EXIT_FAILURE;
        }
        for (const fs::path& path : options.paths) {
            if (!ProcessPath(path, options)) {
                result = EXIT_FAILURE;
            }
        }
        return result;
    } catch (const std::exception& exception) {
        std::cerr << "getfacl: unexpected failure: " << exception.what()
                  << "\n";
        return EXIT_FAILURE;
    }
}

}  // namespace Getfacl
