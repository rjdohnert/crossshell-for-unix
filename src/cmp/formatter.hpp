#pragma once

#include <cstdint>
#include <string>

namespace CmpUtil {

class Formatter {
public:
    static std::string byte_representation(uint8_t byte);
};

}
