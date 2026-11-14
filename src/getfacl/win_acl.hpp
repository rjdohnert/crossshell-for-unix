#pragma once

#include "model.hpp"

#include <string>
#include <string_view>

namespace Getfacl {

bool ToUtf8(std::wstring_view value, std::string& result);
bool ToWide(std::string_view value, std::wstring& result);
std::string FormatWindowsError(DWORD error);

bool InspectAcl(const fs::path& path, bool numericIds, bool followSymlinks,
                FileAclInfo& info, std::string& error);

}  // namespace Getfacl
