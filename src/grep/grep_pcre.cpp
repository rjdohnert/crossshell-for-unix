#include "grep.hpp"

#include <unordered_map>

namespace {

using CompileFn = void* (*)(const char*, size_t, uint32_t, int*, size_t*, void*);
using CodeFreeFn = void (*)(void*);
using MatchDataCreateFn = void* (*)(void*, void*);
using MatchDataFreeFn = void (*)(void*);
using MatchFn = int (*)(void*, const char*, size_t, size_t, uint32_t, void*, void*);
using OvectorFn = size_t* (*)(void*);

struct PcreApi {
#ifdef _WIN32
    HMODULE module = nullptr;
#endif
    CompileFn compile = nullptr;
    CodeFreeFn code_free = nullptr;
    MatchDataCreateFn match_data_create = nullptr;
    MatchDataFreeFn match_data_free = nullptr;
    MatchFn match = nullptr;
    OvectorFn ovector = nullptr;
    bool usable() const {
        return compile && code_free && match_data_create && match_data_free &&
               match && ovector;
    }
};

struct AssertionSpec {
    std::string prefix;
    std::string body;
    bool behind = false;
    bool negative = false;
};

PcreApi& Api() {
    static PcreApi api;
    static bool attempted = false;
    if (attempted) return api;
    attempted = true;
#ifdef _WIN32
    api.module = LoadLibraryExA("pcre2-8.dll", nullptr,
                                LOAD_LIBRARY_SEARCH_DEFAULT_DIRS |
                                LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR);
    if (api.module) {
        api.compile = reinterpret_cast<CompileFn>(
            GetProcAddress(api.module, "pcre2_compile_8"));
        api.code_free = reinterpret_cast<CodeFreeFn>(
            GetProcAddress(api.module, "pcre2_code_free_8"));
        api.match_data_create = reinterpret_cast<MatchDataCreateFn>(
            GetProcAddress(api.module, "pcre2_match_data_create_from_pattern_8"));
        api.match_data_free = reinterpret_cast<MatchDataFreeFn>(
            GetProcAddress(api.module, "pcre2_match_data_free_8"));
        api.match = reinterpret_cast<MatchFn>(
            GetProcAddress(api.module, "pcre2_match_8"));
        api.ovector = reinterpret_cast<OvectorFn>(
            GetProcAddress(api.module, "pcre2_get_ovector_pointer_8"));
    }
#endif
    return api;
}

std::string QuoteAtom(const std::string& value) {
    static const std::string metacharacters = "\\.^$|?*+()[]{}";
    std::string output;
    for (const char ch : value) {
        if (metacharacters.find(ch) != std::string::npos) output.push_back('\\');
        output.push_back(ch);
    }
    return output;
}

void AppendUtf8(std::string& output, char32_t value) {
    if (value <= 0x7F) output.push_back(static_cast<char>(value));
    else if (value <= 0x7FF) {
        output.push_back(static_cast<char>(0xC0 | (value >> 6)));
        output.push_back(static_cast<char>(0x80 | (value & 0x3F)));
    } else if (value <= 0xFFFF) {
        output.push_back(static_cast<char>(0xE0 | (value >> 12)));
        output.push_back(static_cast<char>(0x80 | ((value >> 6) & 0x3F)));
        output.push_back(static_cast<char>(0x80 | (value & 0x3F)));
    } else if (value <= 0x10FFFF) {
        output.push_back(static_cast<char>(0xF0 | (value >> 18)));
        output.push_back(static_cast<char>(0x80 | ((value >> 12) & 0x3F)));
        output.push_back(static_cast<char>(0x80 | ((value >> 6) & 0x3F)));
        output.push_back(static_cast<char>(0x80 | (value & 0x3F)));
    }
}

size_t GroupEnd(const std::string& pattern, size_t open) {
    int depth = 1;
    bool escaped = false;
    bool in_class = false;
    for (size_t i = open; i < pattern.size(); ++i) {
        const char ch = pattern[i];
        if (escaped) {
            escaped = false;
            continue;
        }
        if (ch == '\\') {
            escaped = true;
            continue;
        }
        if (ch == '[') in_class = true;
        else if (ch == ']' && in_class) in_class = false;
        else if (!in_class && ch == '(') ++depth;
        else if (!in_class && ch == ')' && --depth == 0) return i;
    }
    return std::string::npos;
}

std::string TranslatePcreSubset(const std::string& pattern, bool& ignore_case,
                                std::vector<AssertionSpec>& assertions,
                                std::string& error) {
    std::string output;
    std::unordered_map<std::string, size_t> names;
    size_t captures = 0;
    for (size_t i = 0; i < pattern.size(); ++i) {
        if (pattern.compare(i, 4, "(?i)") == 0) {
            ignore_case = true;
            i += 3;
            continue;
        }
        if (pattern.compare(i, 5, "(?-i)") == 0) {
            ignore_case = false;
            i += 4;
            continue;
        }
        if (pattern.compare(i, 3, "(?<") == 0 ||
            pattern.compare(i, 4, "(?P<") == 0) {
            if (pattern.compare(i, 4, "(?<=") == 0 ||
                pattern.compare(i, 4, "(?<!") == 0) {
                const size_t body_start = i + 4;
                const size_t end = GroupEnd(pattern, body_start);
                if (end == std::string::npos) {
                    error = "unterminated look-around assertion";
                    return {};
                }
                bool body_case = ignore_case;
                std::string body_error;
                std::vector<AssertionSpec> nested;
                const std::string body = TranslatePcreSubset(
                    pattern.substr(body_start, end - body_start), body_case,
                    nested, body_error);
                if (!body_error.empty() || !nested.empty()) {
                    error = body_error.empty()
                        ? "nested look-around assertions are not supported"
                        : body_error;
                    return {};
                }
                assertions.push_back({output, body, true, pattern[i + 3] == '!'});
                i = end;
                continue;
            }
            const size_t name_start = i + (pattern[i + 2] == 'P' ? 4 : 3);
            const size_t end = pattern.find('>', name_start);
            if (end == std::string::npos) {
                error = "unterminated named group";
                return {};
            }
            names[pattern.substr(name_start, end - name_start)] = ++captures;
            output.push_back('(');
            i = end;
            continue;
        }
        if (pattern.compare(i, 3, "(?\'") == 0) {
            const size_t end = pattern.find('\'', i + 3);
            if (end == std::string::npos) {
                error = "unterminated named group";
                return {};
            }
            names[pattern.substr(i + 3, end - i - 3)] = ++captures;
            output.push_back('(');
            i = end;
            continue;
        }
        if (pattern[i] == '(') {
            if (pattern.compare(i, 3, "(?=") == 0 ||
                pattern.compare(i, 3, "(?!") == 0) {
                const size_t body_start = i + 3;
                const size_t end = GroupEnd(pattern, body_start);
                if (end == std::string::npos) {
                    error = "unterminated look-around assertion";
                    return {};
                }
                bool body_case = ignore_case;
                std::string body_error;
                std::vector<AssertionSpec> nested;
                const std::string body = TranslatePcreSubset(
                    pattern.substr(body_start, end - body_start), body_case,
                    nested, body_error);
                if (!body_error.empty() || !nested.empty()) {
                    error = body_error.empty()
                        ? "nested look-around assertions are not supported"
                        : body_error;
                    return {};
                }
                assertions.push_back({output, body, false, pattern[i + 2] == '!'});
                i = end;
                continue;
            }
            if (i + 1 >= pattern.size() || pattern[i + 1] != '?' ||
                pattern.compare(i, 3, "(?:") == 0) {
                if (i + 1 >= pattern.size() || pattern[i + 1] != '?') ++captures;
            }
            output.push_back(pattern[i]);
            continue;
        }
        if (pattern[i] == '\\' && i + 1 < pattern.size()) {
            const char escaped = pattern[i + 1];
            if ((escaped == 'k' || escaped == 'g') && i + 2 < pattern.size() &&
                (pattern[i + 2] == '<' || pattern[i + 2] == '{' ||
                 pattern[i + 2] == '\'')) {
                const char open = pattern[i + 2];
                const char close = open == '<' ? '>' : (open == '{' ? '}' : '\'');
                const size_t end = pattern.find(close, i + 3);
                if (end == std::string::npos) {
                    error = "unterminated named back-reference";
                    return {};
                }
                const auto found = names.find(pattern.substr(i + 3, end - i - 3));
                if (found == names.end()) {
                    error = "unknown named back-reference";
                    return {};
                }
                output += '\\' + std::to_string(found->second);
                i = end;
                continue;
            }
            if (escaped == 'Q') {
                const size_t end = pattern.find("\\E", i + 2);
                output += QuoteAtom(pattern.substr(
                    i + 2, end == std::string::npos ? end : end - i - 2));
                i = end == std::string::npos ? pattern.size() - 1 : end + 1;
                continue;
            }
            if ((escaped == 'p' || escaped == 'P') &&
                i + 2 < pattern.size() && pattern[i + 2] == '{') {
                const size_t end = pattern.find('}', i + 3);
                if (end == std::string::npos) {
                    error = "unterminated Unicode property";
                    return {};
                }
                const std::string property =
                    pattern.substr(i + 3, end - i - 3);
                std::string posix_class;
                if (property == "L") posix_class = "alpha";
                else if (property == "Lu") posix_class = "upper";
                else if (property == "Ll") posix_class = "lower";
                else if (property == "N" || property == "Nd") posix_class = "digit";
                else if (property == "Z" || property == "Zs") posix_class = "space";
                if (posix_class.empty()) {
                    error = "unsupported Unicode property '" + property + "'";
                    return {};
                }
                if (escaped == 'P') output += "[^[:";
                else output += "[[:";
                output += posix_class + ":]]";
                i = end;
                continue;
            }
            if (escaped == 'x' && i + 2 < pattern.size() &&
                pattern[i + 2] == '{') {
                const size_t end = pattern.find('}', i + 3);
                if (end == std::string::npos) {
                    error = "unterminated hexadecimal code point";
                    return {};
                }
                char32_t cp = 0;
                bool valid = end > i + 3;
                for (size_t digit = i + 3; valid && digit < end; ++digit) {
                    const char ch = pattern[digit];
                    unsigned value = 0;
                    if (ch >= '0' && ch <= '9') value = ch - '0';
                    else if (ch >= 'A' && ch <= 'F') value = ch - 'A' + 10;
                    else if (ch >= 'a' && ch <= 'f') value = ch - 'a' + 10;
                    else valid = false;
                    cp = (cp << 4) | value;
                    if (cp > 0x10FFFF) valid = false;
                }
                if (!valid || (cp >= 0xD800 && cp <= 0xDFFF)) {
                    error = "invalid hexadecimal code point";
                    return {};
                }
                AppendUtf8(output, cp);
                i = end;
                continue;
            }
            if (escaped == 'A') output.push_back('^');
            else if (escaped == 'z' || escaped == 'Z') output.push_back('$');
            else if (escaped == 'h') output += "[\\t ]";
            else if (escaped == 'v') output += "[\\r\\n\\v\\f]";
            else {
                output.push_back('\\');
                output.push_back(escaped);
            }
            ++i;
            continue;
        }
        output.push_back(pattern[i]);
    }
    return output;
}

constexpr uint32_t PCRE2_CASELESS = 0x00000008U;
constexpr uint32_t PCRE2_UTF = 0x00080000U;
constexpr uint32_t PCRE2_UCP = 0x00020000U;

size_t ByteOffset(const std::wstring& text, size_t wide_offset) {
    return GrepSafe::EncodeUtf8(text.substr(0, wide_offset)).size();
}

size_t WideOffset(const std::string& text, size_t byte_offset) {
    return GrepSafe::DecodeUtf8(text.substr(0, byte_offset)).text.size();
}

} // namespace

struct GrepPerlRegex::Impl {
    struct Assertion {
        std::wregex prefix;
        std::wregex body;
        bool has_prefix = false;
        bool behind = false;
        bool negative = false;
    };
    void* code = nullptr;
    void* match_data = nullptr;
    std::wregex regex;
    std::vector<Assertion> assertions;
    bool native = false;

    ~Impl() {
        PcreApi& api = Api();
        if (match_data && api.match_data_free) api.match_data_free(match_data);
        if (code && api.code_free) api.code_free(code);
    }
};

GrepPerlRegex::GrepPerlRegex() = default;

GrepPerlRegex::~GrepPerlRegex() = default;

GrepPerlRegex::GrepPerlRegex(GrepPerlRegex&&) noexcept = default;

GrepPerlRegex& GrepPerlRegex::operator=(GrepPerlRegex&&) noexcept = default;

bool GrepPerlRegex::Compile(const std::string& pattern, bool ignore_case,
                            std::string* error) {
    impl_ = std::make_unique<Impl>();
    PcreApi& api = Api();
    if (api.usable()) {
        int code = 0;
        size_t offset = 0;
        uint32_t options = PCRE2_UTF | PCRE2_UCP;
        if (ignore_case) options |= PCRE2_CASELESS;
        impl_->code = api.compile(pattern.data(), pattern.size(), options,
                                  &code, &offset, nullptr);
        if (impl_->code) {
            impl_->match_data = api.match_data_create(impl_->code, nullptr);
            impl_->native = true;
            return impl_->match_data != nullptr;
        }
        if (error) *error = "PCRE2 error " + std::to_string(code) +
                            " at byte " + std::to_string(offset);
        return false;
    }

    bool effective_case = ignore_case;
    std::string translation_error;
    std::vector<AssertionSpec> assertion_specs;
    const std::string translated =
        TranslatePcreSubset(pattern, effective_case, assertion_specs,
                            translation_error);
    if (!translation_error.empty()) {
        if (error) *error = translation_error;
        return false;
    }
    std::regex_constants::syntax_option_type flags =
        std::regex_constants::ECMAScript;
    if (effective_case) flags |= std::regex_constants::icase;
    if (!GrepSafe::CompileRegex(
            GrepSafe::TranslatePosixRegex(translated, true),
            impl_->regex, flags, error)) return false;
    for (const auto& spec : assertion_specs) {
        Impl::Assertion assertion;
        assertion.behind = spec.behind;
        assertion.negative = spec.negative;
        assertion.has_prefix = !spec.prefix.empty();
        if (assertion.has_prefix &&
            !GrepSafe::CompileRegex(
                GrepSafe::TranslatePosixRegex(spec.prefix, true),
                assertion.prefix, flags, error)) {
            return false;
        }
        if (!GrepSafe::CompileRegex(
                GrepSafe::TranslatePosixRegex(spec.body, true),
                assertion.body, flags, error)) {
            return false;
        }
        impl_->assertions.push_back(std::move(assertion));
    }
    return true;
}

bool GrepPerlRegex::Match(const std::wstring& text, size_t start,
                          size_t& index, size_t& length) const {
    if (!impl_) return false;
    if (!impl_->native) {
        if (start > text.size()) return false;
        for (size_t candidate_start = start; candidate_start <= text.size();) {
            std::wsmatch match;
            if (!std::regex_search(
                    text.cbegin() + static_cast<std::ptrdiff_t>(candidate_start),
                    text.cend(), match, impl_->regex)) return false;
            const size_t candidate = static_cast<size_t>(
                std::distance(text.cbegin(), match[0].first));
            bool valid = true;
            for (const auto& assertion : impl_->assertions) {
                size_t boundary = candidate;
                if (assertion.has_prefix) {
                    std::wsmatch prefix_match;
                    if (!std::regex_search(
                            text.cbegin() + static_cast<std::ptrdiff_t>(candidate),
                            text.cend(), prefix_match, assertion.prefix,
                            std::regex_constants::match_continuous)) {
                        valid = false;
                        break;
                    }
                    boundary += static_cast<size_t>(prefix_match.length(0));
                }
                bool asserted = false;
                std::wsmatch body_match;
                if (assertion.behind) {
                    for (size_t body_start = 0;
                         body_start <= boundary && !asserted; ++body_start) {
                        if (std::regex_search(
                                text.cbegin() + static_cast<std::ptrdiff_t>(body_start),
                                text.cbegin() + static_cast<std::ptrdiff_t>(boundary),
                                body_match, assertion.body,
                                std::regex_constants::match_continuous) &&
                            body_start + static_cast<size_t>(body_match.length(0)) ==
                                boundary) {
                            asserted = true;
                        }
                    }
                } else if (std::regex_search(
                               text.cbegin() + static_cast<std::ptrdiff_t>(boundary),
                               text.cend(), body_match, assertion.body,
                               std::regex_constants::match_continuous)) {
                    asserted = true;
                }
                if (asserted == assertion.negative) {
                    valid = false;
                    break;
                }
            }
            if (valid) {
                index = candidate;
                length = static_cast<size_t>(match.length(0));
                return true;
            }
            candidate_start = candidate +
                ((match.length(0) == 0 && candidate < text.size()) ? 1 : 1);
        }
        return false;
    }
    const std::string subject = GrepSafe::EncodeUtf8(text);
    PcreApi& api = Api();
    const size_t start_byte = ByteOffset(text, start);
    const int count = api.match(impl_->code, subject.data(), subject.size(),
                                start_byte, 0, impl_->match_data, nullptr);
    if (count < 0) return false;
    const size_t* offsets = api.ovector(impl_->match_data);
    index = WideOffset(subject, offsets[0]);
    length = WideOffset(subject, offsets[1]) - index;
    return true;
}

bool GrepPerlRegex::FullMatch(const std::wstring& text, size_t& length) const {
    size_t index = 0;
    if (!Match(text, 0, index, length)) return false;
    return index == 0 && length == text.size();
}

const char* GrepPerlRegex::Backend() {
    return Api().usable() ? "PCRE2" : "bounded ECMAScript-compatible PCRE subset";
}
