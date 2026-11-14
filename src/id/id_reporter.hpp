#pragma once

#include "id_types.hpp"

#include <string>

class IdReporter {
public:
    static bool Emit(const IdOptions& options, const UserTokenData& data, std::wstring& error);
};
