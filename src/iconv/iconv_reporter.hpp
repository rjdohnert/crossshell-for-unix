#pragma once

#include "iconv_types.hpp"

#include <string>

class IconvReporter {
public:
    static std::string Format(const std::string& data, const std::string& encoding, IconvFormat format);
    static bool Write(const std::string& data, const IconvOptions& options, std::string& error);
};
