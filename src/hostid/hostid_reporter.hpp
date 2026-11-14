#pragma once

#include "hostid_types.hpp"

class HostidReporter {
public:
    static bool Emit(const HostidOptions& options, unsigned int hostId, std::string& error);
};
