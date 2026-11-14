#include "kgdb_types.hpp"

#include <cstdlib>
#include <utility>

std::string RESET = "\x1b[0m";
std::string BOLD = "\x1b[1m";
std::string GREEN = "\x1b[1;32m";
std::string CYAN = "\x1b[1;36m";
std::string YELLOW = "\x1b[1;33m";
std::string RED = "\x1b[1;31m";
std::string MAGENTA = "\x1b[1;35m";
std::string GRAY = "\x1b[90m";

void DisableColor() {
    RESET.clear(); BOLD.clear(); GREEN.clear(); CYAN.clear();
    YELLOW.clear(); RED.clear(); MAGENTA.clear(); GRAY.clear();
}

bool ParsePortNumber(const std::string& text, int& port) {
    if (text.empty()) return false;
    char* end = nullptr;
    const long parsed = std::strtol(text.c_str(), &end, 10);
    if (end == text.c_str() || *end != '\0' || parsed < 1 || parsed > 65535) return false;
    port = static_cast<int>(parsed);
    return true;
}

bool ParseHostPort(const std::string& input, std::string& host, int& port, int defaultPort) {
    if (input.empty()) return false;
    if (input.front() == '[') {
        const size_t close = input.find(']');
        if (close == std::string::npos || close == 1) return false;
        if (close + 1 == input.size()) {
            if (defaultPort < 1 || defaultPort > 65535) return false;
            host = input.substr(1, close - 1);
            port = defaultPort;
            return true;
        }
        if (input[close + 1] != ':') return false;
        const std::string parsedHost = input.substr(1, close - 1);
        int parsedPort = 0;
        if (!ParsePortNumber(input.substr(close + 2), parsedPort)) return false;
        host = parsedHost;
        port = parsedPort;
        return true;
    }

    const size_t colon = input.find(':');
    if (colon == std::string::npos) {
        if (defaultPort < 1 || defaultPort > 65535) return false;
        host = input;
        port = defaultPort;
        return !host.empty();
    }
    if (colon == 0 || colon != input.rfind(':')) return false;
    const std::string parsedHost = input.substr(0, colon);
    int parsedPort = 0;
    if (parsedHost.empty() || !ParsePortNumber(input.substr(colon + 1), parsedPort)) return false;
    host = parsedHost;
    port = parsedPort;
    return true;
}

WsaContext::WsaContext() : initialized_(WSAStartup(MAKEWORD(2, 2), &wsaData_) == 0) {}
WsaContext::~WsaContext() { if (initialized_) WSACleanup(); }
bool WsaContext::IsReady() const { return initialized_; }

bool EnableDebugPrivilege() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) return false;
    TOKEN_PRIVILEGES privileges{};
    LUID luid{};
    bool acquired = false;
    if (LookupPrivilegeValueA(nullptr, "SeDebugPrivilege", &luid)) {
        privileges.PrivilegeCount = 1;
        privileges.Privileges[0].Luid = luid;
        privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        SetLastError(ERROR_SUCCESS);
        if (AdjustTokenPrivileges(token, FALSE, &privileges, sizeof(privileges), nullptr, nullptr))
            acquired = GetLastError() == ERROR_SUCCESS;
    }
    CloseHandle(token);
    return acquired;
}

void EnableVTMode() {
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    if (output == INVALID_HANDLE_VALUE) return;
    DWORD mode = 0;
    if (GetConsoleMode(output, &mode))
        SetConsoleMode(output, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
}
