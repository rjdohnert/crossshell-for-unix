#pragma once

#include "groups_types.hpp"

#include <string>

bool GetCurrentUsername(std::wstring& username, unsigned long& errorCode);
GroupQueryResult QueryUserGroups(const std::wstring& username, bool fetchSids);
std::wstring GroupQueryErrorMessage(unsigned long errorCode);
