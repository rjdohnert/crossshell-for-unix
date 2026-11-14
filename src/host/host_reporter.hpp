#pragma once

#include "host_types.hpp"

class HostReporter {
public:
    static bool Emit(const HostOptions& options, const std::vector<ResolvedRecord>& records,
                     std::wstring& error);
};
