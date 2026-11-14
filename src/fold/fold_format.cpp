#include "fold_format.hpp"

#include <iomanip>
#include <ostream>
#include <stdexcept>
#include <string>

namespace FoldUtility {
namespace {

bool is_continuation(unsigned char byte) {
    return byte >= 0x80 && byte <= 0xBF;
}

std::size_t valid_utf8_length(std::string_view text, std::size_t offset) {
    const auto first = static_cast<unsigned char>(text[offset]);
    std::size_t length = 0;
    if (first >= 0xC2 && first <= 0xDF) {
        length = 2;
    } else if (first >= 0xE0 && first <= 0xEF) {
        length = 3;
    } else if (first >= 0xF0 && first <= 0xF4) {
        length = 4;
    } else {
        return 0;
    }
    if (offset + length > text.size()) {
        return 0;
    }

    for (std::size_t index = 1; index < length; ++index) {
        if (!is_continuation(static_cast<unsigned char>(text[offset + index]))) {
            return 0;
        }
    }

    const auto second = static_cast<unsigned char>(text[offset + 1]);
    if ((first == 0xE0 && second < 0xA0) || (first == 0xED && second >= 0xA0) ||
        (first == 0xF0 && second < 0x90) || (first == 0xF4 && second > 0x8F)) {
        return 0;
    }
    return length;
}

void write_json_string(std::ostream& output, std::string_view text) {
    static constexpr char hex[] = "0123456789abcdef";
    output.put('"');
    for (std::size_t index = 0; index < text.size();) {
        const auto byte = static_cast<unsigned char>(text[index]);
        switch (byte) {
        case '"':
            output << "\\\"";
            ++index;
            break;
        case '\\':
            output << "\\\\";
            ++index;
            break;
        case '\b':
            output << "\\b";
            ++index;
            break;
        case '\f':
            output << "\\f";
            ++index;
            break;
        case '\n':
            output << "\\n";
            ++index;
            break;
        case '\r':
            output << "\\r";
            ++index;
            break;
        case '\t':
            output << "\\t";
            ++index;
            break;
        default:
            if (byte < 0x20) {
                output << "\\u00" << hex[byte >> 4] << hex[byte & 0x0F];
                ++index;
            } else if (byte < 0x80) {
                output.put(static_cast<char>(byte));
                ++index;
            } else {
                const std::size_t length = valid_utf8_length(text, index);
                if (length == 0) {
                    output << "\\u00" << hex[byte >> 4] << hex[byte & 0x0F];
                    ++index;
                } else {
                    output.write(text.data() + index, static_cast<std::streamsize>(length));
                    index += length;
                }
            }
            break;
        }
    }
    output.put('"');
}

}

OutputFormatter::OutputFormatter(std::ostream& output, OutputFormat format)
    : m_output(output), m_format(format) {}

void OutputFormatter::begin() {
    switch (m_format) {
    case OutputFormat::json:
        m_output.put('[');
        break;
    case OutputFormat::csv:
        m_output << "line\n";
        break;
    case OutputFormat::table:
        m_output << "LINE\n----\n";
        break;
    case OutputFormat::raw:
        break;
    }
}

void OutputFormatter::write_line(std::string_view line, bool has_newline) {
    switch (m_format) {
    case OutputFormat::raw:
        m_output.write(line.data(), static_cast<std::streamsize>(line.size()));
        if (has_newline) {
            m_output.put('\n');
        }
        break;
    case OutputFormat::json:
        if (!m_first_json_line) {
            m_output.put(',');
        }
        m_output << "{\"line\":";
        write_json_string(m_output, line);
        m_output.put('}');
        m_first_json_line = false;
        break;
    case OutputFormat::csv:
        m_output.put('"');
        for (char character : line) {
            if (character == '"') {
                m_output.put('"');
            }
            m_output.put(character);
        }
        m_output << "\"\n";
        break;
    case OutputFormat::table:
        m_output.write(line.data(), static_cast<std::streamsize>(line.size()));
        m_output.put('\n');
        break;
    }

    if (!m_output) {
        throw std::runtime_error("failed while writing output");
    }
}

void OutputFormatter::finish() {
    if (m_format == OutputFormat::json) {
        m_output << "]\n";
    }
    if (!m_output) {
        throw std::runtime_error("failed while writing output");
    }
}

}
