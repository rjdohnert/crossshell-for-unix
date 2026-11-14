#pragma once

#include <cstdint>
#include <string>

namespace HostmapFormatUtils {
std::string Bytes(uint64_t value);
std::string Uptime(uint64_t milliseconds);
std::string Architecture(uint16_t architecture);
bool WideToUtf8(const std::wstring& value, std::string& output);
std::string Win32Error(const std::string& operation, unsigned long code);
}
