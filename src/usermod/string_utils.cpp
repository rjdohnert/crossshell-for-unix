#include "string_utils.hpp"

#include <limits>

bool StringUtils::ToWide(std::string_view text, std::wstring& result,
                         std::string& error) {
    result.clear();
    if (text.size() > static_cast<size_t>(std::numeric_limits<int>::max()) ||
        text.find('\0') != std::string_view::npos) {
        error = "Input contains a NUL byte or exceeds the supported length.";
        return false;
    }
    if (text.empty()) {
        return true;
    }

    const int inputLength = static_cast<int>(text.size());
    const int required = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), inputLength, nullptr, 0);
    if (required == 0) {
        error = "Input is not valid UTF-8.";
        return false;
    }

    result.resize(static_cast<size_t>(required));
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                            inputLength, result.data(), required) == 0) {
        result.clear();
        error = "Input is not valid UTF-8.";
        return false;
    }
    return true;
}

bool StringUtils::ToUtf8(std::wstring_view text, std::string& result,
                         std::string& error) {
    result.clear();
    if (text.size() > static_cast<size_t>(std::numeric_limits<int>::max()) ||
        text.find(L'\0') != std::wstring_view::npos) {
        error = "Text contains a NUL character or exceeds the supported length.";
        return false;
    }
    if (text.empty()) {
        return true;
    }

    const int inputLength = static_cast<int>(text.size());
    const int required = WideCharToMultiByte(
        CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), inputLength, nullptr, 0,
        nullptr, nullptr);
    if (required == 0) {
        error = "Text cannot be represented as valid UTF-8.";
        return false;
    }

    result.resize(static_cast<size_t>(required));
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
                            inputLength, result.data(), required, nullptr,
                            nullptr) == 0) {
        result.clear();
        error = "Text cannot be represented as valid UTF-8.";
        return false;
    }
    return true;
}

std::string StringUtils::Trim(std::string_view text) {
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) {
        return {};
    }
    const size_t last = text.find_last_not_of(" \t\r\n");
    return std::string(text.substr(first, last - first + 1));
}

std::vector<std::string> StringUtils::Split(std::string_view text,
                                            char delimiter) {
    std::vector<std::string> tokens;
    size_t start = 0;
    while (start <= text.size()) {
        const size_t end = text.find(delimiter, start);
        const size_t length =
            end == std::string_view::npos ? text.size() - start : end - start;
        tokens.push_back(Trim(text.substr(start, length)));
        if (end == std::string_view::npos) {
            break;
        }
        start = end + 1;
    }
    return tokens;
}
