#pragma once

#include "options.hpp"

#include <iosfwd>
#include <string>

namespace getent {

class Registry;

bool parse_arguments(int argc, wchar_t* argv[], Options& options, std::string& error);
void print_help(std::ostream& out, const Registry& registry);
void print_version(std::ostream& out);

}
