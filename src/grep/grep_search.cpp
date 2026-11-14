#include "grep.hpp"

namespace {

bool IsWordCharacter(char ch) {
    const unsigned char value = static_cast<unsigned char>(ch);
    return std::isalnum(value) != 0 || ch == '_';
}

bool HasWordBoundaries(const std::string& text, size_t start, size_t length) {
    const bool left = start == 0 || !IsWordCharacter(text[start - 1]);
    const size_t end = start + length;
    const bool right = end >= text.size() || !IsWordCharacter(text[end]);
    return left && right;
}

bool FixedCharacterMatches(char lhs, char rhs, bool ignore_case) {
    if (!ignore_case) return lhs == rhs;
    return std::tolower(static_cast<unsigned char>(lhs)) ==
           std::tolower(static_cast<unsigned char>(rhs));
}

bool FixedStringMatches(const std::string& text, size_t start, const std::string& pattern,
                        bool ignore_case) {
    if (start + pattern.size() > text.size()) return false;
    for (size_t i = 0; i < pattern.size(); ++i) {
        if (!FixedCharacterMatches(text[start + i], pattern[i], ignore_case)) return false;
    }
    return true;
}

size_t FindFixedString(const std::string& text, const std::string& pattern, size_t start,
                       bool ignore_case) {
    if (pattern.empty()) return start <= text.size() ? start : std::string::npos;
    while (start + pattern.size() <= text.size()) {
        if (FixedStringMatches(text, start, pattern, ignore_case)) return start;
        ++start;
    }
    return std::string::npos;
}

} // namespace

GrepEngine::GrepEngine(GrepOptions options) : opts(std::move(options)) {
    if (opts.fixed_strings) return;
    std::regex::flag_type flags = opts.extended_regex ? std::regex::extended : std::regex::basic;
    if (opts.ignore_case) flags |= std::regex::icase;
    for (size_t i = 0; i < opts.patterns.size(); ++i) {
        std::regex compiled;
        std::string error;
        if (!GrepSafe::CompileRegex(opts.patterns[i], compiled, flags, &error)) {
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

    if (!opts.where_expr.empty()) {
        if (!object_evaluator.eval_expression(opts.where_expr, parsed_object, line, opts.ignore_case)) {
            result.matched = opts.invert_match;
            result.text_to_display = line;
            return result;
        }
        if (opts.patterns.empty()) {
            result.matched = !opts.invert_match;
            result.text_to_display = resolve_output_text(parsed_object, line);
            return result;
        }
    }

    std::string target = line;
    if (!opts.key_path.empty() && is_json) {
        target = object_evaluator.resolve_path(parsed_object, opts.key_path).to_string();
    }

    bool found = false;
    if (opts.patterns.empty()) {
        found = true;
    } else {
        for (size_t pattern_index = 0; pattern_index < opts.patterns.size(); ++pattern_index) {
            const std::string& pattern = opts.patterns[pattern_index];
            if (opts.fixed_strings) {
                if (opts.line_regexp) {
                    if (FixedStringMatches(target, 0, pattern, opts.ignore_case) &&
                        target.size() == pattern.size()) {
                        found = true;
                        if (!pattern.empty()) result.match_spans.push_back({0, pattern.size()});
                    }
                    continue;
                }
                size_t start = 0;
                while (start <= target.size()) {
                    const size_t match = FindFixedString(target, pattern, start, opts.ignore_case);
                    if (match == std::string::npos) break;
                    if ((!opts.word_regexp || HasWordBoundaries(target, match, pattern.size()))) {
                        found = true;
                        if (!pattern.empty()) result.match_spans.push_back({match, pattern.size()});
                    }
                    start = match + (pattern.empty() ? 1 : pattern.size());
                }
                continue;
            }

            const std::regex& regex = compiled_regexes[pattern_index];
            if (opts.line_regexp) {
                std::smatch match;
                if (std::regex_match(target, match, regex)) {
                    found = true;
                    if (match.length() > 0) result.match_spans.push_back({0, match.length()});
                }
                continue;
            }

            std::string::const_iterator search_start(target.cbegin());
            while (search_start <= target.cend()) {
                std::smatch match;
                if (!std::regex_search(search_start, target.cend(), match, regex)) break;
                const size_t index = static_cast<size_t>(std::distance(target.cbegin(), match[0].first));
                const size_t length = match.length();
                if (!opts.word_regexp || HasWordBoundaries(target, index, length)) {
                    found = true;
                    if (length > 0) result.match_spans.push_back({index, length});
                }
                if (length == 0) {
                    if (match[0].second == target.cend()) break;
                    search_start = match[0].second + 1;
                } else {
                    search_start = match[0].second;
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
