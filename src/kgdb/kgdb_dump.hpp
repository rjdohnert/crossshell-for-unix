#pragma once

#include <cstddef>
#include <cstdint>
#include <istream>
#include <string>

struct BsdVmcoreInfo {
    uint16_t machine{0};
    std::string architecture;
    size_t programHeaderCount{0};
    size_t loadSegmentCount{0};
    size_t noteSegmentCount{0};
    size_t noteRecordCount{0};
};

bool ParseBsdVmcore(std::istream& input, BsdVmcoreInfo& info, std::string& error);
