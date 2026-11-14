#pragma once

#include "inetd_types.hpp"

#include <atomic>
#include <string>
#include <vector>

class InetdServer {
public:
    static bool SetupSockets(std::vector<InetdService>& services);
    static int Run(std::vector<InetdService>& services, std::atomic<bool>& running);
};
