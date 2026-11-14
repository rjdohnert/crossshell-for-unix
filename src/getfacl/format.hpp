#pragma once

#include "model.hpp"

#include <iosfwd>

namespace Getfacl {

void FormatAcl(std::ostream& output, const FileAclInfo& info,
               const Options& options);

}  // namespace Getfacl
