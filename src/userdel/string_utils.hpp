#pragma once

#include "userdel.hpp"

class StringUtils {
public:
    static bool ToWideUtf8(std::string_view input, std::wstring& output,
                           std::wstring& error);
    static std::wstring Trim(std::wstring_view text);
    static std::wstring SafeText(std::wstring_view text);
};
