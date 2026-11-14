#include "host_reporter.hpp"

#include <iostream>
#include <sstream>

namespace {

bool MatchesOutput(OutputFormat format, const std::wstring& expected,
                   const std::vector<ResolvedRecord>& records) {
    HostOptions options;
    options.format = format;
    std::wstring error;
    std::wostringstream output;
    std::wstreambuf* previous = std::wcout.rdbuf(output.rdbuf());
    const bool emitted = HostReporter::Emit(options, records, error);
    std::wcout.rdbuf(previous);
    return emitted && error.empty() && output.str() == expected;
}

}

int main() {
    const std::wstring value = L"line1\nquote\" slash\\\t";
    const std::vector<ResolvedRecord> records = {{L"na\"me", L"TXT", value}};

    std::wstring expectedJson =
        L"[{\"query\":\"na\\\"me\",\"type\":\"TXT\",\"result\":\"line1\\nquote\\\" slash";
    expectedJson += std::wstring(3, L'\\') + L"t\"}]\n";
    const std::wstring expectedCsv =
        L"query,type,result\r\n\"na\"\"me\",\"TXT\",\"line1\nquote\"\" slash\\\t\"\r\n";
    std::wstring expectedTable = L"QUERY\tTYPE\tRESULT\nna\"me\tTXT\tline1\\nquote\" slash";
    expectedTable += std::wstring(3, L'\\') + L"t\n";
    const std::wstring expectedStandard = L"na\"me descriptive text \"line1\nquote\" slash\\\t\"\n";

    if (!MatchesOutput(OutputFormat::Json, expectedJson, records) ||
        !MatchesOutput(OutputFormat::Csv, expectedCsv, records) ||
        !MatchesOutput(OutputFormat::Table, expectedTable, records) ||
        !MatchesOutput(OutputFormat::Standard, expectedStandard, records)) {
        std::wcerr << L"Reporter escaping test failed.\n";
        return 1;
    }

    std::cout << "Reporter escaping tests passed.\n";
    return 0;
}
