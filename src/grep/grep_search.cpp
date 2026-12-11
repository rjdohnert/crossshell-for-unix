#include "grep.hpp"

namespace {

size_t CharacterWidth(const std::wstring& text, size_t offset) {
    if (offset >= text.size()) return 0;
#ifdef _WIN32
    if (static_cast<unsigned>(text[offset]) >= 0xD800 &&
        static_cast<unsigned>(text[offset]) <= 0xDBFF &&
        offset + 1 < text.size() &&
        static_cast<unsigned>(text[offset + 1]) >= 0xDC00 &&
        static_cast<unsigned>(text[offset + 1]) <= 0xDFFF) return 2;
#endif
    return 1;
}

bool IsWordCharacter(const std::wstring& text, size_t start) {
    if (start >= text.size()) return false;
#ifdef _WIN32
    const size_t width = CharacterWidth(text, start);
    WORD type1 = 0;
    WORD type3 = 0;
    GetStringTypeExW(LOCALE_NAME_USER_DEFAULT, CT_CTYPE1, text.data() + start,
                     static_cast<int>(width), &type1);
    GetStringTypeExW(LOCALE_NAME_USER_DEFAULT, CT_CTYPE3, text.data() + start,
                     static_cast<int>(width), &type3);
    return text[start] == L'_' || (type1 & (C1_ALPHA | C1_DIGIT)) != 0 ||
           (type3 & (C3_NONSPACING | C3_DIACRITIC | C3_VOWELMARK |
                     C3_KATAKANA | C3_HIRAGANA | C3_IDEOGRAPH)) != 0;
#else
    return text[start] == L'_' || std::iswalnum(text[start]) != 0;
#endif
}

bool HasWordBoundaries(const std::wstring& text, size_t start, size_t length) {
    size_t previous = start;
    if (previous > 0) {
        --previous;
#ifdef _WIN32
        if (previous > 0 &&
            static_cast<unsigned>(text[previous]) >= 0xDC00 &&
            static_cast<unsigned>(text[previous]) <= 0xDFFF) --previous;
#endif
    }
    const size_t end = start + length;
    const bool left = start == 0 || !IsWordCharacter(text, previous);
    const bool right = end >= text.size() || !IsWordCharacter(text, end);
    return left && right;
}

bool FixedCharacterMatches(const std::wstring& text, size_t text_start,
                           const std::wstring& pattern, size_t pattern_start,
                           size_t& text_width, size_t& pattern_width,
                           bool ignore_case) {
    text_width = CharacterWidth(text, text_start);
    pattern_width = CharacterWidth(pattern, pattern_start);
    if (text_width == 0 || pattern_width == 0) return false;
    if (text_width != pattern_width) return false;
    if (!ignore_case) {
        return std::equal(text.cbegin() + static_cast<std::ptrdiff_t>(text_start),
                          text.cbegin() + static_cast<std::ptrdiff_t>(text_start + text_width),
                          pattern.cbegin() + static_cast<std::ptrdiff_t>(pattern_start));
    }
#ifdef _WIN32
    return CompareStringOrdinal(text.data() + text_start,
                                static_cast<int>(text_width),
                                pattern.data() + pattern_start,
                                static_cast<int>(pattern_width), TRUE) == CSTR_EQUAL;
#else
    for (size_t i = 0; i < text_width; ++i) {
        if (std::towlower(text[text_start + i]) !=
            std::towlower(pattern[pattern_start + i])) return false;
    }
    return true;
#endif
}

bool FixedStringMatches(const std::wstring& text, size_t start,
                        const std::wstring& pattern, bool ignore_case,
                        size_t* consumed = nullptr) {
    size_t target_offset = start;
    size_t pattern_offset = 0;
    while (pattern_offset < pattern.size()) {
        size_t target_width = 0;
        size_t pattern_width = 0;
        if (!FixedCharacterMatches(text, target_offset, pattern, pattern_offset,
                                   target_width, pattern_width, ignore_case)) return false;
        target_offset += target_width;
        pattern_offset += pattern_width;
    }
    if (consumed) *consumed = target_offset - start;
    return true;
}

size_t FindFixedString(const std::wstring& text, const std::wstring& pattern,
                       size_t start, bool ignore_case, size_t* consumed = nullptr) {
    if (pattern.empty()) return start <= text.size() ? start : std::string::npos;
    while (start < text.size()) {
        if (FixedStringMatches(text, start, pattern, ignore_case, consumed)) return start;
        start += CharacterWidth(text, start);
    }
    return std::string::npos;
}

size_t ByteOffset(const GrepSafe::DecodedUtf8& decoded, size_t wide_offset) {
    if (decoded.byte_offsets.empty()) return 0;
    return decoded.byte_offsets[(std::min)(wide_offset,
                                           decoded.byte_offsets.size() - 1)];
}

} // namespace

GrepEngine::GrepEngine(GrepOptions options) : opts(std::move(options)) {
    if (!opts.where_expr.empty() && !object_evaluator.valid_expression(opts.where_expr)) {
        compile_error = "grep: invalid predicate expression '" + opts.where_expr + "'";
        return;
    }
    if (opts.fixed_strings) return;
    std::regex_constants::syntax_option_type flags =
        std::regex_constants::ECMAScript;
    if (opts.ignore_case) flags |= std::regex_constants::icase;
    for (size_t i = 0; i < opts.patterns.size(); ++i) {
        std::string error;
        if (opts.perl_regexp) {
            GrepPerlRegex compiled;
            if (!compiled.Compile(opts.patterns[i], opts.ignore_case, &error)) {
                compile_error = "grep: invalid Perl regular expression '" +
                                opts.patterns[i] + "'";
                if (!error.empty()) compile_error += ": " + error;
                return;
            }
            compiled_perl_regexes.push_back(std::move(compiled));
            continue;
        }
        std::wregex compiled;
        const std::string translated =
            GrepSafe::TranslatePosixRegex(opts.patterns[i], opts.extended_regex);
        if (!GrepSafe::CompileRegex(translated, compiled, flags, &error)) {
            compile_error = "grep: invalid regular expression '" + opts.patterns[i] + "'";
            if (!error.empty()) compile_error += ": " + error;
            return;
        }
        compiled_regexes.push_back(std::move(compiled));
    }
}

bool GrepEngine::valid() const {
    return compile_error.empty();
}

const std::string& GrepEngine::error() const {
    return compile_error;
}

MatchResult GrepEngine::evaluate_line(const std::string& line) {
    MatchResult result;
    Value parsed_object;
    bool is_json = false;
    if (!opts.text_only) {
        std::string trimmed = line;
        trimmed.erase(trimmed.begin(), std::find_if(trimmed.begin(), trimmed.end(),
            [](unsigned char ch) { return !std::isspace(ch); }));
        if (!trimmed.empty() && (trimmed.front() == '{' || trimmed.front() == '[')) {
            MiniJsonParser parser(trimmed);
            parsed_object = parser.parse_value();
            is_json = parsed_object.type == Value::OBJECT || parsed_object.type == Value::ARRAY;
        }
    }
    if (opts.json_mode && !is_json) return result;

    std::string target = line;
    if (!opts.key_path.empty() && is_json) {
        target = object_evaluator.resolve_path(parsed_object, opts.key_path).to_string();
    }
    if (!opts.where_expr.empty()) {
        if (!object_evaluator.eval_expression(opts.where_expr, parsed_object, line, opts.ignore_case)) {
            result.matched = opts.invert_match;
            result.text_to_display = line;
            return result;
        }
        if (opts.patterns.empty()) {
            result.matched = !opts.invert_match;
            result.text_to_display = opts.only_matching
                ? (!opts.key_path.empty() ? target : line)
                : resolve_output_text(parsed_object, line);
            return result;
        }
    }

    const GrepSafe::DecodedUtf8 decoded_target = GrepSafe::DecodeUtf8(target);
    const std::wstring& wide_target = decoded_target.text;

    bool found = false;
    if (opts.patterns.empty()) {
        found = true;
    } else {
        for (size_t pattern_index = 0; pattern_index < opts.patterns.size(); ++pattern_index) {
            const std::string& pattern = opts.patterns[pattern_index];
            if (opts.fixed_strings) {
                const std::wstring wide_pattern =
                    GrepSafe::DecodeUtf8(pattern).text;
                if (opts.line_regexp) {
                    size_t consumed = 0;
                    if (FixedStringMatches(wide_target, 0, wide_pattern,
                                           opts.ignore_case, &consumed) &&
                        consumed == wide_target.size()) {
                        found = true;
                        if (!wide_pattern.empty()) {
                            result.match_spans.push_back(
                                {0, ByteOffset(decoded_target, consumed)});
                        }
                    }
                    continue;
                }
                size_t start = 0;
                while (start <= wide_target.size()) {
                    size_t consumed = 0;
                    const size_t match = FindFixedString(
                        wide_target, wide_pattern, start, opts.ignore_case, &consumed);
                    if (match == std::string::npos) break;
                    if ((!opts.word_regexp ||
                         HasWordBoundaries(wide_target, match, consumed))) {
                        found = true;
                        if (!wide_pattern.empty()) {
                            const size_t byte_start =
                                ByteOffset(decoded_target, match);
                            result.match_spans.push_back(
                                {byte_start,
                                 ByteOffset(decoded_target, match + consumed) -
                                     byte_start});
                        }
                    }
                    start = match + (wide_pattern.empty()
                                         ? 1
                                         : (std::max)(size_t{1}, consumed));
                }
                continue;
            }

            if (opts.line_regexp) {
                size_t length = 0;
                if ((opts.perl_regexp &&
                     compiled_perl_regexes[pattern_index].FullMatch(
                         wide_target, length)) ||
                    (!opts.perl_regexp &&
                     std::regex_match(wide_target, compiled_regexes[pattern_index]))) {
                    found = true;
                    if (!opts.perl_regexp) length = wide_target.size();
                    if (length > 0) {
                        result.match_spans.push_back(
                            {0, ByteOffset(decoded_target, length)});
                    }
                }
                continue;
            }

            size_t search_start = 0;
            while (search_start <= wide_target.size()) {
                size_t index = 0;
                size_t length = 0;
                bool matched = false;
                if (opts.perl_regexp) {
                    matched = compiled_perl_regexes[pattern_index].Match(
                        wide_target, search_start, index, length);
                } else {
                    std::wsmatch match;
                    matched = std::regex_search(
                        wide_target.cbegin() +
                            static_cast<std::ptrdiff_t>(search_start),
                        wide_target.cend(), match, compiled_regexes[pattern_index]);
                    if (matched) {
                        index = static_cast<size_t>(
                            std::distance(wide_target.cbegin(), match[0].first));
                        length = static_cast<size_t>(match.length());
                    }
                }
                if (!matched) break;
                if (!opts.word_regexp ||
                    HasWordBoundaries(wide_target, index, length)) {
                    found = true;
                    if (length > 0) {
                        const size_t byte_start =
                            ByteOffset(decoded_target, index);
                        result.match_spans.push_back(
                            {byte_start,
                             ByteOffset(decoded_target, index + length) -
                                 byte_start});
                    }
                }
                if (length == 0) {
                    if (index == wide_target.size()) break;
                    search_start = index + CharacterWidth(wide_target, index);
                } else {
                    search_start = index + length;
                }
            }
        }
    }

    result.matched = opts.invert_match ? !found : found;
    if (opts.invert_match) result.match_spans.clear();
    result.text_to_display = resolve_output_text(parsed_object, line);
    return result;
}

std::string GrepEngine::resolve_output_text(const Value& object, const std::string& raw) {
    if (!opts.extract_path.empty() && (object.type == Value::OBJECT || object.type == Value::ARRAY)) {
        return object_evaluator.resolve_path(object, opts.extract_path).to_string();
    }
    return raw;
}
