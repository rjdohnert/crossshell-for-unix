#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

struct InstallOptions {
    std::string source;
    std::string destination;
    std::vector<std::string> fileSpecs{"*"};
    std::vector<std::string> excludeFiles;
    std::vector<std::string> excludeDirs;
    bool subdirs = false;
    bool allSubdirs = false;
    bool mirror = false;
    bool purge = false;
    int maxLevel = -1;
    bool excludeChanged = false;
    bool excludeNewer = false;
    bool excludeOlder = false;
    uintmax_t maxSize = UINTMAX_MAX;
    uintmax_t minSize = 0;
    bool moveFiles = false;
    bool moveAll = false;
    bool createZero = false;
    int retries = 3;
    int waitSeconds = 5;
    int threads = 1;
    bool dryRun = false;
    bool verbose = false;
    bool noProgress = false;
    bool noFileList = false;
    bool noDirList = false;
    bool noHeader = false;
    bool noSummary = false;
    bool showHelp = false;
    bool showVersion = false;
};

struct InstallStats {
    std::atomic<uint64_t> dirsTotal{0};
    std::atomic<uint64_t> dirsCopied{0};
    std::atomic<uint64_t> dirsPlanned{0};
    std::atomic<uint64_t> dirsSkipped{0};
    std::atomic<uint64_t> dirsFailed{0};
    std::atomic<uint64_t> dirsExtras{0};
    std::atomic<uint64_t> filesTotal{0};
    std::atomic<uint64_t> filesCopied{0};
    std::atomic<uint64_t> filesPlanned{0};
    std::atomic<uint64_t> filesSkipped{0};
    std::atomic<uint64_t> filesMismatch{0};
    std::atomic<uint64_t> filesFailed{0};
    std::atomic<uint64_t> filesExtras{0};
    std::atomic<uintmax_t> bytesTotal{0};
    std::atomic<uintmax_t> bytesCopied{0};
    std::atomic<uintmax_t> bytesPlanned{0};
    std::atomic<uintmax_t> bytesSkipped{0};
    std::atomic<uintmax_t> bytesFailed{0};
    std::atomic<uintmax_t> bytesExtras{0};
};

enum class InstallFileAction {
    CopyNew,
    CopyNewer,
    CopyOlder,
    CopyChanged,
    SkipSame
};

struct InstallFileTask {
    std::filesystem::path source;
    std::filesystem::path destination;
    InstallFileAction action = InstallFileAction::CopyNew;
    uintmax_t size = 0;
    std::filesystem::file_time_type lastWrite;
};
