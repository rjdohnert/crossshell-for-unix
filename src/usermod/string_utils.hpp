#pragma once

#include "usermod.hpp"

class StringUtils {
public:
    static bool ToWide(std::string_view text, std::wstring& result,
                       std::string& error);

    static bool ToUtf8(std::wstring_view text, std::string& result,
                       std::string& error);

    static std::string Trim(std::string_view text);

    static std::vector<std::string> Split(std::string_view text,
                                          char delimiter);
};
