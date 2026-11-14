#pragma once

#include "model.hpp"

#include <iosfwd>
#include <string>

namespace Getfacl {

bool ParseArguments(int argc, wchar_t* argv[], Options& options,
                    std::wstring& error);
void PrintHelp(std::ostream& output);
void PrintVersion(std::ostream& output);

}  // namespace Getfacl
