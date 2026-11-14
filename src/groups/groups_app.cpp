#define WIN32_LEAN_AND_MEAN
#include "groups_app.hpp"

#include "groups_cli.hpp"
#include "groups_input.hpp"
#include "groups_query.hpp"

#include <windows.h>
#include <lm.h>

#include <fcntl.h>
#include <io.h>

#include <iostream>
#include <string>
#include <utility>

namespace {
constexpr size_t kMaxInputRecordBytes = 64 * 1024;
constexpr wchar_t kHexDigits[] = L"0123456789abcdef";

bool IsTerminalInput() {
    return _isatty(_fileno(stdin)) != 0;
}

std::wstring SafeText(const std::wstring& value) {
    std::wstring safe;
    for (wchar_t character : value) {
        if (character < 0x20 || (character >= 0x7f && character <= 0x9f)) {
            const unsigned int code = static_cast<unsigned int>(character);
            safe += L"\\u";
            safe.push_back(kHexDigits[(code >> 12) & 0x0f]);
            safe.push_back(kHexDigits[(code >> 8) & 0x0f]);
            safe.push_back(kHexDigits[(code >> 4) & 0x0f]);
            safe.push_back(kHexDigits[code & 0x0f]);
        } else {
            safe.push_back(character);
        }
    }
    return safe;
}

enum class InputLineStatus {
    line,
    end,
    tooLong,
    error
};

InputLineStatus ReadInputLine(std::string& line) {
    line.clear();
    bool receivedData = false;
    bool tooLong = false;
    for (;;) {
        const int next = std::cin.get();
        if (next == std::char_traits<char>::eof()) {
            if (std::cin.bad() || (!std::cin.eof() && std::cin.fail())) {
                return InputLineStatus::error;
            }
            if (!receivedData && !tooLong) return InputLineStatus::end;
            return tooLong ? InputLineStatus::tooLong : InputLineStatus::line;
        }
        if (next == '\n') {
            return tooLong ? InputLineStatus::tooLong : InputLineStatus::line;
        }
        receivedData = true;
        if (line.size() < kMaxInputRecordBytes) {
            line.push_back(static_cast<char>(next));
        } else {
            tooLong = true;
        }
    }
}

int StatusForError(unsigned long status) {
    if (status == NERR_UserNotFound || status == ERROR_NO_SUCH_USER) return 1;
    if (status == ERROR_INVALID_NAME || status == ERROR_INVALID_PARAMETER) {
        return 2;
    }
    return 4;
}
}

GroupsApplication::GroupsApplication(CommandOptions options)
    : m_options(std::move(options)) {}

int GroupsApplication::Run() {
    if (m_options.showHelp) {
        CommandLineParser::PrintHelp();
        return 0;
    }
    if (m_options.showVersion) {
        CommandLineParser::PrintVersion();
        return 0;
    }
    if (m_options.readFromStdin ||
        (m_options.usernames.empty() && !IsTerminalInput())) {
        return ProcessInput();
    }
    if (m_options.usernames.empty()) {
        std::wstring username;
        unsigned long errorCode = ERROR_SUCCESS;
        if (!GetCurrentUsername(username, errorCode)) {
            std::wcerr << L"groups: cannot determine the current username: "
                       << GroupQueryErrorMessage(errorCode) << L'\n';
            return 4;
        }
        return ProcessSingleUser(username, false);
    }

    int overallStatus = 0;
    const bool printPrefix = m_options.usernames.size() > 1;
    for (const std::wstring& username : m_options.usernames) {
        const int status = ProcessSingleUser(username, printPrefix);
        if (status != 0 && overallStatus == 0) overallStatus = status;
    }
    return overallStatus;
}

int GroupsApplication::ProcessSingleUser(const std::wstring& username,
                                         bool printPrefix) {
    if (m_options.verbose && !m_options.quiet) {
        std::wcerr << L"groups: querying memberships for '"
                   << SafeText(username) << L"'\n";
    }

    GroupQueryResult result = QueryUserGroups(username, m_options.showSid);
    if (!result.success) {
        std::wcerr << L"groups: '" << SafeText(username) << L"': "
                   << result.errorMessage << L'\n';
        return StatusForError(result.errorCode);
    }

    if (printPrefix) std::wcout << SafeText(username) << L" : ";
    for (size_t i = 0; i < result.groups.size(); ++i) {
        const GroupInfo& group = result.groups[i];
        std::wcout << SafeText(group.name);
        if (m_options.showType) {
            std::wcout << (group.isLocal ? L"[Local]" : L"[Global]");
        }
        if (m_options.showSid) std::wcout << L"(" << SafeText(group.sid) << L")";
        if (i + 1 < result.groups.size()) std::wcout << m_options.delimiter;
    }
    std::wcout << L'\n';
    return std::wcout ? 0 : 4;
}

int GroupsApplication::ProcessInput() {
    if (_setmode(_fileno(stdin), _O_BINARY) == -1) {
        std::wcerr << L"groups: cannot enable binary standard input\n";
        return 4;
    }

    std::string line;
    size_t lineNumber = 0;
    size_t processed = 0;
    int overallStatus = 0;
    if (m_options.verbose && !m_options.quiet) {
        std::wcerr << L"groups: reading UTF-8 usernames from standard input\n";
    }
    for (;;) {
        const InputLineStatus inputStatus = ReadInputLine(line);
        if (inputStatus == InputLineStatus::end) break;
        if (inputStatus == InputLineStatus::error) {
            std::wcerr << L"groups: failed while reading standard input\n";
            if (overallStatus == 0) overallStatus = 4;
            break;
        }
        ++lineNumber;
        if (inputStatus == InputLineStatus::tooLong) {
            std::wcerr << L"groups: input line " << lineNumber
                       << L" exceeds the 64 KiB limit\n";
            if (overallStatus == 0) overallStatus = 2;
            continue;
        }

        std::wstring username;
        std::wstring error;
        bool skip = false;
        if (!ParseUsernameLine(line, username, skip, error)) {
            std::wcerr << L"groups: input line " << lineNumber << L": "
                       << error << L'\n';
            if (overallStatus == 0) overallStatus = 2;
            continue;
        }
        if (skip) continue;

        ++processed;
        const int status = ProcessSingleUser(username, true);
        if (status != 0 && overallStatus == 0) overallStatus = status;
    }

    if (m_options.verbose && !m_options.quiet) {
        std::wcerr << L"groups: processed " << processed
                   << L" input records\n";
    }
    return overallStatus;
}
