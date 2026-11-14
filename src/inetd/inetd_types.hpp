#pragma once

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <Windows.h>

#include <atomic>
#include <memory>
#include <string>
#include <vector>

struct InetdService {
    std::string name;
    std::string socketType;
    std::string protocol;
    std::string waitMode;
    std::string user;
    std::string program;
    std::string handler;
    std::vector<std::string> arguments;
    SOCKET listenSocket = INVALID_SOCKET;
    std::shared_ptr<std::atomic<bool>> busy = std::make_shared<std::atomic<bool>>(false);
};

struct InetdOptions {
    std::string configPath = "inetd.conf";
    bool debug = false;
    bool verbose = false;
    bool checkConfig = false;
    bool showHelp = false;
    bool showVersion = false;
};
