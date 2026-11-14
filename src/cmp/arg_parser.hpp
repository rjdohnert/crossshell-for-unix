#pragma once

#include "cmp_types.hpp"

#include <string>

namespace CmpUtil {

class ArgParser {
public:
    static bool parse_size(const std::string& text, uint64_t& value);
    static bool parse(int argc, char* argv[], Options& options);

private:
    static bool parse_skip(const std::string& text, Options& options);
};

}
