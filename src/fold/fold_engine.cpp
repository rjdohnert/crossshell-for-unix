#include "fold_engine.hpp"

#include <algorithm>
#include <cstdint>
#include <deque>
#include <istream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace FoldUtility {
namespace {

struct Character {
    std::string bytes;
    std::uint32_t value = 0;
    std::size_t width = 0;
    bool blank = false;
};

bool read_byte(std::istream& input, std::deque<unsigned char>& pending,
               unsigned char& value) {
    if (!pending.empty()) {
        value = pending.front();
        pending.pop_front();
        return true;
    }

    char byte = 0;
    if (!input.get(byte)) {
        return false;
    }
    value = static_cast<unsigned char>(byte);
    return true;
}

bool is_continuation(unsigned char byte) {
    return byte >= 0x80 && byte <= 0xBF;
}

bool read_character(std::istream& input, std::deque<unsigned char>& pending,
                    bool count_bytes, Character& character) {
    unsigned char first = 0;
    if (!read_byte(input, pending, first)) {
        return false;
    }

    character.bytes.assign(1, static_cast<char>(first));
    character.value = first;
    character.blank = first == ' ' || first == '\t';
    if (count_bytes || first < 0x80) {
        return true;
    }

    unsigned int continuation_count = 0;
    std::uint32_t codepoint = 0;
    if (first >= 0xC2 && first <= 0xDF) {
        continuation_count = 1;
        codepoint = first & 0x1F;
    } else if (first >= 0xE0 && first <= 0xEF) {
        continuation_count = 2;
        codepoint = first & 0x0F;
    } else if (first >= 0xF0 && first <= 0xF4) {
        continuation_count = 3;
        codepoint = first & 0x07;
    } else {
        return true;
    }

    std::vector<unsigned char> following;
    following.reserve(continuation_count);
    bool valid = true;
    for (unsigned int index = 0; index < continuation_count; ++index) {
        unsigned char byte = 0;
        if (!read_byte(input, pending, byte)) {
            valid = false;
            break;
        }
        following.push_back(byte);
        if (!is_continuation(byte)) {
            valid = false;
            break;
        }
        codepoint = (codepoint << 6) | (byte & 0x3F);
    }

    if (valid) {
        valid = !(continuation_count == 2 &&
                  ((first == 0xE0 && following[0] < 0xA0) ||
                   (first == 0xED && following[0] >= 0xA0))) &&
                !(continuation_count == 3 &&
                  ((first == 0xF0 && following[0] < 0x90) ||
                   (first == 0xF4 && following[0] > 0x8F)));
    }

    if (!valid) {
        for (auto iterator = following.rbegin(); iterator != following.rend(); ++iterator) {
            pending.push_front(*iterator);
        }
        return true;
    }

    character.value = codepoint;
    for (unsigned char byte : following) {
        character.bytes.push_back(static_cast<char>(byte));
    }
    return true;
}

bool in_range(std::uint32_t value, std::uint32_t first, std::uint32_t last) {
    return value >= first && value <= last;
}

bool is_zero_width(std::uint32_t value) {
    return in_range(value, 0x0300, 0x036F) || in_range(value, 0x0483, 0x0489) ||
           in_range(value, 0x0591, 0x05BD) || value == 0x05BF ||
           in_range(value, 0x05C1, 0x05C2) || in_range(value, 0x0610, 0x061A) ||
           in_range(value, 0x064B, 0x065F) || value == 0x0670 ||
           in_range(value, 0x06D6, 0x06ED) || value == 0x0711 ||
           in_range(value, 0x0730, 0x074A) || in_range(value, 0x07A6, 0x07B0) ||
           in_range(value, 0x07EB, 0x07F3) || in_range(value, 0x0816, 0x082D) ||
           in_range(value, 0x0859, 0x085B) || in_range(value, 0x08D3, 0x0902) ||
           in_range(value, 0x093A, 0x093C) || in_range(value, 0x0941, 0x0948) ||
           value == 0x094D || in_range(value, 0x0951, 0x0957) ||
           in_range(value, 0x0962, 0x0963) || value == 0x0981 || value == 0x09BC ||
           in_range(value, 0x09C1, 0x09C4) || value == 0x09CD ||
           in_range(value, 0x0A01, 0x0A02) || value == 0x0A3C ||
           in_range(value, 0x0A41, 0x0A42) || in_range(value, 0x0A47, 0x0A48) ||
           in_range(value, 0x0A4B, 0x0A4D) || in_range(value, 0x0ABC, 0x0ACD) ||
           in_range(value, 0x0B3C, 0x0B4D) || in_range(value, 0x0C3E, 0x0C56) ||
           in_range(value, 0x0D41, 0x0D4D) || in_range(value, 0x0E31, 0x0E4E) ||
           in_range(value, 0x0F18, 0x0FBC) || in_range(value, 0x102D, 0x103E) ||
           in_range(value, 0x1160, 0x11FF) || in_range(value, 0x135D, 0x135F) ||
           in_range(value, 0x1712, 0x1734) ||
           in_range(value, 0x17B4, 0x17D3) || in_range(value, 0x180B, 0x180F) ||
           in_range(value, 0x1AB0, 0x1AFF) || in_range(value, 0x1DC0, 0x1DFF) ||
           in_range(value, 0x200B, 0x200F) || in_range(value, 0x202A, 0x202E) ||
           in_range(value, 0x2060, 0x206F) || in_range(value, 0x20D0, 0x20FF) ||
           in_range(value, 0xFE00, 0xFE0F) ||
           in_range(value, 0xFE20, 0xFE2F) || value == 0xFEFF ||
           in_range(value, 0xE0100, 0xE01EF);
}

bool is_wide(std::uint32_t value) {
    return in_range(value, 0x1100, 0x115F) || value == 0x2329 || value == 0x232A ||
           in_range(value, 0x2E80, 0xA4CF) || in_range(value, 0xAC00, 0xD7A3) ||
           in_range(value, 0xF900, 0xFAFF) || in_range(value, 0xFE10, 0xFE19) ||
           in_range(value, 0xFE30, 0xFE6F) || in_range(value, 0xFF00, 0xFF60) ||
           in_range(value, 0xFFE0, 0xFFE6) || in_range(value, 0x1F300, 0x1FAFF) ||
           in_range(value, 0x20000, 0x3FFFD);
}

std::size_t display_width(std::uint32_t value) {
    if (is_zero_width(value)) {
        return 0;
    }
    return is_wide(value) ? 2 : 1;
}

std::size_t advance_column(std::size_t column, const Character& character,
                          const Options& options) {
    if (options.count_bytes) {
        return column + 1;
    }
    if (character.value == '\t') {
        const std::size_t remainder = column % 8;
        const std::size_t distance = 8 - remainder;
        return column > std::numeric_limits<std::size_t>::max() - distance
                   ? std::numeric_limits<std::size_t>::max()
                   : column + distance;
    }
    if (character.value == '\b') {
        return column == 0 ? 0 : column - 1;
    }
    if (character.value == '\r') {
        return 0;
    }
    const std::size_t width = display_width(character.value);
    return column > std::numeric_limits<std::size_t>::max() - width
               ? std::numeric_limits<std::size_t>::max()
               : column + width;
}

std::size_t recalculate(std::vector<Character>& line, const Options& options,
                        std::optional<std::size_t>& last_blank) {
    std::size_t column = 0;
    last_blank.reset();
    for (std::size_t index = 0; index < line.size(); ++index) {
        if (options.count_bytes) {
            line[index].width = 1;
        } else if (line[index].value == '\t') {
            const std::size_t next = advance_column(column, line[index], options);
            line[index].width = next - column;
        } else if (line[index].value == '\b' || line[index].value == '\r') {
            line[index].width = 0;
        } else {
            line[index].width = display_width(line[index].value);
        }
        column = advance_column(column, line[index], options);
        if (line[index].blank) {
            last_blank = index;
        }
    }
    return column;
}

void emit_line(const std::vector<Character>& line, bool newline,
               const FoldedLineHandler& handler) {
    std::string bytes;
    std::size_t size = 0;
    for (const Character& character : line) {
        size += character.bytes.size();
    }
    bytes.reserve(size);
    for (const Character& character : line) {
        bytes += character.bytes;
    }
    handler(bytes, newline);
}

}

void FoldEngine::process(std::istream& input, const Options& options,
                         const FoldedLineHandler& on_line) {
    std::deque<unsigned char> pending;
    std::vector<Character> line;
    std::optional<std::size_t> last_blank;
    std::size_t column = 0;
    Character character;

    while (read_character(input, pending, options.count_bytes, character)) {
        if (character.value == '\n') {
            emit_line(line, true, on_line);
            line.clear();
            last_blank.reset();
            column = 0;
            continue;
        }

        character.width = options.count_bytes
                              ? 1
                              : (character.value == '\t'
                                     ? advance_column(column, character, options) - column
                                     : ((character.value == '\b' || character.value == '\r')
                                            ? 0
                                            : display_width(character.value)));

        const bool exceeds_width =
            character.width > options.width ||
            column > options.width - std::min(character.width, options.width);
        if (!line.empty() && exceeds_width) {
            if (options.break_at_spaces && last_blank.has_value()) {
                const std::size_t split = *last_blank + 1;
                std::vector<Character> prefix(line.begin(), line.begin() + split);
                emit_line(prefix, true, on_line);
                line.erase(line.begin(), line.begin() + split);
                column = recalculate(line, options, last_blank);
            } else {
                emit_line(line, true, on_line);
                line.clear();
                last_blank.reset();
                column = 0;
            }

            character.width = options.count_bytes
                                  ? 1
                                  : (character.value == '\t'
                                         ? advance_column(column, character, options) - column
                                         : ((character.value == '\b' || character.value == '\r')
                                                ? 0
                                                : display_width(character.value)));
        }

        column = advance_column(column, character, options);
        line.push_back(std::move(character));
        if (line.back().blank) {
            last_blank = line.size() - 1;
        }
    }

    if (input.bad()) {
        throw std::runtime_error("failed while reading input");
    }
    if (!line.empty()) {
        emit_line(line, false, on_line);
    }
}

}
