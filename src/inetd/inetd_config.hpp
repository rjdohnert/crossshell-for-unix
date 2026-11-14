#pragma once

#include "inetd_types.hpp"

#include <string>

class InetdConfigParser {
public:
    static bool Parse(const std::string& path, std::vector<InetdService>& services, std::string& error);
};
