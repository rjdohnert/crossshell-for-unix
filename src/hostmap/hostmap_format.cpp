#include "hostmap_format.hpp"

#include <windows.h>

#include <iomanip>
#include <limits>
#include <sstream>

namespace HostmapFormatUtils {

std::string Bytes(uint64_t value) {
    static constexpr const char* units[] = {"B", "KB", "MB", "GB", "TB", "PB"};
    double count = static_cast<double>(value);
    size_t unit = 0;
    while (count >= 1024.0 && unit + 1 < sizeof(units) / sizeof(units[0])) {
        count /= 1024.0;
        ++unit;
    }
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(2) << count << " " << units[unit];
    return stream.str();
}

std::string Uptime(uint64_t milliseconds) {
    uint64_t seconds = milliseconds / 1000;
    const uint64_t days = seconds / 86400;
    seconds %= 86400;
    const uint64_t hours = seconds / 3600;
    seconds %= 3600;
    const uint64_t minutes = seconds / 60;
    seconds %= 60;

    std::ostringstream stream;
    if (days) stream << days << "d ";
    if (hours || days) stream << hours << "h ";
    stream << minutes << "m " << seconds << "s";
    return stream.str();
}

std::string Architecture(uint16_t architecture) {
    switch (architecture) {
        case PROCESSOR_ARCHITECTURE_AMD64: return "x86_64 (64-bit AMD/Intel)";
        case PROCESSOR_ARCHITECTURE_ARM: return "ARM (32-bit)";
        case PROCESSOR_ARCHITECTURE_ARM64: return "ARM64 (64-bit)";
        case PROCESSOR_ARCHITECTURE_INTEL: return "x86 (32-bit)";
        case PROCESSOR_ARCHITECTURE_IA64: return "Itanium (IA-64)";
        default: return "Unknown Architecture";
    }
}

bool WideToUtf8(const std::wstring& value, std::string& output) {
    if (value.empty()) {
        output.clear();
        return true;
    }
    if (value.size() > static_cast<size_t>((std::numeric_limits<int>::max)())) return false;
    const int required = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                                             static_cast<int>(value.size()), nullptr, 0,
                                             nullptr, nullptr);
    if (required == 0) return false;
    output.resize(static_cast<size_t>(required));
    return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                               static_cast<int>(value.size()), output.data(), required,
                               nullptr, nullptr) == required;
}

std::string Win32Error(const std::string& operation, unsigned long code) {
    return operation + " failed (Win32 error " + std::to_string(code) + ")";
}

}
