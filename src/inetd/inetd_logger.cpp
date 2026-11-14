#include "inetd_logger.hpp"

#include <Windows.h>

#include <cstdio>
#include <iostream>

InetdLogger& InetdLogger::Instance() {
    static InetdLogger logger;
    return logger;
}

void InetdLogger::Configure(bool debug, bool verbose) {
    debug_ = debug;
    verbose_ = verbose;
}

void InetdLogger::Log(InetdLogLevel level, const std::string& message) {
    if (level == InetdLogLevel::Debug && !debug_) return;
    if (level == InetdLogLevel::Info && !verbose_ && !debug_) return;
    std::lock_guard<std::mutex> lock(mutex_);

    SYSTEMTIME now{};
    GetLocalTime(&now);
    const char* levelName = "INFO";
    switch (level) {
    case InetdLogLevel::Debug: levelName = "DEBUG"; break;
    case InetdLogLevel::Info: levelName = "INFO"; break;
    case InetdLogLevel::Warning: levelName = "WARN"; break;
    case InetdLogLevel::Error: levelName = "ERROR"; break;
    }

    char timestamp[32]{};
    std::snprintf(timestamp, sizeof(timestamp), "%04u-%02u-%02u %02u:%02u:%02u",
                  now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    std::cout << '[' << timestamp << "] [" << levelName << "] " << message << '\n';
    std::cout.flush();
}
