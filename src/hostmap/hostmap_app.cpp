#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <fcntl.h>
#include <io.h>

#include "hostmap_app.hpp"

#include "hostmap_collector.hpp"
#include "hostmap_options.hpp"
#include "hostmap_reporter.hpp"

#include <iostream>

namespace {

class WinsockScope {
public:
    explicit WinsockScope(bool enabled) : m_initialized(false) {
        if (enabled) {
            WSADATA data = {};
            m_initialized = WSAStartup(MAKEWORD(2, 2), &data) == 0;
        }
    }

    ~WinsockScope() {
        if (m_initialized) WSACleanup();
    }

    bool IsInitialized() const { return m_initialized; }

private:
    bool m_initialized;
};

void ConfigureOutput() {
    _setmode(_fileno(stdout), _O_BINARY);
    const HANDLE handle = GetStdHandle(STD_OUTPUT_HANDLE);
    if (GetFileType(handle) == FILE_TYPE_CHAR) SetConsoleOutputCP(CP_UTF8);
}

}

int HostmapApplication::Run(int argc, char* argv[]) const {
    ConfigureOutput();

    HostmapOptions options;
    std::string error;
    if (!HostmapOptionsParser::Parse(argc, argv, options, error)) {
        std::cerr << error << '\n';
        HostmapOptionsParser::PrintHelp();
        return 1;
    }
    if (options.showHelp) {
        HostmapOptionsParser::PrintHelp();
        return 0;
    }
    if (options.showVersion) {
        HostmapOptionsParser::PrintVersion();
        return 0;
    }

    WinsockScope winsock(options.showNetwork);
    HostmapOptions collectionOptions = options;
    std::vector<std::string> startupErrors;
    if (options.showNetwork && !winsock.IsInitialized()) {
        startupErrors.push_back("hostmap: Winsock initialization failed");
        collectionOptions.showNetwork = false;
    }

    HostmapSnapshot snapshot = HostmapCollector::Collect(collectionOptions);
    snapshot.errors.insert(snapshot.errors.begin(), startupErrors.begin(), startupErrors.end());

    if (!HostmapReporter::Render(options, snapshot, error)) {
        std::cerr << error << '\n';
        return 1;
    }
    for (const auto& collectionError : snapshot.errors) {
        std::cerr << collectionError << '\n';
    }
    return snapshot.errors.empty() ? 0 : 1;
}
