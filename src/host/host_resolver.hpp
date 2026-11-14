#pragma once

#include "host_types.hpp"

class HostResolver {
public:
    bool Resolve(const HostOptions& options, std::vector<ResolvedRecord>& records,
                 std::wstring& error) const;
};
