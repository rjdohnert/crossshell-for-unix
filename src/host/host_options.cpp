#include "host_options.hpp"

#include <algorithm>
#include <cwctype>
#include <iostream>

namespace {

bool IsSupportedType(const std::wstring& type) {
    return type == L"A" || type == L"AAAA" || type == L"CNAME" || type == L"MX" ||
           type == L"NS" || type == L"PTR" || type == L"TXT";
}

bool ParseTypeList(const std::wstring& value, std::vector<std::wstring>& types) {
    size_t start = 0;
    while (start <= value.size()) {
        const size_t comma = value.find(L',', start);
        std::wstring type = value.substr(start, comma == std::wstring::npos ? comma : comma - start);
        if (type.empty()) return false;
        std::transform(type.begin(), type.end(), type.begin(),
                       [](wchar_t ch) { return static_cast<wchar_t>(std::towupper(ch)); });
        if (!IsSupportedType(type)) return false;
        if (std::find(types.begin(), types.end(), type) == types.end()) {
            types.push_back(std::move(type));
        }
        if (comma == std::wstring::npos) break;
        start = comma + 1;
    }
    return !types.empty();
}

bool ReadOptionValue(int argc, wchar_t* argv[], int& index, std::wstring& value,
                     const std::wstring& option, std::wstring& error) {
    if (index + 1 >= argc || !argv[index + 1] || argv[index + 1][0] == L'\0') {
        error = L"host: option requires a value: " + option;
        return false;
    }
    value = argv[++index];
    return true;
}

}

bool HostOptionsParser::Parse(int argc, wchar_t* argv[], HostOptions& options, std::wstring& error) {
    bool positionalOnly = false;
    std::vector<std::wstring> positional;

    for (int i = 1; i < argc; ++i) {
        const std::wstring argument = argv[i] ? argv[i] : L"";
        if (!positionalOnly && argument == L"--") {
            positionalOnly = true;
        } else if (!positionalOnly && (argument == L"-h" || argument == L"--help")) {
            options.showHelp = true;
            return true;
        } else if (!positionalOnly && (argument == L"-v" || argument == L"-V" || argument == L"--version")) {
            options.showVersion = true;
            return true;
        } else if (!positionalOnly && (argument == L"-a" || argument == L"--all")) {
            options.queryAll = true;
        } else if (!positionalOnly && (argument == L"-t" || argument == L"--type")) {
            std::wstring value;
            if (!ReadOptionValue(argc, argv, i, value, L"--type", error)) return false;
            if (!ParseTypeList(value, options.queryTypes)) {
                error = L"host: unsupported or empty record type: " + value;
                return false;
            }
        } else if (!positionalOnly && argument.rfind(L"--type=", 0) == 0) {
            const std::wstring value = argument.substr(7);
            if (!ParseTypeList(value, options.queryTypes)) {
                error = L"host: unsupported or empty record type: " + value;
                return false;
            }
        } else if (!positionalOnly && (argument == L"-s" || argument == L"--server")) {
            if (!ReadOptionValue(argc, argv, i, options.server, argument, error)) return false;
        } else if (!positionalOnly && argument == L"--json") {
            options.format = OutputFormat::Json;
        } else if (!positionalOnly && argument == L"--csv") {
            options.format = OutputFormat::Csv;
        } else if (!positionalOnly && argument == L"--table") {
            options.format = OutputFormat::Table;
        } else if (!positionalOnly && argument == L"--pipe") {
            if (!ReadOptionValue(argc, argv, i, options.pipeCommand, argument, error)) return false;
        } else if (!positionalOnly && !argument.empty() && argument[0] == L'-') {
            error = L"host: unrecognized option: " + argument;
            return false;
        } else if (!argument.empty()) {
            positional.push_back(argument);
        }
    }

    if (positional.empty()) {
        error = L"host: a name or address is required";
        return false;
    }
    if (positional.size() > 2) {
        error = L"host: too many positional arguments";
        return false;
    }
    if (options.queryAll && !options.queryTypes.empty()) {
        error = L"host: --all cannot be combined with --type";
        return false;
    }
    if (positional.size() == 2 && !options.server.empty()) {
        error = L"host: specify the DNS server either positionally or with --server, not both";
        return false;
    }

    options.target = positional[0];
    if (positional.size() == 2) options.server = positional[1];
    return true;
}

void HostOptionsParser::PrintUsage(const wchar_t* programName) {
    std::wcout << L"Usage: " << (programName ? programName : L"host")
               << L" [OPTIONS] NAME [SERVER]\n"
                  L"Resolve DNS names and addresses.\n\n"
                  L"Options:\n"
                  L"  -t, --type TYPE[,TYPE...]  Query A, AAAA, CNAME, MX, NS, PTR, or TXT\n"
                  L"  -a, --all                  Query all supported record types\n"
                  L"  -s, --server IPv4          Use the specified IPv4 DNS server\n"
                  L"      --json | --csv | --table  Select output format\n"
                  L"      --pipe COMMAND         Send output to a command\n"
                  L"  -h, --help                 Display this help\n"
                  L"  -V, --version              Display version information\n\n"
                  L"Examples:\n"
                  L"  host example.com\n"
                  L"  host -t MX example.com 8.8.8.8\n"
                  L"  host --type=A,AAAA example.com --server 8.8.8.8\n";
}

void HostOptionsParser::PrintVersion() {
    std::wcout << L"host 1.1.0\n";
}
