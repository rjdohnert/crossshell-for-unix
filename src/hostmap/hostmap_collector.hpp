#pragma once

#include "hostmap_types.hpp"

class HostmapCollector {
public:
    static HostmapSnapshot Collect(const HostmapOptions& options);
};
