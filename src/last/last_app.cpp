#include "last_app.hpp"

#include "last_format.hpp"
#include "last_query.hpp"

#include <algorithm>
#include <climits>
#include <iostream>
#include <iomanip>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {
bool parseLineCount(const wchar_t* text, size_t& value) {
    if (!text || !*text) return false;
    size_t parsed = 0;
    for (const wchar_t* p = text; *p; ++p) {
        if (*p < L'0' || *p > L'9') return false;
        const size_t digit = static_cast<size_t>(*p - L'0');
        if (parsed > (static_cast<size_t>(INT_MAX) - digit) / 10) return false;
        parsed = parsed * 10 + digit;
    }
    if (!parsed) return false;
    value = parsed;
    return true;
}

void printUsage(const wchar_t* program) {
    std::wcout << L"Usage: " << program << L" [-n number] [-f file] [user ...]\n"
        << L"Options:\n"
        << L"  -n <number>   Limit output to the specified number of lines.\n"
        << L"  -f <file>     Read an exported .evtx log file instead of live event logs.\n"
        << L"  -h, --help    Show this help message.\n";
}

bool isAdministrator() {
    BOOL isAdmin = FALSE;
    PSID adminGroup = nullptr;
    SID_IDENTIFIER_AUTHORITY authority = SECURITY_NT_AUTHORITY;
    if (!AllocateAndInitializeSid(&authority, 2, SECURITY_BUILTIN_DOMAIN_RID,
        DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &adminGroup)) return false;
    const BOOL checked = CheckTokenMembership(nullptr, adminGroup, &isAdmin);
    FreeSid(adminGroup);
    return checked && isAdmin;
}
}

int LastApplication::run(int argc, wchar_t* argv[]) {
    SetConsoleOutputCP(CP_UTF8);
    size_t maxLines = 0;
    std::wstring evtxFile;
    std::unordered_set<std::wstring> filterUsers;

    for (int i = 1; i < argc; ++i) {
        const std::wstring arg = argv[i];
        if (arg == L"-h" || arg == L"--help") {
            printUsage(argv[0]);
            return 0;
        }
        if (arg == L"-n" || arg == L"-f") {
            if (i + 1 >= argc) {
                std::wcerr << L"last: " << arg << L" requires an argument\n";
                return 1;
            }
            const wchar_t* value = argv[++i];
            if (arg == L"-n") {
                if (!parseLineCount(value, maxLines)) {
                    std::wcerr << L"last: line count must be a positive integer\n";
                    return 1;
                }
            } else {
                evtxFile = value;
                if (evtxFile.empty()) {
                    std::wcerr << L"last: event file path must not be empty\n";
                    return 1;
                }
            }
            continue;
        }
        if (arg.size() > 1 && arg[0] == L'-' && arg[1] >= L'0' && arg[1] <= L'9') {
            if (!parseLineCount(arg.c_str() + 1, maxLines)) {
                std::wcerr << L"last: line count must be a positive integer\n";
                return 1;
            }
        } else if (arg.size() > 1 && arg[0] == L'-') {
            std::wcerr << L"last: unknown option " << arg << L"\n";
            return 1;
        } else {
            filterUsers.insert(arg);
        }
    }

    if (evtxFile.empty() && !isAdministrator()) {
        std::wcerr << L"last: warning: Administrator access may be required to read the Security log\n";
    }
    std::vector<EventRecord> events;
    bool querySucceeded = false;
    if (!evtxFile.empty()) {
        const wchar_t* query = L"*[System[(EventID=4624 or EventID=4634 or EventID=4647 or EventID=6005 or EventID=6006 or EventID=1074)]]";
        querySucceeded = QueryChannel(evtxFile, query, true, events);
    } else {
        const wchar_t* securityQuery = L"*[System[(EventID=4624 or EventID=4634 or EventID=4647)]]";
        const wchar_t* systemQuery = L"*[System[(EventID=6005 or EventID=6006 or EventID=1074)]]";
        const bool securitySucceeded = QueryChannel(L"Security", securityQuery, false, events);
        const bool systemSucceeded = QueryChannel(L"System", systemQuery, false, events);
        querySucceeded = securitySucceeded || systemSucceeded;
    }
    if (!querySucceeded) return 1;
    if (events.empty()) {
        std::cout << "No matching login or system events found.\n";
        return 0;
    }

    std::sort(events.begin(), events.end(), [](const EventRecord& left, const EventRecord& right) {
        return left.timestamp < right.timestamp;
    });
    const ULONGLONG earliestTimestamp = events.front().timestamp;
    std::unordered_map<std::wstring, ULONGLONG> activeLogoffs;
    ULONGLONG lastShutdownTime = 0;
    std::vector<DisplayRecord> displayList;

    for (auto it = events.rbegin(); it != events.rend(); ++it) {
        const EventRecord& record = *it;
        if (record.eventId == 6006 || record.eventId == 1074) {
            lastShutdownTime = record.timestamp;
        } else if (record.eventId == 6005) {
            DisplayRecord display;
            display.username = L"reboot";
            display.tty = L"system boot";
            display.loginTime = record.timestamp;
            display.logoutTime = lastShutdownTime;
            display.stillRunning = lastShutdownTime == 0;
            displayList.push_back(std::move(display));
            lastShutdownTime = 0;
        } else if (record.eventId == 4634 || record.eventId == 4647) {
            if (!record.logonId.empty()) activeLogoffs.emplace(record.logonId, record.timestamp);
        } else if (record.eventId == 4624) {
            if (!filterUsers.empty()) {
                const bool matched = std::any_of(filterUsers.begin(), filterUsers.end(),
                    [&](const std::wstring& user) { return _wcsicmp(record.username.c_str(), user.c_str()) == 0; });
                if (!matched) continue;
            } else if (IsSystemNoiseUser(record.username)) {
                continue;
            }

            DisplayRecord display;
            display.username = record.username;
            display.tty = LogonTypeToTTY(record.logonType);
            display.host = record.ipOrHost;
            display.loginTime = record.timestamp;
            const auto logoff = activeLogoffs.find(record.logonId);
            if (logoff != activeLogoffs.end()) {
                display.logoutTime = logoff->second;
                activeLogoffs.erase(logoff);
            } else {
                display.stillLoggedIn = true;
            }
            if (display.stillLoggedIn && lastShutdownTime && display.loginTime < lastShutdownTime) {
                display.stillLoggedIn = false;
                display.logoutTime = lastShutdownTime;
                display.wasShutdownTerminated = true;
            }
            displayList.push_back(std::move(display));
        }
    }

    if (maxLines && maxLines < displayList.size()) displayList.resize(maxLines);
    for (const DisplayRecord& display : displayList) {
        std::cout << std::left << std::setw(16) << WStrToStr(display.username)
            << std::setw(12) << WStrToStr(display.tty)
            << std::setw(16) << WStrToStr(display.host)
            << FormatTime(display.loginTime) << " - ";
        if (display.stillLoggedIn) {
            std::cout << "still logged in\n";
        } else if (display.stillRunning) {
            std::cout << "still running\n";
        } else {
            FILETIME endTime{static_cast<DWORD>(display.logoutTime),
                static_cast<DWORD>(display.logoutTime >> 32)};
            SYSTEMTIME utc{}, local{};
            if (!FileTimeToSystemTime(&endTime, &utc) ||
                !SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local)) {
                std::cerr << "last: could not format logoff time\n";
                return 1;
            }
            char timeBuffer[16];
            std::snprintf(timeBuffer, sizeof(timeBuffer), "%02d:%02d", local.wHour, local.wMinute);
            std::cout << (display.wasShutdownTerminated ? "down" : timeBuffer) << "  "
                << FormatDuration(display.loginTime, display.logoutTime) << "\n";
        }
    }
    if (displayList.empty()) std::cout << "No matching login or system events found.\n";
    std::cout << "\nwtmp begins " << FormatTime(earliestTimestamp) << "\n";
    return std::cout ? 0 : 1;
}
