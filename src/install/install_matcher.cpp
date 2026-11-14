#include "install_matcher.hpp"

#include <cctype>

bool InstallWildcardMatcher::Match(std::string_view pattern, std::string_view value) {
    if (pattern == "*" || pattern == "*.*") return true;
    size_t patternIndex = 0;
    size_t valueIndex = 0;
    size_t starPattern = std::string_view::npos;
    size_t starValue = 0;
    while (valueIndex < value.size()) {
        if (patternIndex < pattern.size() &&
            (pattern[patternIndex] == '?' ||
             std::tolower(static_cast<unsigned char>(pattern[patternIndex])) ==
                 std::tolower(static_cast<unsigned char>(value[valueIndex])))) {
            ++patternIndex;
            ++valueIndex;
        } else if (patternIndex < pattern.size() && pattern[patternIndex] == '*') {
            starPattern = patternIndex++;
            starValue = valueIndex;
        } else if (starPattern != std::string_view::npos) {
            patternIndex = starPattern + 1;
            valueIndex = ++starValue;
        } else {
            return false;
        }
    }
    while (patternIndex < pattern.size() && pattern[patternIndex] == '*') ++patternIndex;
    return patternIndex == pattern.size();
}
