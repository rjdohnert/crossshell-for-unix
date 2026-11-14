#define WIN32_LEAN_AND_MEAN
#include "groups_input.hpp"

#include <windows.h>

#include <limits>

namespace {
std::string TrimAscii(std::string_view text) {
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) return {};
    const size_t last = text.find_last_not_of(" \t\r\n");
    return std::string(text.substr(first, last - first + 1));
}

bool ToWideUtf8(std::string_view input, std::wstring& output,
                std::wstring& error) {
    output.clear();
    if (input.find('\0') != std::string_view::npos) {
        error = L"input records cannot contain NUL characters";
        return false;
    }
    if (input.size() >
        static_cast<size_t>((std::numeric_limits<int>::max)())) {
        error = L"input record is too long";
        return false;
    }
    if (input.empty()) return true;

    const int inputLength = static_cast<int>(input.size());
    const int required = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, input.data(), inputLength, nullptr, 0);
    if (required <= 0) {
        error = L"input record is not valid UTF-8";
        return false;
    }
    output.resize(static_cast<size_t>(required));
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(),
                            inputLength, output.data(), required) != required) {
        output.clear();
        error = L"input record is not valid UTF-8";
        return false;
    }
    return true;
}

bool FindDelimiter(std::string_view text, size_t& delimiterPosition,
                   char& delimiter) {
    bool quoted = false;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '"') {
            if (quoted && i + 1 < text.size() && text[i + 1] == '"') {
                ++i;
            } else {
                quoted = !quoted;
            }
        } else if (!quoted &&
                   (text[i] == ',' || text[i] == ';' || text[i] == '\t')) {
            delimiterPosition = i;
            delimiter = text[i];
            return true;
        }
    }
    return false;
}

bool ParseFirstField(std::string_view text, size_t delimiterPosition,
                     bool hasDelimiter, char delimiter, std::string& field,
                     std::wstring& error) {
    size_t position = 0;
    while (position < text.size() && text[position] == ' ') ++position;
    field.clear();
    if (position < text.size() && text[position] == '"') {
        ++position;
        bool closed = false;
        while (position < text.size()) {
            const char character = text[position++];
            if (character != '"') {
                field.push_back(character);
                continue;
            }
            if (position < text.size() && text[position] == '"') {
                field.push_back('"');
                ++position;
            } else {
                closed = true;
                break;
            }
        }
        if (!closed) {
            error = L"unterminated quoted username";
            return false;
        }
        while (position < text.size() && text[position] == ' ') ++position;
        if (hasDelimiter) {
            if (position != delimiterPosition || text[position] != delimiter) {
                error = L"unexpected data after quoted username";
                return false;
            }
        } else if (position != text.size()) {
            error = L"unexpected data after quoted username";
            return false;
        }
        return true;
    }

    const size_t end = hasDelimiter ? delimiterPosition : text.size();
    for (size_t i = position; i < end; ++i) {
        if (text[i] == '"') {
            error = L"quote in an unquoted username";
            return false;
        }
    }
    field = TrimAscii(text.substr(position, end - position));
    return true;
}
}

bool ParseUsernameLine(std::string_view line, std::wstring& username,
                       bool& skip, std::wstring& error) {
    username.clear();
    skip = false;
    error.clear();
    if (line.size() >= 3 &&
        static_cast<unsigned char>(line[0]) == 0xef &&
        static_cast<unsigned char>(line[1]) == 0xbb &&
        static_cast<unsigned char>(line[2]) == 0xbf) {
        line.remove_prefix(3);
    }

    std::wstring validated;
    if (!ToWideUtf8(line, validated, error)) return false;
    const std::string trimmed = TrimAscii(line);
    if (trimmed.empty() || trimmed[0] == '#') {
        skip = true;
        return true;
    }

    size_t delimiterPosition = 0;
    char delimiter = '\0';
    const bool hasDelimiter =
        FindDelimiter(trimmed, delimiterPosition, delimiter);
    std::string field;
    if (!ParseFirstField(trimmed, delimiterPosition, hasDelimiter, delimiter,
                         field, error)) {
        return false;
    }
    if (field.empty()) {
        error = L"input record requires a nonempty username";
        return false;
    }
    return ToWideUtf8(field, username, error);
}
