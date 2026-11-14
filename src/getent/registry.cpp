#include "registry.hpp"

#include "accounts.hpp"
#include "netdb.hpp"
#include "util.hpp"

#include <stdexcept>
#include <utility>

namespace getent {

Registry::Registry() {
    add(std::make_unique<PasswdDatabase>());
    add(std::make_unique<GroupDatabase>());
    add(std::make_unique<HostsDatabase>());
    add(std::make_unique<ServicesDatabase>());
    add(std::make_unique<ProtocolsDatabase>());
    add(std::make_unique<NetworksDatabase>());
}

void Registry::add(std::unique_ptr<Database> database) {
    if (database == nullptr) {
        throw std::invalid_argument("cannot register an empty database handler");
    }
    const std::string key = lower_ascii(database->name());
    if (!databases_.emplace(key, std::move(database)).second) {
        throw std::logic_error("duplicate database handler");
    }
}

Database* Registry::find(std::string_view name) const {
    const auto entry = databases_.find(lower_ascii(name));
    return entry == databases_.end() ? nullptr : entry->second.get();
}

std::vector<std::string> Registry::names() const {
    std::vector<std::string> result;
    result.reserve(databases_.size());
    for (const auto& entry : databases_) {
        result.push_back(entry.first);
    }
    return result;
}

}
