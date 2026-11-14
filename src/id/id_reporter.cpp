#include "id_reporter.hpp"

#include <Windows.h>

#include <cstdio>
#include <iostream>
#include <string>

namespace {

std::wstring JsonEscape(const std::wstring& input) {
    std::wstring output;
    for (wchar_t ch : input) {
        switch (ch) {
        case L'"': output += L"\\\""; break;
        case L'\\': output += L"\\\\"; break;
        case L'\b': output += L"\\b"; break;
        case L'\f': output += L"\\f"; break;
        case L'\n': output += L"\\n"; break;
        case L'\r': output += L"\\r"; break;
        case L'\t': output += L"\\t"; break;
        default:
            if (ch < 0x20) {
                static constexpr wchar_t hex[] = L"0123456789abcdef";
                output += L"\\u00";
                output.push_back(hex[(ch >> 4) & 0x0F]);
                output.push_back(hex[ch & 0x0F]);
            } else {
                output.push_back(ch);
            }
        }
    }
    return output;
}

std::wstring CsvEscape(const std::wstring& input) {
    std::wstring output = L"\"";
    for (wchar_t ch : input) {
        if (ch == L'"') output.push_back(L'"');
        output.push_back(ch);
    }
    output.push_back(L'"');
    return output;
}

bool WritePipe(const std::wstring& command, const std::wstring& text, std::wstring& error) {
    FILE* pipe = _wpopen(command.c_str(), L"wb");
    if (!pipe) {
        error = L"cannot start output pipe";
        return false;
    }
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
                                         static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (size == 0 && !text.empty()) {
        _pclose(pipe);
        error = L"cannot encode pipe output as UTF-8";
        return false;
    }
    std::string utf8(static_cast<size_t>(size), '\0');
    if (size && WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
                                    static_cast<int>(text.size()), utf8.data(), size, nullptr, nullptr) == 0) {
        _pclose(pipe);
        error = L"cannot encode pipe output as UTF-8";
        return false;
    }
    size_t written = 0;
    while (written < utf8.size()) {
        const size_t amount = std::fwrite(utf8.data() + written, 1, utf8.size() - written, pipe);
        if (!amount) break;
        written += amount;
    }
    const int exitStatus = _pclose(pipe);
    if (written != utf8.size()) {
        error = L"failed writing to output pipe";
        return false;
    }
    if (exitStatus != 0) {
        error = L"output pipe exited with status " + std::to_wstring(exitStatus);
        return false;
    }
    return true;
}

std::wstring FormatOutput(const IdOptions& options, const UserTokenData& data) {
    std::wstring raw;
    if (options.optUser) {
        raw = options.optName ? data.user.accountName : data.user.sidString;
        raw += L"\n";
    } else if (options.optGroup) {
        raw = options.optName ? data.primaryGroup.accountName : data.primaryGroup.sidString;
        raw += L"\n";
    } else if (options.optGroups) {
        for (size_t i = 0; i < data.groups.size(); ++i) {
            if (i) raw += L" ";
            raw += options.optName ? data.groups[i].accountName : data.groups[i].sidString;
        }
        raw += L"\n";
    } else {
        raw = L"uid=" + data.user.sidString + L"(" + data.user.accountName + L") gid=" +
              data.primaryGroup.sidString + L"(" + data.primaryGroup.accountName + L") groups=";
        for (size_t i = 0; i < data.groups.size(); ++i) {
            if (i) raw += L",";
            raw += data.groups[i].sidString + L"(" + data.groups[i].accountName + L")";
        }
        raw += L"\n";
    }

    if (options.format == IdOutputFormat::Json) return L"{\"output\":\"" + JsonEscape(raw) + L"\"}\n";
    if (options.format == IdOutputFormat::Csv) return L"output\r\n" + CsvEscape(raw) + L"\r\n";
    if (options.format == IdOutputFormat::Table) return L"OUTPUT\n------\n" + raw;
    return raw;
}

}

bool IdReporter::Emit(const IdOptions& options, const UserTokenData& data, std::wstring& error) {
    const std::wstring output = FormatOutput(options, data);
    if (!options.pipeCommand.empty()) return WritePipe(options.pipeCommand, output, error);
    std::wcout << output;
    std::wcout.flush();
    if (!std::wcout) {
        error = L"failed writing standard output";
        return false;
    }
    return true;
}
