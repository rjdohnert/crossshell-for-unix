#pragma once

#include "install_types.hpp"

#include <chrono>
#include <mutex>
#include <string_view>

class InstallReporter {
public:
    void PrintHeader(const InstallOptions& options);
    void LogDirectory(std::string_view path);
    void LogFile(std::string_view label, uintmax_t size, std::string_view path);
    void LogError(std::string_view message);
    void PrintSummary(const InstallStats& stats, std::chrono::milliseconds elapsed);

private:
    std::mutex mutex_;
};
