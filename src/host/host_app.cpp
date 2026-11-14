#include "host_app.hpp"

#include "host_options.hpp"
#include "host_reporter.hpp"
#include "host_resolver.hpp"

#include <winsock2.h>
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <iostream>

namespace {

class WinsockScope {
public:
    WinsockScope() : m_initialized(WSAStartup(MAKEWORD(2, 2), &m_data) == 0) {}
    ~WinsockScope() {
        if (m_initialized) WSACleanup();
    }
    bool IsInitialized() const { return m_initialized; }

private:
    WSADATA m_data = {};
    bool m_initialized;
};

void ConfigureWideOutput(FILE* stream, DWORD handleId) {
    const HANDLE handle = GetStdHandle(handleId);
    DWORD mode = 0;
    const bool isConsole = GetFileType(handle) == FILE_TYPE_CHAR && GetConsoleMode(handle, &mode);
    _setmode(_fileno(stream), isConsole ? _O_U16TEXT : _O_U8TEXT);
}

void ConfigureStandardStreams() {
    ConfigureWideOutput(stdout, STD_OUTPUT_HANDLE);
    ConfigureWideOutput(stderr, STD_ERROR_HANDLE);
}

}

int HostApplication::Run(int argc, wchar_t* argv[]) const {
    ConfigureStandardStreams();

    HostOptions options;
    std::wstring error;
    if (!HostOptionsParser::Parse(argc, argv, options, error)) {
        std::wcerr << error << L"\n";
        HostOptionsParser::PrintUsage(argc > 0 ? argv[0] : L"host");
        return 1;
    }
    if (options.showHelp) {
        HostOptionsParser::PrintUsage(argc > 0 ? argv[0] : L"host");
        return 0;
    }
    if (options.showVersion) {
        HostOptionsParser::PrintVersion();
        return 0;
    }

    WinsockScope winsock;
    if (!winsock.IsInitialized()) {
        std::wcerr << L"host: Winsock initialization failed\n";
        return 1;
    }

    HostResolver resolver;
    std::vector<ResolvedRecord> records;
    if (!resolver.Resolve(options, records, error)) {
        std::wcerr << error << L"\n";
        return 1;
    }
    if (!HostReporter::Emit(options, records, error)) {
        std::wcerr << error << L"\n";
        return 1;
    }
    return 0;
}
