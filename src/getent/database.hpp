#pragma once

#include <iosfwd>
#include <string>
#include <string_view>

namespace getent {

enum class LookupResult {
    found,
    not_found,
    error
};

class Database {
public:
    virtual ~Database() = default;
    virtual std::string_view name() const = 0;
    virtual bool enumerate(std::ostream& out, std::string& error) const = 0;
    virtual LookupResult lookup(
        std::string_view key,
        std::ostream& out,
        std::string& error) const = 0;
};

}
