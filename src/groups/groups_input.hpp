#pragma once

#include <string>
#include <string_view>

bool ParseUsernameLine(std::string_view line, std::wstring& username,
                       bool& skip, std::wstring& error);
