#pragma once

#include "inetd_types.hpp"

class InetdServices {
public:
    static void HandleTcp(SOCKET client, const InetdService& service);
    static void HandleUdp(SOCKET listener, const std::string& serviceName);
    static void LaunchTcp(SOCKET client, const InetdService& service);
};
