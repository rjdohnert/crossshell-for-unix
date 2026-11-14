#pragma once

#include "hostmap_types.hpp"

class HostmapReporter {
public:
    static bool Render(const HostmapOptions& options, const HostmapSnapshot& snapshot,
                       std::string& error);
};
