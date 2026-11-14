#include "host_reporter.hpp"

#include <windows.h>
#include <cstdio>
#include <iostream>
#include <limits>
#include <string>

namespace {

std::wstring EscapeJson(const std::wstring& value) {
    static constexpr wchar_t hex[] = L"0123456789abcdef";
    std::wstring result;
    result.reserve(value.size() + 8);
    for (size_t i = 0; i < value.size(); ++i) {
        const wchar_t ch = value[i];
        switch (ch) {
            case L'"': result += L"\\\""; break;
            case L'\\': result += L"\\\\"; break;
            case L'\b': result += L"\\b"; break;
            case L'\f': result += L"\\f"; break;
            case L'\n': result += L"\\n"; break;
            case L'\r': result += L"\\r"; break;
            case L'\t': result += L"\\t"; break;
            default:
                if (ch < 0x20) {
                    result += L"\\u00";
                    result.push_back(hex[(ch >> 4) & 0x0f]);
                    result.push_back(hex[ch & 0x0f]);
                } else if (ch >= 0xd800 && ch <= 0xdbff) {
                    if (i + 1 < value.size() && value[i + 1] >= 0xdc00 && value[i + 1] <= 0xdfff) {
                        result.push_back(ch);
                        result.push_back(value[++i]);
                    } else {
                        result += L"\\ufffd";
                    }
                } else if (ch >= 0xdc00 && ch <= 0xdfff) {
                    result += L"\\ufffd";
                } else {
                    result.push_back(ch);
                }
        }
    }
    return result;
}

std::wstring CsvField(const std::wstring& value) {
    std::wstring result = L"\"";
    for (wchar_t ch : value) {
        if (ch == L'"') result += L"\"\"";
        else result.push_back(ch);
    }
    result += L"\"";
    return result;
}

std::wstring TableField(const std::wstring& value) {
    std::wstring result;
    result.reserve(value.size());
    for (wchar_t ch : value) {
        switch (ch) {
            case L'\\': result += L"\\\\"; break;
            case L'\t': result += L"\\t"; break;
            case L'\n': result += L"\\n"; break;
            case L'\r': result += L"\\r"; break;
            default: result.push_back(ch);
        }
    }
    return result;
}

std::wstring StandardLine(const ResolvedRecord& record) {
    if (record.type == L"A") return record.query + L" has address " + record.value;
    if (record.type == L"AAAA") return record.query + L" has IPv6 address " + record.value;
    if (record.type == L"CNAME") return record.query + L" is an alias for " + record.value;
    if (record.type == L"MX") return record.query + L" mail is handled by " + record.value;
    if (record.type == L"NS") return record.query + L" name server " + record.value;
    if (record.type == L"PTR") return record.query + L" domain name pointer " + record.value;
    if (record.type == L"TXT") return record.query + L" descriptive text \"" + record.value + L"\"";
    return record.query + L" " + record.type + L" " + record.value;
}

std::wstring FormatOutput(const HostOptions& options, const std::vector<ResolvedRecord>& records) {
    std::wstring output;
    if (options.format == OutputFormat::Json) {
        output = L"[";
        for (size_t i = 0; i < records.size(); ++i) {
            if (i) output += L",";
            output += L"{\"query\":\"" + EscapeJson(records[i].query) + L"\",\"type\":\"" +
                      EscapeJson(records[i].type) + L"\",\"result\":\"" +
                      EscapeJson(records[i].value) + L"\"}";
        }
        output += L"]\n";
    } else if (options.format == OutputFormat::Csv) {
        output = L"query,type,result\r\n";
        for (const auto& record : records) {
            output += CsvField(record.query) + L"," + CsvField(record.type) + L"," +
                      CsvField(record.value) + L"\r\n";
        }
    } else if (options.format == OutputFormat::Table) {
        output = L"QUERY\tTYPE\tRESULT\n";
        for (const auto& record : records) {
            output += TableField(record.query) + L"\t" + TableField(record.type) + L"\t" +
                      TableField(record.value) + L"\n";
        }
    } else {
        for (const auto& record : records) output += StandardLine(record) + L"\n";
    }
    return output;
}

bool WritePipe(const std::wstring& command, const std::wstring& output, std::wstring& error) {
    FILE* pipe = _wpopen(command.c_str(), L"w");
    if (!pipe) {
        error = L"host: failed to open pipe command";
        return false;
    }

    bool succeeded = true;
    if (output.size() > static_cast<size_t>((std::numeric_limits<int>::max)())) {
        error = L"host: output is too large to encode";
        succeeded = false;
    } else {
        const int required = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, output.data(),
                                                 static_cast<int>(output.size()), nullptr, 0,
                                                 nullptr, nullptr);
        if (required == 0 && !output.empty()) {
            error = L"host: failed to encode pipe output as UTF-8";
            succeeded = false;
        } else {
            std::string utf8(static_cast<size_t>(required), '\0');
            if (required > 0 &&
                WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, output.data(),
                                    static_cast<int>(output.size()), utf8.data(), required,
                                    nullptr, nullptr) != required) {
                error = L"host: failed to encode pipe output as UTF-8";
                succeeded = false;
            } else {
                size_t offset = 0;
                while (offset < utf8.size()) {
                    const size_t written = std::fwrite(utf8.data() + offset, 1, utf8.size() - offset, pipe);
                    if (written == 0) {
                        error = L"host: failed writing to pipe command";
                        succeeded = false;
                        break;
                    }
                    offset += written;
                }
                if (succeeded && std::fflush(pipe) != 0) {
                    error = L"host: failed flushing pipe command";
                    succeeded = false;
                }
            }
        }
    }

    const int status = _pclose(pipe);
    if (status == -1) {
        if (succeeded) error = L"host: failed to close pipe command";
        succeeded = false;
    } else if (status != 0) {
        if (succeeded) error = L"host: pipe command failed with exit status " + std::to_wstring(status);
        succeeded = false;
    }
    return succeeded;
}

}

bool HostReporter::Emit(const HostOptions& options, const std::vector<ResolvedRecord>& records,
                        std::wstring& error) {
    const std::wstring output = FormatOutput(options, records);
    if (!options.pipeCommand.empty()) return WritePipe(options.pipeCommand, output, error);

    std::wcout.write(output.data(), static_cast<std::streamsize>(output.size()));
    std::wcout.flush();
    if (!std::wcout) {
        error = L"host: failed writing to standard output";
        return false;
    }
    return true;
}
