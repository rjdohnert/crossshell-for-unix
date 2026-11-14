#pragma once

#include "iconv_types.hpp"

#include <string>

class IconvCodec {
public:
    static bool ParseEncoding(const std::string& value, IconvEncoding& encoding, std::string& error);
    static bool Decode(const std::string& input, const IconvEncoding& encoding, bool discardInvalid,
                       std::wstring& output, std::string& error);
    static bool Encode(const std::wstring& input, const IconvEncoding& encoding, bool discardInvalid,
                       std::string& output, std::string& error);
    static void PrintEncodings();
};
