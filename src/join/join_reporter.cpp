#include "join_reporter.hpp"

#include <cstdio>
#include <iostream>
#include <string>
#include <windows.h>

namespace {
bool toUtf8(const std::wstring& text, std::string& result) {
    if (text.empty()) {
        result.clear();
        return true;
    }
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
        static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (size <= 0) return false;
    result.resize(static_cast<size_t>(size));
    return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
        static_cast<int>(text.size()), result.data(), size, nullptr, nullptr) == size;
}

std::wstring escapeJson(const std::wstring& input) {
    std::wstring escaped;
    for (wchar_t ch : input) {
        switch (ch) {
        case L'"': escaped += L"\\\""; break;
        case L'\\': escaped += L"\\\\"; break;
        case L'\b': escaped += L"\\b"; break;
        case L'\f': escaped += L"\\f"; break;
        case L'\n': escaped += L"\\n"; break;
        case L'\r': escaped += L"\\r"; break;
        case L'\t': escaped += L"\\t"; break;
        default:
            if (ch < 0x20) {
                constexpr wchar_t hex[] = L"0123456789abcdef";
                escaped += L"\\u00";
                escaped += hex[(ch >> 4) & 0x0f];
                escaped += hex[ch & 0x0f];
            } else {
                escaped += ch;
            }
        }
    }
    return escaped;
}

std::wstring escapeCsv(const std::wstring& input) {
    std::wstring escaped = L"\"";
    for (wchar_t ch : input) {
        if (ch == L'"') escaped += L"\"\"";
        else escaped += ch;
    }
    escaped += L'"';
    return escaped;
}
}

int JoinReporter::dispatch(const std::wstring& content, int format, const std::wstring& pipeCommand) {
    std::wstring text;
    if (format == 1) {
        text = L"{\"joined\":\"" + escapeJson(content) + L"\"}\n";
    } else if (format == 2) {
        text = L"joined\n" + escapeCsv(content) + L"\n";
    } else if (format == 3) {
        text = L"JOINED\n------\n" + content;
        if (!text.empty() && text.back() != L'\n') text += L'\n';
    } else {
        text = content;
    }

    if (pipeCommand.empty()) {
        std::wcout << text;
        return std::wcout ? 0 : 1;
    }

    FILE* pipe = _wpopen(pipeCommand.c_str(), L"w");
    if (!pipe) {
        std::wcerr << L"join: failed to open output pipe\n";
        return 1;
    }
    std::string utf8;
    const bool converted = toUtf8(text, utf8);
    const size_t written = converted ? std::fwrite(utf8.data(), 1, utf8.size(), pipe) : 0;
    const int flushResult = std::fflush(pipe);
    const int closeResult = _pclose(pipe);
    if (!converted || written != utf8.size() || flushResult != 0 || closeResult != 0) {
        std::wcerr << L"join: failed while writing to output pipe\n";
        return 1;
    }
    return 0;
}
