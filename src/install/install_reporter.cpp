#include "install_reporter.hpp"

#include <ctime>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace {

std::string FormatBytes(uintmax_t bytes) {
    std::ostringstream output;
    if (bytes >= 1024ULL * 1024ULL * 1024ULL) {
        output << std::fixed << std::setprecision(2) << static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0) << " g";
    } else if (bytes >= 1024ULL * 1024ULL) {
        output << std::fixed << std::setprecision(2) << static_cast<double>(bytes) / (1024.0 * 1024.0) << " m";
    } else if (bytes >= 1024ULL) {
        output << std::fixed << std::setprecision(1) << static_cast<double>(bytes) / 1024.0 << " k";
    } else {
        output << bytes << "  ";
    }
    return output.str();
}

}

void InstallReporter::PrintHeader(const InstallOptions& options) {
    if (options.noHeader) return;
    const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    char timeText[64]{};
    ctime_s(timeText, sizeof(timeText), &now);
    std::string timeString(timeText);
    if (!timeString.empty() && timeString.back() == '\n') timeString.pop_back();
    std::cout << "\n   Install  ::  Robust File Copy\n\n"
              << "  Started : " << timeString << "\n"
              << "   Source : " << options.source << "\n"
              << "     Dest : " << options.destination << "\n"
              << "    Files : ";
    for (const auto& pattern : options.fileSpecs) std::cout << pattern << ' ';
    std::cout << "\n  Options : ";
    if (options.mirror) std::cout << "--mirror ";
    else {
        if (options.allSubdirs) std::cout << "--all-subdirs ";
        else if (options.subdirs) std::cout << "--subdirs ";
        if (options.purge) std::cout << "--purge ";
    }
    if (options.maxLevel >= 0) std::cout << "--level=" << options.maxLevel << ' ';
    if (options.moveAll) std::cout << "--move-all ";
    else if (options.moveFiles) std::cout << "--move-files ";
    if (options.createZero) std::cout << "--create-zero ";
    if (options.dryRun) std::cout << "--dry-run ";
    std::cout << "--threads=" << options.threads << " --retries=" << options.retries
              << " --wait=" << options.waitSeconds << "s\n"
              << "-------------------------------------------------------------------------------\n\n";
}

void InstallReporter::LogDirectory(std::string_view path) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::cout << "          *Dir  : " << path << '\n';
}

void InstallReporter::LogFile(std::string_view label, uintmax_t size, std::string_view path) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::cout << std::setw(15) << label << ' ' << std::setw(10) << FormatBytes(size) << "  " << path << '\n';
}

void InstallReporter::LogError(std::string_view message) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::cerr << "  ERROR: " << message << '\n';
}

void InstallReporter::PrintSummary(const InstallStats& stats, std::chrono::milliseconds elapsed) {
    std::cout << "\n-------------------------------------------------------------------------------\n"
              << "               Total    Copied   Planned   Skipped  Mismatch    FAILED    Extras\n";
    const auto printRow = [](const char* name, uint64_t total, uint64_t copied, uint64_t planned,
                             uint64_t skipped, uint64_t mismatch, uint64_t failed, uint64_t extras) {
        std::cout << std::setw(8) << name << " : "
                  << std::setw(8) << total << ' ' << std::setw(8) << copied << ' '
                  << std::setw(8) << planned << ' ' << std::setw(8) << skipped << ' '
                  << std::setw(8) << mismatch << ' ' << std::setw(8) << failed << ' '
                  << std::setw(8) << extras << '\n';
    };
    printRow("Dirs", stats.dirsTotal, stats.dirsCopied, stats.dirsPlanned, stats.dirsSkipped,
             0, stats.dirsFailed, stats.dirsExtras);
    printRow("Files", stats.filesTotal, stats.filesCopied, stats.filesPlanned, stats.filesSkipped,
             stats.filesMismatch, stats.filesFailed, stats.filesExtras);
    std::cout << "   Bytes : " << std::setw(8) << FormatBytes(stats.bytesTotal) << ' '
              << std::setw(8) << FormatBytes(stats.bytesCopied) << ' '
              << std::setw(8) << FormatBytes(stats.bytesPlanned) << ' '
              << std::setw(8) << FormatBytes(stats.bytesSkipped) << ' '
              << std::setw(8) << FormatBytes(0) << ' '
              << std::setw(8) << FormatBytes(stats.bytesFailed) << ' '
              << std::setw(8) << FormatBytes(stats.bytesExtras) << '\n';

    const long long seconds = elapsed.count() / 1000;
    std::ostringstream time;
    time << std::setfill('0') << std::setw(2) << seconds / 3600 << ':'
         << std::setw(2) << (seconds % 3600) / 60 << ':' << std::setw(2) << seconds % 60;
    std::cout << "   Times : " << time.str() << "\n"
              << "-------------------------------------------------------------------------------\n";
}
