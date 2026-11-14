#include "util.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <climits>
#include <fstream>
#include <memory>
#include <system_error>

namespace getent {
namespace {

constexpr std::size_t kMaxLineBytes = 64 * 1024;
constexpr std::size_t kMaxFileBytes = 64 * 1024 * 1024;

std::string format_message(DWORD code, DWORD flags) {
    wchar_t* buffer = nullptr;
    const DWORD length = FormatMessageW(
        flags | FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
            FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr,
        code,
        MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<LPWSTR>(&buffer),
        0,
        nullptr);

    std::string message;
    if (length != 0 && buffer != nullptr) {
        std::wstring_view text(buffer, length);
        while (!text.empty() && (text.back() == L'\r' || text.back() == L'\n' || text.back() == L' ')) {
            text.remove_suffix(1);
        }
        std::string converted;
        std::string ignored;
        if (to_utf8(text, converted, ignored)) {
            message = std::move(converted);
        }
    }
    if (buffer != nullptr) {
        LocalFree(buffer);
    }
    return message;
}

bool decode_system_line(std::string_view input, std::string& output, std::string& error) {
    std::wstring wide;
    if (to_wide(input, wide, error)) {
        return to_utf8(wide, output, error);
    }

    error.clear();
    if (input.size() > static_cast<std::size_t>(INT_MAX)) {
        error = "system database line exceeds the supported character limit";
        return false;
    }
    const int input_length = static_cast<int>(input.size());
    const int wide_length = MultiByteToWideChar(CP_ACP, 0, input.data(), input_length, nullptr, 0);
    if (wide_length == 0) {
        error = "cannot decode system database text: " + format_win_error(GetLastError());
        return false;
    }
    std::wstring legacy_wide(static_cast<std::size_t>(wide_length), L'\0');
    if (MultiByteToWideChar(CP_ACP, 0, input.data(), input_length, legacy_wide.data(), wide_length) == 0) {
        error = "cannot decode system database text: " + format_win_error(GetLastError());
        return false;
    }
    return to_utf8(legacy_wide, output, error);
}

bool lookup_account_sid(std::wstring_view account, std::vector<BYTE>& sid, SID_NAME_USE& use, DWORD& error_code) {
    if (account.empty() || account.size() > static_cast<std::size_t>(INT_MAX)) {
        error_code = ERROR_INVALID_PARAMETER;
        return false;
    }
    const std::wstring account_name(account);
    DWORD sid_size = 0;
    DWORD domain_size = 0;
    LookupAccountNameW(nullptr, account_name.c_str(), nullptr, &sid_size, nullptr, &domain_size, &use);
    error_code = GetLastError();
    if (error_code != ERROR_INSUFFICIENT_BUFFER || sid_size == 0) {
        return false;
    }

    sid.resize(sid_size);
    std::vector<wchar_t> domain(domain_size == 0 ? 1 : domain_size);
    if (!LookupAccountNameW(
            nullptr,
            account_name.c_str(),
            sid.data(),
            &sid_size,
            domain.data(),
            &domain_size,
            &use)) {
        error_code = GetLastError();
        sid.clear();
        return false;
    }
    sid.resize(sid_size);
    error_code = ERROR_SUCCESS;
    return true;
}

bool rid_from_sid(const std::vector<BYTE>& sid, DWORD& rid) {
    if (sid.empty() || !IsValidSid(const_cast<BYTE*>(sid.data()))) {
        return false;
    }
    const PUCHAR count = GetSidSubAuthorityCount(const_cast<BYTE*>(sid.data()));
    if (count == nullptr || *count == 0) {
        return false;
    }
    const DWORD* subauthority = GetSidSubAuthority(const_cast<BYTE*>(sid.data()), *count - 1);
    if (subauthority == nullptr) {
        return false;
    }
    rid = *subauthority;
    return true;
}

}

bool to_wide(std::string_view input, std::wstring& output, std::string& error) {
    output.clear();
    if (input.empty()) {
        return true;
    }
    if (input.size() > static_cast<std::size_t>(INT_MAX)) {
        error = "UTF-8 input exceeds the supported character limit";
        return false;
    }
    const int input_length = static_cast<int>(input.size());
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(), input_length, nullptr, 0);
    if (length == 0) {
        error = "invalid UTF-8 input: " + format_win_error(GetLastError());
        return false;
    }
    output.resize(static_cast<std::size_t>(length));
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(), input_length, output.data(), length) == 0) {
        error = "invalid UTF-8 input: " + format_win_error(GetLastError());
        output.clear();
        return false;
    }
    return true;
}

bool to_utf8(std::wstring_view input, std::string& output, std::string& error) {
    output.clear();
    if (input.empty()) {
        return true;
    }
    if (input.size() > static_cast<std::size_t>(INT_MAX)) {
        error = "wide-character input exceeds the supported conversion limit";
        return false;
    }
    const int input_length = static_cast<int>(input.size());
    const int length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, input.data(), input_length, nullptr, 0, nullptr, nullptr);
    if (length == 0) {
        error = "cannot encode UTF-8 text: " + format_win_error(GetLastError());
        return false;
    }
    output.resize(static_cast<std::size_t>(length));
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, input.data(), input_length, output.data(), length, nullptr, nullptr) == 0) {
        error = "cannot encode UTF-8 text: " + format_win_error(GetLastError());
        output.clear();
        return false;
    }
    return true;
}

std::string format_win_error(DWORD code) {
    const std::string message = format_message(code, 0);
    if (message.empty()) {
        return "Windows error " + std::to_string(code);
    }
    return "Windows error " + std::to_string(code) + ": " + message;
}

std::string format_netapi_error(NET_API_STATUS code) {
    const std::string message = format_message(static_cast<DWORD>(code), 0);
    if (message.empty()) {
        return "NetAPI error " + std::to_string(code);
    }
    return "NetAPI error " + std::to_string(code) + ": " + message;
}

std::string escape_field(std::string_view input) {
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string output;
    output.reserve(input.size());
    for (const unsigned char value : input) {
        if (value == '\\' || value == ':' || value == ',' || value < 0x20 || value == 0x7f) {
            output += "\\x";
            output.push_back(hex[value >> 4]);
            output.push_back(hex[value & 0x0f]);
        } else {
            output.push_back(static_cast<char>(value));
        }
    }
    return output;
}

std::string escape_token(std::string_view input) {
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string output;
    output.reserve(input.size());
    for (const unsigned char value : input) {
        if (value == '\\' || value <= 0x20 || value == 0x7f) {
            output += "\\x";
            output.push_back(hex[value >> 4]);
            output.push_back(hex[value & 0x0f]);
        } else {
            output.push_back(static_cast<char>(value));
        }
    }
    return output;
}

std::string lower_ascii(std::string_view input) {
    std::string output(input);
    std::transform(output.begin(), output.end(), output.begin(), [](unsigned char value) {
        return static_cast<char>(std::tolower(value));
    });
    return output;
}

bool equal_insensitive(std::string_view left, std::string_view right) {
    return left.size() == right.size() && lower_ascii(left) == lower_ascii(right);
}

bool equal_insensitive_unicode(std::string_view left, std::string_view right) {
    std::wstring left_wide;
    std::wstring right_wide;
    std::string error;
    if (!to_wide(left, left_wide, error) || !to_wide(right, right_wide, error) ||
        left_wide.size() > static_cast<std::size_t>(INT_MAX) ||
        right_wide.size() > static_cast<std::size_t>(INT_MAX)) {
        return false;
    }
    return CompareStringOrdinal(
               left_wide.data(),
               static_cast<int>(left_wide.size()),
               right_wide.data(),
               static_cast<int>(right_wide.size()),
               TRUE) == CSTR_EQUAL;
}

bool parse_dword(std::string_view input, DWORD& value) {
    if (input.empty()) {
        return false;
    }
    for (const unsigned char character : input) {
        if (character < '0' || character > '9') {
            return false;
        }
    }
    unsigned long parsed = 0;
    const auto result = std::from_chars(input.data(), input.data() + input.size(), parsed, 10);
    if (result.ec != std::errc{} || result.ptr != input.data() + input.size() || parsed > MAXDWORD) {
        return false;
    }
    value = static_cast<DWORD>(parsed);
    return true;
}

std::vector<std::string> split_words(std::string_view input) {
    std::vector<std::string> words;
    std::size_t index = 0;
    while (index < input.size()) {
        while (index < input.size() && std::isspace(static_cast<unsigned char>(input[index]))) {
            ++index;
        }
        const std::size_t start = index;
        while (index < input.size() && !std::isspace(static_cast<unsigned char>(input[index]))) {
            ++index;
        }
        if (start != index) {
            words.emplace_back(input.substr(start, index - start));
        }
    }
    return words;
}

std::string trim(std::string_view input) {
    std::size_t first = 0;
    while (first < input.size() && std::isspace(static_cast<unsigned char>(input[first]))) {
        ++first;
    }
    std::size_t last = input.size();
    while (last > first && std::isspace(static_cast<unsigned char>(input[last - 1]))) {
        --last;
    }
    return std::string(input.substr(first, last - first));
}

bool get_system_etc_path(std::wstring_view filename, std::filesystem::path& path, std::string& error) {
    std::vector<wchar_t> buffer(32768);
    const UINT length = GetSystemDirectoryW(buffer.data(), static_cast<UINT>(buffer.size()));
    if (length == 0 || length >= buffer.size()) {
        error = "cannot locate the Windows system directory: " + format_win_error(GetLastError());
        return false;
    }
    path = std::filesystem::path(std::wstring(buffer.data(), length)) / L"drivers" / L"etc" /
           std::wstring(filename);
    return true;
}

bool read_lines(const std::filesystem::path& path, std::vector<std::string>& lines, std::string& error, bool missing_ok) {
    lines.clear();
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        const DWORD code = GetLastError();
        if (missing_ok && (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND)) {
            return true;
        }
        error = "cannot access " + path.filename().string() + ": " + format_win_error(code);
        return false;
    }
    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        error = "system database path is a directory";
        return false;
    }

    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) {
        error = "cannot open system database " + path.filename().string();
        return false;
    }

    std::size_t total_bytes = 0;
    std::string line;
    while (std::getline(file, line)) {
        const std::size_t line_bytes = line.size() + 1;
        if (line.size() > kMaxLineBytes || line_bytes > kMaxFileBytes ||
            total_bytes > kMaxFileBytes - line_bytes) {
            error = "system database exceeds the supported size limit";
            return false;
        }
        total_bytes += line_bytes;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        std::string decoded;
        if (!decode_system_line(line, decoded, error)) {
            error = "cannot decode " + path.filename().string() + ": " + error;
            return false;
        }
        lines.push_back(std::move(decoded));
    }
    if (file.bad()) {
        error = "failed while reading system database " + path.filename().string();
        return false;
    }
    return true;
}

bool read_system_file(std::wstring_view filename, std::vector<std::string>& lines, std::string& error, bool missing_ok) {
    std::filesystem::path path;
    if (!get_system_etc_path(filename, path, error)) {
        return false;
    }
    return read_lines(path, lines, error, missing_ok);
}

bool get_local_computer_name(std::wstring& name, std::string& error) {
    std::vector<wchar_t> buffer(MAX_COMPUTERNAME_LENGTH + 1);
    DWORD length = static_cast<DWORD>(buffer.size());
    if (!GetComputerNameW(buffer.data(), &length)) {
        error = "cannot determine the local computer name: " + format_win_error(GetLastError());
        return false;
    }
    name.assign(buffer.data(), length);
    return true;
}

bool get_account_rid(std::wstring_view name, bool alias, DWORD& rid, std::string& error) {
    std::wstring computer;
    if (!get_local_computer_name(computer, error)) {
        return false;
    }

    std::vector<std::wstring> candidates;
    candidates.push_back(computer + L"\\" + std::wstring(name));
    if (alias) {
        candidates.push_back(L"BUILTIN\\" + std::wstring(name));
        candidates.emplace_back(name);
    }

    DWORD last_error = ERROR_NONE_MAPPED;
    for (const auto& candidate : candidates) {
        std::vector<BYTE> sid;
        SID_NAME_USE use{};
        DWORD error_code = ERROR_SUCCESS;
        if (!lookup_account_sid(candidate, sid, use, error_code)) {
            last_error = error_code;
            continue;
        }
        const bool expected_type = alias
            ? (use == SidTypeAlias || use == SidTypeWellKnownGroup)
            : use == SidTypeUser;
        if (!expected_type || !rid_from_sid(sid, rid)) {
            error = "Windows returned an unexpected SID type for a local account";
            return false;
        }
        return true;
    }
    error = "cannot resolve local account SID: " + format_win_error(last_error);
    return false;
}

}
