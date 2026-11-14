#pragma once

#include "database.hpp"

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace getent {

class Registry {
public:
    Registry();
    Database* find(std::string_view name) const;
    std::vector<std::string> names() const;

private:
    void add(std::unique_ptr<Database> database);
    std::map<std::string, std::unique_ptr<Database>> databases_;
};

}
