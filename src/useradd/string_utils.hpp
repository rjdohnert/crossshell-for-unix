#pragma once

#include "useradd.hpp"

class StringUtils {
public:
    static bool ToWideUtf8(std::string_view input, std::wstring& output,
                           std::wstring& error);
    static std::wstring Trim(std::wstring_view text);
    static bool ParseGroupList(std::wstring_view text,
                               std::vector<std::wstring>& groups,
                               std::wstring& error);
    static bool ParseExpirationDate(std::wstring_view text, DWORD& expiration,
                                    std::wstring& error);
    static std::wstring SafeText(std::wstring_view text);
    static void SecureClear(std::string& value) noexcept;
    static void SecureClear(std::wstring& value) noexcept;
};
