#include "inetd_app.hpp"

#include "inetd_config.hpp"
#include "inetd_logger.hpp"
#include "inetd_server.hpp"

#include <fcntl.h>
#include <io.h>
#include <iostream>

namespace {

std::atomic<bool> running{true};

BOOL WINAPI ConsoleHandler(DWORD event) {
    if (event == CTRL_C_EVENT || event == CTRL_CLOSE_EVENT || event == CTRL_BREAK_EVENT ||
        event == CTRL_SHUTDOWN_EVENT) {
        running.store(false);
        return TRUE;
    }
    return FALSE;
}

bool ParseOptions(int argc, char* argv[], InetdOptions& options, std::string& error) {
    bool configSpecified = false;
    bool positionalOnly = false;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i] ? argv[i] : "";
        if (!positionalOnly && argument == "--") {
            positionalOnly = true;
            continue;
        }
        if (positionalOnly) {
            if (configSpecified) {
                error = "inetd: configuration file specified more than once";
                return false;
            }
            options.configPath = argument;
            configSpecified = true;
            continue;
        }
        if (argument == "-h" || argument == "--help" || argument == "/?") {
            options.showHelp = true;
            return true;
        }
        if (argument == "-V" || argument == "--version") {
            options.showVersion = true;
            return true;
        }
        if (argument == "-d" || argument == "--debug") {
            options.debug = true;
            options.verbose = true;
            continue;
        }
        if (argument == "-v" || argument == "--verbose") {
            options.verbose = true;
            continue;
        }
        if (argument == "--check-config") {
            options.checkConfig = true;
            continue;
        }
        if (argument == "-c" || argument == "--config") {
            if (i + 1 >= argc || !argv[i + 1] || !argv[i + 1][0]) {
                error = "inetd: option requires a file: " + argument;
                return false;
            }
            if (configSpecified) {
                error = "inetd: configuration file specified more than once";
                return false;
            }
            options.configPath = argv[++i];
            configSpecified = true;
            continue;
        }
        if (argument.rfind("--config=", 0) == 0) {
            if (argument.size() == 9) {
                error = "inetd: --config requires a file";
                return false;
            }
            if (configSpecified) {
                error = "inetd: configuration file specified more than once";
                return false;
            }
            options.configPath = argument.substr(9);
            configSpecified = true;
            continue;
        }
        if (argument.size() > 2 && argument.rfind("-c", 0) == 0) {
            if (configSpecified) {
                error = "inetd: configuration file specified more than once";
                return false;
            }
            options.configPath = argument.substr(2);
            configSpecified = true;
            continue;
        }
        if (!argument.empty() && argument[0] == '-') {
            error = "inetd: unknown option: " + argument;
            return false;
        }
        if (configSpecified) {
            error = "inetd: configuration file specified more than once";
            return false;
        }
        options.configPath = argument;
        configSpecified = true;
    }
    return true;
}

void PrintHelp() {
    std::cout << R"(Usage: inetd [OPTIONS] [CONFIG_FILE]
Listen on configured TCP and UDP ports and dispatch built-in or external TCP services.

  -c, --config FILE  Select configuration file.
  -d, --debug        Enable debug and verbose logging.
  -v, --verbose      Enable informational logging.
      --check-config Validate the configuration without binding sockets.
  -h, --help         Display this help.
  -V, --version      Display version information.
)";
}

}

int InetdApp::Run(int argc, char* argv[]) {
    if (_setmode(_fileno(stdout), _O_BINARY) == -1) {
        std::cerr << "inetd: failed to configure standard output\n";
        return 1;
    }
    InetdOptions options;
    std::string error;
    if (!ParseOptions(argc, argv, options, error)) {
        std::cerr << error << '\n';
        return 2;
    }
    if (options.showHelp) {
        PrintHelp();
        return 0;
    }
    if (options.showVersion) {
        std::cout << "inetd 2.0.0\n";
        return 0;
    }
    InetdLogger::Instance().Configure(options.debug, options.verbose);

    WSADATA data{};
    const int startupStatus = WSAStartup(MAKEWORD(2, 2), &data);
    if (startupStatus != 0) {
        std::cerr << "inetd: WSAStartup failed with status " << startupStatus << '\n';
        return 1;
    }

    std::vector<InetdService> services;
    if (!InetdConfigParser::Parse(options.configPath, services, error)) {
        std::cerr << "inetd: " << error << '\n';
        WSACleanup();
        return 1;
    }
    for (const auto& service : services) {
        InetdLogger::Instance().Log(InetdLogLevel::Debug, "registered service '" + service.name +
                                    "' (" + service.protocol + ") -> " + service.program);
        if (service.user != "-") {
            InetdLogger::Instance().Log(InetdLogLevel::Warning,
                                        "inetd.conf user field is not applied on Windows; service '" +
                                        service.name + "' runs as the inetd process account");
        }
    }
    if (options.checkConfig) {
        std::cout << "inetd: configuration is valid (" << services.size() << " services)\n";
        WSACleanup();
        return 0;
    }

    if (!InetdServer::SetupSockets(services)) {
        for (auto& service : services) {
            if (service.listenSocket != INVALID_SOCKET) closesocket(service.listenSocket);
        }
        WSACleanup();
        return 1;
    }
    running.store(true);
    if (!SetConsoleCtrlHandler(ConsoleHandler, TRUE)) {
        InetdLogger::Instance().Log(InetdLogLevel::Error, "could not install console shutdown handler");
        for (auto& service : services) {
            if (service.listenSocket != INVALID_SOCKET) closesocket(service.listenSocket);
        }
        WSACleanup();
        return 1;
    }
    InetdLogger::Instance().Log(InetdLogLevel::Info, "inetd is ready");
    const int result = InetdServer::Run(services, running);
    SetConsoleCtrlHandler(ConsoleHandler, FALSE);
    WSACleanup();
    return result;
}
