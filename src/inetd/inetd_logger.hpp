#pragma once

#include <mutex>
#include <string>

enum class InetdLogLevel {
    Debug,
    Info,
    Warning,
    Error
};

class InetdLogger {
public:
    static InetdLogger& Instance();
    void Configure(bool debug, bool verbose);
    void Log(InetdLogLevel level, const std::string& message);

private:
    std::mutex mutex_;
    bool debug_ = false;
    bool verbose_ = false;
};
