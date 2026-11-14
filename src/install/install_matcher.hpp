#pragma once

#include <string_view>

class InstallWildcardMatcher {
public:
    static bool Match(std::string_view pattern, std::string_view value);
};
