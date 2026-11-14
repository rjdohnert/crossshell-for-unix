#pragma once

#include <string>
#include <vector>

namespace getent {

struct Query {
    bool from_stdin = false;
    std::string key;
};

struct Options {
    std::string database;
    std::vector<Query> queries;
    bool show_help = false;
    bool show_version = false;
};

}
