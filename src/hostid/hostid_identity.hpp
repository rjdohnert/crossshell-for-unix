#pragma once

#include "hostid_types.hpp"

#include <string>

class HostidIdentitySource {
public:
    virtual ~HostidIdentitySource() = default;
    virtual bool ReadMachineGuid(std::wstring& value) const = 0;
    virtual bool ReadComputerName(std::wstring& value) const = 0;
};

class HostidIdentityProvider {
public:
    static bool Compute(HostIdentity& identity, std::wstring& error);
    static bool Compute(const HostidIdentitySource& source, HostIdentity& identity,
                        std::wstring& error);
    static bool HashIdentity(const std::wstring& value, unsigned int& hash, std::wstring& error);
};
