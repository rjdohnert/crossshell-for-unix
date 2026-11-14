#include "string_utils.hpp"

#include <limits>

bool StringUtils::ToWideUtf8(std::string_view input, std::wstring& output,
                             std::wstring& error) {
    output.clear();
    if (input.size() > static_cast<size_t>(std::numeric_limits<int>::max()) ||
        input.find('\0') != std::string_view::npos) {
        error = L"Input contains a NUL byte or exceeds the supported length.";
        return false;
    }
    if (input.empty()) {
        return true;
    }

    const int inputLength = static_cast<int>(input.size());
    const int required = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                              input.data(), inputLength,
                                              nullptr, 0);
    if (required == 0) {
        error = L"Input is not valid UTF-8.";
        return false;
    }

    output.resize(static_cast<size_t>(required));
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(),
                            inputLength, output.data(), required) == 0) {
        output.clear();
        error = L"Input is not valid UTF-8.";
        return false;
    }
    return true;
}

std::wstring StringUtils::Trim(std::wstring_view text) {
    constexpr std::wstring_view whitespace = L" \t\r\n";
    const size_t first = text.find_first_not_of(whitespace);
    if (first == std::wstring_view::npos) {
        return {};
    }
    const size_t last = text.find_last_not_of(whitespace);
    return std::wstring(text.substr(first, last - first + 1));
}

std::wstring StringUtils::SafeText(std::wstring_view text) {
    std::wstring safe(text);
    for (wchar_t& character : safe) {
        if (character < L' ' || character == 0x7f) {
            character = L'?';
        }
    }
    return safe;
}
