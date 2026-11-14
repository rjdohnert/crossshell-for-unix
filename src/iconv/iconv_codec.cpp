#define NOMINMAX
#include "iconv_codec.hpp"

#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <climits>
#include <cstdint>
#include <iostream>

namespace {

std::string Normalize(const std::string& value) {
    std::string normalized;
    for (unsigned char ch : value) {
        if (ch == '-' || ch == '_' || ch == ' ' || ch == ':') continue;
        normalized.push_back(static_cast<char>(std::tolower(ch)));
    }
    return normalized;
}

bool DecodeUtf8(const std::string& input, std::wstring& output, bool discardInvalid, std::string& error,
                size_t startOffset = 0) {
    size_t i = startOffset;
    while (i < input.size()) {
        const auto first = static_cast<unsigned char>(input[i]);
        uint32_t codePoint = 0;
        size_t length = 0;
        if (first < 0x80) {
            codePoint = first;
            length = 1;
        } else if (first >= 0xC2 && first <= 0xDF) {
            codePoint = first & 0x1F;
            length = 2;
        } else if (first >= 0xE0 && first <= 0xEF) {
            codePoint = first & 0x0F;
            length = 3;
        } else if (first >= 0xF0 && first <= 0xF4) {
            codePoint = first & 0x07;
            length = 4;
        }

        bool valid = length != 0 && i + length <= input.size();
        if (valid) {
            for (size_t j = 1; j < length; ++j) {
                const auto next = static_cast<unsigned char>(input[i + j]);
                if ((next & 0xC0) != 0x80) {
                    valid = false;
                    break;
                }
                codePoint = (codePoint << 6) | (next & 0x3F);
            }
        }
        if (valid) {
            valid = !((length == 3 && first == 0xE0 && static_cast<unsigned char>(input[i + 1]) < 0xA0) ||
                      (length == 3 && first == 0xED && static_cast<unsigned char>(input[i + 1]) >= 0xA0) ||
                      (length == 4 && first == 0xF0 && static_cast<unsigned char>(input[i + 1]) < 0x90) ||
                      (length == 4 && first == 0xF4 && static_cast<unsigned char>(input[i + 1]) >= 0x90) ||
                      codePoint > 0x10FFFF || (codePoint >= 0xD800 && codePoint <= 0xDFFF));
        }

        if (!valid) {
            if (discardInvalid) {
                ++i;
                continue;
            }
            error = "invalid UTF-8 sequence at byte " + std::to_string(i);
            return false;
        }

        if (codePoint <= 0xFFFF) {
            output.push_back(static_cast<wchar_t>(codePoint));
        } else {
            codePoint -= 0x10000;
            output.push_back(static_cast<wchar_t>(0xD800 + (codePoint >> 10)));
            output.push_back(static_cast<wchar_t>(0xDC00 + (codePoint & 0x3FF)));
        }
        i += length;
    }
    return true;
}

bool NextCodePoint(const std::wstring& input, size_t& index, uint32_t& codePoint) {
    const uint32_t first = static_cast<uint16_t>(input[index++]);
    if (first >= 0xD800 && first <= 0xDBFF) {
        if (index >= input.size()) return false;
        const uint32_t second = static_cast<uint16_t>(input[index]);
        if (second < 0xDC00 || second > 0xDFFF) return false;
        ++index;
        codePoint = 0x10000 + ((first - 0xD800) << 10) + (second - 0xDC00);
        return true;
    }
    if (first >= 0xDC00 && first <= 0xDFFF) return false;
    codePoint = first;
    return true;
}

void AppendUtf16(uint32_t codePoint, std::wstring& output) {
    if (codePoint <= 0xFFFF) {
        output.push_back(static_cast<wchar_t>(codePoint));
    } else {
        codePoint -= 0x10000;
        output.push_back(static_cast<wchar_t>(0xD800 + (codePoint >> 10)));
        output.push_back(static_cast<wchar_t>(0xDC00 + (codePoint & 0x3FF)));
    }
}

uint16_t Read16(const std::string& bytes, size_t offset, bool littleEndian) {
    const auto first = static_cast<unsigned char>(bytes[offset]);
    const auto second = static_cast<unsigned char>(bytes[offset + 1]);
    return littleEndian ? static_cast<uint16_t>(first | (second << 8))
                        : static_cast<uint16_t>((first << 8) | second);
}

uint32_t Read32(const std::string& bytes, size_t offset, bool littleEndian) {
    uint32_t value = 0;
    if (littleEndian) {
        for (int i = 3; i >= 0; --i) value = (value << 8) | static_cast<unsigned char>(bytes[offset + i]);
    } else {
        for (int i = 0; i < 4; ++i) value = (value << 8) | static_cast<unsigned char>(bytes[offset + i]);
    }
    return value;
}

void Append16(std::string& output, uint16_t value, bool littleEndian) {
    if (littleEndian) {
        output.push_back(static_cast<char>(value & 0xFF));
        output.push_back(static_cast<char>(value >> 8));
    } else {
        output.push_back(static_cast<char>(value >> 8));
        output.push_back(static_cast<char>(value & 0xFF));
    }
}

void Append32(std::string& output, uint32_t value, bool littleEndian) {
    if (littleEndian) {
        for (int i = 0; i < 4; ++i) output.push_back(static_cast<char>((value >> (i * 8)) & 0xFF));
    } else {
        for (int i = 3; i >= 0; --i) output.push_back(static_cast<char>((value >> (i * 8)) & 0xFF));
    }
}

bool DecodeUtf16(const std::string& input, size_t offset, bool littleEndian, bool discardInvalid,
                 std::wstring& output, std::string& error) {
    if ((input.size() - offset) % 2 != 0 && !discardInvalid) {
        error = "incomplete UTF-16 code unit";
        return false;
    }
    const size_t end = input.size() - ((input.size() - offset) % 2);
    for (size_t i = offset; i < end;) {
        const uint16_t first = Read16(input, i, littleEndian);
        if (first >= 0xD800 && first <= 0xDBFF) {
            if (i + 3 < end) {
                const uint16_t second = Read16(input, i + 2, littleEndian);
                if (second >= 0xDC00 && second <= 0xDFFF) {
                    output.push_back(static_cast<wchar_t>(first));
                    output.push_back(static_cast<wchar_t>(second));
                    i += 4;
                    continue;
                }
            }
            if (!discardInvalid) {
                error = "invalid UTF-16 surrogate pair at byte " + std::to_string(i);
                return false;
            }
            i += 2;
        } else if (first >= 0xDC00 && first <= 0xDFFF) {
            if (!discardInvalid) {
                error = "unexpected UTF-16 low surrogate at byte " + std::to_string(i);
                return false;
            }
            i += 2;
        } else {
            output.push_back(static_cast<wchar_t>(first));
            i += 2;
        }
    }
    return true;
}

bool DecodeUtf32(const std::string& input, size_t offset, bool littleEndian, bool discardInvalid,
                 std::wstring& output, std::string& error) {
    const size_t remainder = (input.size() - offset) % 4;
    if (remainder != 0 && !discardInvalid) {
        error = "incomplete UTF-32 code unit";
        return false;
    }
    const size_t end = input.size() - remainder;
    for (size_t i = offset; i < end; i += 4) {
        const uint32_t codePoint = Read32(input, i, littleEndian);
        if (codePoint > 0x10FFFF || (codePoint >= 0xD800 && codePoint <= 0xDFFF)) {
            if (discardInvalid) continue;
            error = "invalid UTF-32 code point at byte " + std::to_string(i);
            return false;
        }
        AppendUtf16(codePoint, output);
    }
    return true;
}

bool EncodeUtf8(const std::wstring& input, std::string& output, bool discardInvalid, std::string& error) {
    for (size_t i = 0; i < input.size();) {
        uint32_t codePoint = 0;
        if (!NextCodePoint(input, i, codePoint)) {
            if (discardInvalid) {
                if (i < input.size() && static_cast<uint16_t>(input[i]) >= 0xD800 &&
                    static_cast<uint16_t>(input[i]) <= 0xDBFF) ++i;
                continue;
            }
            error = "invalid UTF-16 surrogate in converted text";
            return false;
        }
        if (codePoint < 0x80) {
            output.push_back(static_cast<char>(codePoint));
        } else if (codePoint < 0x800) {
            output.push_back(static_cast<char>(0xC0 | (codePoint >> 6)));
            output.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
        } else if (codePoint < 0x10000) {
            output.push_back(static_cast<char>(0xE0 | (codePoint >> 12)));
            output.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
            output.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
        } else {
            output.push_back(static_cast<char>(0xF0 | (codePoint >> 18)));
            output.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F)));
            output.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
            output.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
        }
    }
    return true;
}

}

bool IconvCodec::ParseEncoding(const std::string& value, IconvEncoding& encoding, std::string& error) {
    std::string base = value;
    size_t modifierOffset = base.find("//");
    if (modifierOffset != std::string::npos) {
        const std::string modifiers = base.substr(modifierOffset + 2);
        base.resize(modifierOffset);
        size_t start = 0;
        while (start <= modifiers.size()) {
            const size_t end = modifiers.find("//", start);
            const std::string modifier = Normalize(modifiers.substr(start, end == std::string::npos ? end : end - start));
            if (modifier == "ignore") encoding.ignoreInvalid = true;
            else if (modifier == "translit") encoding.transliterate = true;
            else {
                error = "unsupported encoding modifier: //" + modifiers.substr(start, end == std::string::npos ? end : end - start);
                return false;
            }
            if (end == std::string::npos) break;
            start = end + 2;
        }
    }

    const std::string normalized = Normalize(base);
    if (normalized.empty()) {
        error = "empty encoding name";
        return false;
    }
    if (normalized == "utf8" || normalized == "utf8bom") {
        encoding.kind = EncodingKind::Utf8;
        encoding.codePage = CP_UTF8;
        encoding.name = normalized == "utf8bom" ? "UTF-8-BOM" : "UTF-8";
        encoding.withBom = normalized == "utf8bom";
    } else if (normalized == "utf16") {
        encoding.kind = EncodingKind::Utf16;
        encoding.name = "UTF-16";
        encoding.withBom = true;
    } else if (normalized == "utf16le") {
        encoding.kind = EncodingKind::Utf16LE;
        encoding.name = "UTF-16LE";
    } else if (normalized == "utf16be") {
        encoding.kind = EncodingKind::Utf16BE;
        encoding.name = "UTF-16BE";
    } else if (normalized == "utf32") {
        encoding.kind = EncodingKind::Utf32;
        encoding.name = "UTF-32";
        encoding.withBom = true;
    } else if (normalized == "utf32le") {
        encoding.kind = EncodingKind::Utf32LE;
        encoding.name = "UTF-32LE";
    } else if (normalized == "utf32be") {
        encoding.kind = EncodingKind::Utf32BE;
        encoding.name = "UTF-32BE";
    } else if (normalized == "ascii" || normalized == "usascii") {
        encoding.kind = EncodingKind::WindowsCodePage;
        encoding.codePage = 20127;
        encoding.name = "ASCII";
    } else if (normalized == "latin1" || normalized == "iso88591") {
        encoding.kind = EncodingKind::WindowsCodePage;
        encoding.codePage = 28591;
        encoding.name = "ISO-8859-1";
    } else if (normalized == "windows1252" || normalized == "cp1252") {
        encoding.kind = EncodingKind::WindowsCodePage;
        encoding.codePage = 1252;
        encoding.name = "Windows-1252";
    } else if (normalized == "utf7") {
        encoding.kind = EncodingKind::WindowsCodePage;
        encoding.codePage = CP_UTF7;
        encoding.name = "UTF-7";
    } else {
        std::string numeric = normalized;
        if (numeric.rfind("cp", 0) == 0) numeric.erase(0, 2);
        unsigned int codePage = 0;
        const auto parsed = std::from_chars(numeric.data(), numeric.data() + numeric.size(), codePage);
        if (numeric.empty() || parsed.ec != std::errc{} || parsed.ptr != numeric.data() + numeric.size() ||
            !IsValidCodePage(codePage)) {
            error = "unsupported encoding: " + base;
            return false;
        }
        encoding.kind = codePage == CP_UTF8 ? EncodingKind::Utf8 : EncodingKind::WindowsCodePage;
        encoding.codePage = codePage;
        encoding.name = codePage == CP_UTF8 ? "UTF-8" : "CP" + std::to_string(codePage);
    }
    return true;
}

bool IconvCodec::Decode(const std::string& input, const IconvEncoding& encoding, bool discardInvalid,
                        std::wstring& output, std::string& error) {
    const bool discard = discardInvalid || encoding.ignoreInvalid;
    if (encoding.kind == EncodingKind::Utf8) {
        size_t offset = 0;
        if (input.size() >= 3 && static_cast<unsigned char>(input[0]) == 0xEF &&
            static_cast<unsigned char>(input[1]) == 0xBB && static_cast<unsigned char>(input[2]) == 0xBF) {
            offset = 3;
        }
        return DecodeUtf8(input, output, discard, error, offset);
    }
    if (encoding.kind == EncodingKind::Utf16 || encoding.kind == EncodingKind::Utf16LE ||
        encoding.kind == EncodingKind::Utf16BE) {
        bool littleEndian = encoding.kind != EncodingKind::Utf16BE;
        size_t offset = 0;
        if (encoding.kind == EncodingKind::Utf16) {
            if (input.size() >= 2 && static_cast<unsigned char>(input[0]) == 0xFE &&
                static_cast<unsigned char>(input[1]) == 0xFF) {
                littleEndian = false;
                offset = 2;
            } else if (input.size() >= 2 && static_cast<unsigned char>(input[0]) == 0xFF &&
                       static_cast<unsigned char>(input[1]) == 0xFE) {
                littleEndian = true;
                offset = 2;
            } else {
                littleEndian = false;
            }
        }
        return DecodeUtf16(input, offset, littleEndian, discard, output, error);
    }
    if (encoding.kind == EncodingKind::Utf32 || encoding.kind == EncodingKind::Utf32LE ||
        encoding.kind == EncodingKind::Utf32BE) {
        bool littleEndian = encoding.kind != EncodingKind::Utf32BE;
        size_t offset = 0;
        if (encoding.kind == EncodingKind::Utf32) {
            if (input.size() >= 4 && static_cast<unsigned char>(input[0]) == 0x00 &&
                static_cast<unsigned char>(input[1]) == 0x00 && static_cast<unsigned char>(input[2]) == 0xFE &&
                static_cast<unsigned char>(input[3]) == 0xFF) {
                littleEndian = false;
                offset = 4;
            } else if (input.size() >= 4 && static_cast<unsigned char>(input[0]) == 0xFF &&
                       static_cast<unsigned char>(input[1]) == 0xFE && input[2] == '\0' && input[3] == '\0') {
                littleEndian = true;
                offset = 4;
            } else {
                littleEndian = false;
            }
        }
        return DecodeUtf32(input, offset, littleEndian, discard, output, error);
    }

    if (input.empty()) return true;
    if (input.size() > static_cast<size_t>(INT_MAX)) {
        error = "input is too large for the Windows conversion API";
        return false;
    }
    const DWORD flags = encoding.codePage == CP_UTF8 || encoding.codePage == 54936 ? MB_ERR_INVALID_CHARS : 0;
    const int required = MultiByteToWideChar(encoding.codePage, flags, input.data(),
                                              static_cast<int>(input.size()), nullptr, 0);
    if (required == 0) {
        error = "input contains an invalid sequence or the encoding is unsupported (Windows error " +
                std::to_string(GetLastError()) + ")";
        return false;
    }
    const size_t previousSize = output.size();
    output.resize(previousSize + static_cast<size_t>(required));
    if (MultiByteToWideChar(encoding.codePage, flags, input.data(), static_cast<int>(input.size()),
                            output.data() + previousSize, required) == 0) {
        output.resize(previousSize);
        error = "failed to convert input (Windows error " + std::to_string(GetLastError()) + ")";
        return false;
    }
    return true;
}

bool IconvCodec::Encode(const std::wstring& input, const IconvEncoding& encoding, bool discardInvalid,
                        std::string& output, std::string& error) {
    const bool discard = discardInvalid || encoding.ignoreInvalid;
    if (encoding.kind == EncodingKind::Utf8) {
        if (encoding.withBom) output.append("\xEF\xBB\xBF", 3);
        return EncodeUtf8(input, output, discard, error);
    }

    if (encoding.kind == EncodingKind::Utf16 || encoding.kind == EncodingKind::Utf16LE ||
        encoding.kind == EncodingKind::Utf16BE || encoding.kind == EncodingKind::Utf32 ||
        encoding.kind == EncodingKind::Utf32LE || encoding.kind == EncodingKind::Utf32BE) {
        const bool utf16 = encoding.kind == EncodingKind::Utf16 || encoding.kind == EncodingKind::Utf16LE ||
                           encoding.kind == EncodingKind::Utf16BE;
        const bool littleEndian = encoding.kind != EncodingKind::Utf16BE && encoding.kind != EncodingKind::Utf32BE;
        if (encoding.withBom) {
            if (utf16) Append16(output, 0xFEFF, littleEndian);
            else Append32(output, 0xFEFF, littleEndian);
        }
        for (size_t i = 0; i < input.size();) {
            uint32_t codePoint = 0;
            if (!NextCodePoint(input, i, codePoint)) {
                if (discard) continue;
                error = "invalid UTF-16 surrogate in converted text";
                return false;
            }
            if (utf16) {
                if (codePoint <= 0xFFFF) {
                    Append16(output, static_cast<uint16_t>(codePoint), littleEndian);
                } else {
                    codePoint -= 0x10000;
                    Append16(output, static_cast<uint16_t>(0xD800 + (codePoint >> 10)), littleEndian);
                    Append16(output, static_cast<uint16_t>(0xDC00 + (codePoint & 0x3FF)), littleEndian);
                }
            } else {
                Append32(output, codePoint, littleEndian);
            }
        }
        return true;
    }

    if (encoding.codePage == CP_UTF7) {
        if (input.size() > static_cast<size_t>(INT_MAX)) {
            error = "input is too large for the Windows conversion API";
            return false;
        }
        const int required = WideCharToMultiByte(CP_UTF7, 0, input.data(), static_cast<int>(input.size()),
                                                  nullptr, 0, nullptr, nullptr);
        if (!required && !input.empty()) {
            error = "failed to encode UTF-7 (Windows error " + std::to_string(GetLastError()) + ")";
            return false;
        }
        const size_t previousSize = output.size();
        output.resize(previousSize + static_cast<size_t>(required));
        if (required && WideCharToMultiByte(CP_UTF7, 0, input.data(), static_cast<int>(input.size()),
                                           output.data() + previousSize, required, nullptr, nullptr) == 0) {
            output.resize(previousSize);
            error = "failed to encode UTF-7 (Windows error " + std::to_string(GetLastError()) + ")";
            return false;
        }
        return true;
    }

    for (size_t i = 0; i < input.size();) {
        const size_t start = i;
        uint32_t codePoint = 0;
        if (!NextCodePoint(input, i, codePoint)) {
            if (discard) continue;
            error = "invalid UTF-16 surrogate in converted text";
            return false;
        }
        const int characterCount = static_cast<int>(i - start);
        char buffer[16]{};
        BOOL usedDefault = FALSE;
        const DWORD flags = encoding.transliterate ? 0 : WC_NO_BEST_FIT_CHARS;
        const int written = WideCharToMultiByte(encoding.codePage, flags, input.data() + start, characterCount,
                                                 buffer, static_cast<int>(sizeof(buffer)), nullptr, &usedDefault);
        if (written == 0 || usedDefault) {
            if (discard) continue;
            error = "character cannot be represented in " + encoding.name;
            return false;
        }
        output.append(buffer, static_cast<size_t>(written));
    }
    return true;
}

void IconvCodec::PrintEncodings() {
    std::cout << "ASCII CP1252 CP65001 UTF-7 UTF-8 UTF-8-BOM UTF-16 UTF-16LE UTF-16BE "
                 "UTF-32 UTF-32LE UTF-32BE ISO-8859-1\n";
}
