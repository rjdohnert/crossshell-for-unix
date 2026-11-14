#pragma once

#include "last_types.hpp"

#include <string>
#include <vector>

bool QueryChannel(const std::wstring& channelOrFile, const wchar_t* xpathQuery,
    bool isFile, std::vector<EventRecord>& records);
