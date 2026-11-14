#pragma once

#include "id_types.hpp"

class IdIdentity {
public:
    static bool GetCurrentProcessData(UserTokenData& data, std::wstring& error);
    static bool GetUserDataByName(const std::wstring& username, UserTokenData& data, std::wstring& error);
};
