#pragma once

#include "database.hpp"

namespace getent {

class PasswdDatabase final : public Database {
public:
    std::string_view name() const override;
    bool enumerate(std::ostream& out, std::string& error) const override;
    LookupResult lookup(std::string_view key, std::ostream& out, std::string& error) const override;
};

class GroupDatabase final : public Database {
public:
    std::string_view name() const override;
    bool enumerate(std::ostream& out, std::string& error) const override;
    LookupResult lookup(std::string_view key, std::ostream& out, std::string& error) const override;
};

}
