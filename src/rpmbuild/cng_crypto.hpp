#pragma once

#include "rpmbuild.hpp"

class CngCrypto {
public:
    static bool calculateFileSha256(const fs::path& filePath, std::string& digest, std::string& error);

    static bool calculateMemorySha256(const char* data, size_t len, std::string& digest, std::string& error);
};
