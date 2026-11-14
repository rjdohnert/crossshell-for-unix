#pragma once

#include "database.hpp"

namespace getent {

class HostsDatabase final : public Database {
public:
    std::string_view name() const override;
    bool enumerate(std::ostream& out, std::string& error) const override;
    LookupResult lookup(std::string_view key, std::ostream& out, std::string& error) const override;
};

class ServicesDatabase final : public Database {
public:
    std::string_view name() const override;
    bool enumerate(std::ostream& out, std::string& error) const override;
    LookupResult lookup(std::string_view key, std::ostream& out, std::string& error) const override;
};

class ProtocolsDatabase final : public Database {
public:
    std::string_view name() const override;
    bool enumerate(std::ostream& out, std::string& error) const override;
    LookupResult lookup(std::string_view key, std::ostream& out, std::string& error) const override;
};

class NetworksDatabase final : public Database {
public:
    std::string_view name() const override;
    bool enumerate(std::ostream& out, std::string& error) const override;
    LookupResult lookup(std::string_view key, std::ostream& out, std::string& error) const override;
};

}
