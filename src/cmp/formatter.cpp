#include "formatter.hpp"

#include <iomanip>
#include <sstream>

namespace CmpUtil {

std::string Formatter::byte_representation(uint8_t byte) {
    std::ostringstream output;
    if (byte >= 32 && byte <= 126) {
        output << std::setw(3) << std::oct << static_cast<int>(byte)
               << " " << static_cast<char>(byte);
    } else if (byte == '\b') {
        output << "\\b";
    } else if (byte == '\f') {
        output << "\\f";
    } else if (byte == '\n') {
        output << "\\n";
    } else if (byte == '\r') {
        output << "\\r";
    } else if (byte == '\t') {
        output << "\\t";
    } else if (byte == '\v') {
        output << "\\v";
    } else if (byte < 32) {
        output << "^" << static_cast<char>(byte + '@');
    } else {
        output << std::setw(3) << std::oct << static_cast<int>(byte);
    }
    return output.str();
}

}
