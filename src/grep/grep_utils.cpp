#include "grep.hpp"

#ifdef _WIN32
#include <cstring>
#include <unordered_map>
#else
#include <cwctype>
#include <unordered_map>
#endif

namespace GrepSafe {

namespace {

void AppendCodePoint(std::wstring& output, char32_t value) {
#ifdef _WIN32
    if (value <= 0xFFFF) {
        output.push_back(static_cast<wchar_t>(value));
    } else if (value <= 0x10FFFF) {
        value -= 0x10000;
        output.push_back(static_cast<wchar_t>(0xD800 + (value >> 10)));
        output.push_back(static_cast<wchar_t>(0xDC00 + (value & 0x3FF)));
    } else {
        output.push_back(L'\uFFFD');
    }
#else
    output.push_back(static_cast<wchar_t>(value <= 0x10FFFF ? value : 0xFFFD));
#endif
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
    } else {
        output.push_back(static_cast<char>(0xF0 | (value >> 18)));
        output.push_back(static_cast<char>(0x80 | ((value >> 12) & 0x3F)));
        output.push_back(static_cast<char>(0x80 | ((value >> 6) & 0x3F)));
        output.push_back(static_cast<char>(0x80 | (value & 0x3F)));
    }
}

#ifdef _WIN32
struct CharacterTypes {
    WORD ctype1 = 0;
    WORD ctype3 = 0;
};

CharacterTypes CharacterType(wchar_t ch) {
    CharacterTypes result;
    GetStringTypeExW(LOCALE_NAME_USER_DEFAULT, CT_CTYPE1, &ch, 1,
                     &result.ctype1);
    GetStringTypeExW(LOCALE_NAME_USER_DEFAULT, CT_CTYPE3, &ch, 1,
                     &result.ctype3);
    return result;
}
#endif

bool IsClassMember(const std::string& name, char32_t cp) {
#ifdef _WIN32
    if (cp > 0xFFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
    const auto type = CharacterType(static_cast<wchar_t>(cp));
    const bool alpha = (type.ctype1 & C1_ALPHA) != 0;
    const bool digit = (type.ctype1 & C1_DIGIT) != 0;
    const bool space = (type.ctype1 & (C1_SPACE | C1_BLANK)) != 0;
    const bool defined = (type.ctype1 & C1_DEFINED) != 0;
    if (name == "alnum") return alpha || digit;
    if (name == "alpha") return alpha;
    if (name == "digit") return digit;
    if (name == "lower") return (type.ctype1 & C1_LOWER) != 0;
    if (name == "upper") return (type.ctype1 & C1_UPPER) != 0;
    if (name == "blank") return (type.ctype1 & C1_BLANK) != 0;
    if (name == "space") return space;
    if (name == "cntrl") return (type.ctype1 & C1_CNTRL) != 0;
    if (name == "punct") return (type.ctype1 & C1_PUNCT) != 0;
    if (name == "graph") return defined && !space && (type.ctype1 & C1_CNTRL) == 0;
    if (name == "print") return defined && (type.ctype1 & C1_CNTRL) == 0;
    if (name == "xdigit") return (cp >= '0' && cp <= '9') ||
                                (cp >= 'a' && cp <= 'f') ||
                                (cp >= 'A' && cp <= 'F');
#else
    const wint_t value = static_cast<wint_t>(cp);
    if (name == "alnum") return std::iswalnum(value) != 0;
    if (name == "alpha") return std::iswalpha(value) != 0;
    if (name == "digit") return std::iswdigit(value) != 0;
    if (name == "lower") return std::iswlower(value) != 0;
    if (name == "upper") return std::iswupper(value) != 0;
    if (name == "blank") return std::iswblank(value) != 0;
    if (name == "space") return std::iswspace(value) != 0;
    if (name == "cntrl") return std::iswcntrl(value) != 0;
    if (name == "punct") return std::iswpunct(value) != 0;
    if (name == "graph") return std::iswgraph(value) != 0;
    if (name == "print") return std::iswprint(value) != 0;
    if (name == "xdigit") return std::iswxdigit(value) != 0;
#endif
    return false;
}

std::wstring NormalizeUnicodeAtoms(const std::wstring& input) {
    static const std::wstring any_code_point =
        L"(?:[\\uD800-\\uDBFF][\\uDC00-\\uDFFF]|[^\\uD800-\\uDFFF])";
    std::wstring output;
    bool in_class = false;
    bool escaped = false;
    std::vector<std::wstring> class_astral;
    std::wstring class_prefix;
    bool class_has_normal = false;
    bool class_negative = false;
    for (size_t i = 0; i < input.size(); ++i) {
        const wchar_t ch = input[i];
        const bool escaped_now = escaped;
        escaped = !escaped && ch == L'\\';
        if (!in_class && ch == L'[' && !escaped_now) {
            in_class = true;
            class_prefix.assign(1, ch);
            class_astral.clear();
            class_has_normal = false;
            class_negative = false;
            continue;
        }
        if (in_class) {
            if (ch == L']' && !escaped_now) {
                if (class_negative) {
                    class_prefix += L"\\uD800-\\uDFFF]";
                } else {
                    class_prefix.push_back(ch);
                }
                in_class = false;
                if (class_astral.empty()) {
                    if (class_negative) {
                        output += L"(?:[\\uD800-\\uDBFF][\\uDC00-\\uDFFF]|";
                        output += class_prefix;
                        output += L')';
                    } else {
                        output += class_prefix;
                    }
                } else {
                    output += L"(?:";
                    bool appended = false;
                    if (class_has_normal) {
                        output += class_prefix;
                        appended = true;
                    }
                    for (const auto& atom : class_astral) {
                        if (appended) output += L'|';
                        output += atom;
                        appended = true;
                    }
                    output += L')';
                }
                class_prefix.clear();
                continue;
            }
#ifdef _WIN32
            if (static_cast<unsigned>(ch) >= 0xD800 &&
                static_cast<unsigned>(ch) <= 0xDBFF &&
                i + 1 < input.size() &&
                static_cast<unsigned>(input[i + 1]) >= 0xDC00 &&
                static_cast<unsigned>(input[i + 1]) <= 0xDFFF) {
                class_astral.emplace_back(input.substr(i, 2));
                ++i;
                continue;
            }
            if (class_prefix.size() == 1 && ch == L'^' && !escaped_now) {
                class_negative = true;
            } else {
                class_has_normal = true;
            }
#endif
            class_prefix.push_back(ch);
            continue;
        }
#ifdef _WIN32
        if (static_cast<unsigned>(ch) >= 0xD800 &&
            static_cast<unsigned>(ch) <= 0xDBFF &&
            i + 1 < input.size() &&
            static_cast<unsigned>(input[i + 1]) >= 0xDC00 &&
            static_cast<unsigned>(input[i + 1]) <= 0xDFFF) {
            output += L"(?:";
            output.append(input, i, 2);
            output += L')';
            ++i;
            continue;
        }
#endif
        if (ch == L'.' && !escaped_now) output += any_code_point;
        else output.push_back(ch);
        if (escaped_now) escaped = false;
    }
    if (in_class) output += class_prefix;
    return output;
}

void AppendClassAtom(std::string& output, char32_t cp) {
    if (cp == '\\' || cp == ']' || cp == '[' || cp == '^' ||
        cp == '-') {
        output.push_back('\\');
    }
    AppendUtf8(output, cp);
}

std::string UnicodeClass(const std::string& name) {
    static std::unordered_map<std::string, std::string> cache;
    const auto cached = cache.find(name);
    if (cached != cache.end()) return cached->second;
    std::string output;
    bool in_run = false;
    char32_t run_start = 0;
    char32_t run_previous = 0;
    auto finish_run = [&]() {
        if (!in_run) return;
        AppendClassAtom(output, run_start);
        if (run_previous != run_start) {
            output.push_back('-');
            AppendClassAtom(output, run_previous);
        }
        in_run = false;
    };
    const char32_t limit = name == "xdigit" ? 0x7F : 0xFFFD;
    for (char32_t cp = 1; cp <= limit; ++cp) {
        if (cp >= 0xD800 && cp <= 0xDFFF) continue;
        if (!IsClassMember(name, cp)) {
            finish_run();
            continue;
        }
        if (!in_run) {
            run_start = run_previous = cp;
            in_run = true;
        } else if (cp == run_previous + 1) {
            run_previous = cp;
        } else {
            finish_run();
            run_start = run_previous = cp;
            in_run = true;
        }
    }
    finish_run();
    if (output.empty()) {
        // Keep the constructed character class valid without broadening it.
        output = "\\u0000-\\u0000";
    }
    cache.emplace(name, output);
    return output;
}

#ifdef _WIN32
std::string EquivalenceClass(const std::string& symbol) {
    const DecodedUtf8 decoded = DecodeUtf8(symbol);
    if (decoded.text.empty()) return {};
    std::string output;
    const auto add = [&](char32_t cp) {
        wchar_t candidate[2] = {};
        int length = 1;
        candidate[0] = static_cast<wchar_t>(cp);
        if (cp > 0xFFFF) return;
        if (CompareStringEx(LOCALE_NAME_USER_DEFAULT,
                            NORM_IGNORECASE | NORM_IGNORENONSPACE,
                            decoded.text.data(),
                            static_cast<int>(decoded.text.size()),
                            candidate, length, nullptr, nullptr, 0) ==
                                CSTR_EQUAL) {
            AppendClassAtom(output, cp);
        }
    };
    for (char32_t cp = 0x20; cp <= 0x024F; ++cp) add(cp);
    for (char32_t cp = 0x1E00; cp <= 0x20AF; ++cp) add(cp);
    return output;
}
#else
std::string EquivalenceClass(const std::string& symbol) { return symbol; }
#endif

std::string LocaleRange(char32_t first, char32_t last) {
#ifndef _WIN32
    std::string output;
    AppendClassAtom(output, first);
    output.push_back('-');
    AppendClassAtom(output, last);
    return output;
#else
    wchar_t low[2] = { static_cast<wchar_t>(first), L'\0' };
    wchar_t high[2] = { static_cast<wchar_t>(last), L'\0' };
    if (first > 0xFFFF || last > 0xFFFF) {
        std::string output;
        AppendClassAtom(output, first);
        output.push_back('-');
        AppendClassAtom(output, last);
        return output;
    }
    std::string output;
    for (char32_t cp = 0x20; cp <= 0x024F; ++cp) {
        const wchar_t candidate = static_cast<wchar_t>(cp);
        const int after_low = CompareStringEx(
            LOCALE_NAME_USER_DEFAULT, 0, &candidate, 1, low, 1,
            nullptr, nullptr, 0);
        const int before_high = CompareStringEx(
            LOCALE_NAME_USER_DEFAULT, 0, &candidate, 1, high, 1,
            nullptr, nullptr, 0);
        if (after_low != 0 && before_high != 0 &&
            after_low != CSTR_LESS_THAN && before_high != CSTR_GREATER_THAN) {
            AppendClassAtom(output, cp);
        }
    }
    if (output.empty()) {
        AppendClassAtom(output, first);
        output.push_back('-');
        AppendClassAtom(output, last);
    }
    return output;
#endif
}

} // namespace

bool ParseInteger(const std::string& text, int& value) {
    if (text.empty()) return false;
    char* end = nullptr;
    errno = 0;
    const long parsed = std::strtol(text.c_str(), &end, 10);
    if (errno != 0 || end == text.c_str() || *end != '\0') return false;
    if (parsed < std::numeric_limits<int>::min() || parsed > std::numeric_limits<int>::max()) return false;
    value = static_cast<int>(parsed);
    return true;
}

DecodedUtf8 DecodeUtf8(const std::string& bytes) {
    DecodedUtf8 decoded;
    decoded.byte_offsets.reserve(bytes.size() + 1);
    decoded.byte_offsets.push_back(0);
    size_t offset = 0;
    auto emit = [&](char32_t cp, size_t next) {
        AppendCodePoint(decoded.text, cp);
        const size_t units = decoded.text.size() > 0 &&
#ifdef _WIN32
                             decoded.text.back() >= 0xDC00 &&
                             decoded.text.back() <= 0xDFFF
#else
                             false
#endif
                             ? 2 : 1;
        if (units == 2 && decoded.byte_offsets.size() < decoded.text.size()) {
            decoded.byte_offsets.push_back(offset);
        }
        decoded.byte_offsets.push_back(next);
        (void)offset;
    };
    while (offset < bytes.size()) {
        const unsigned char lead = static_cast<unsigned char>(bytes[offset]);
        size_t length = 0;
        char32_t cp = 0;
        if (lead <= 0x7F) {
            cp = lead;
            length = 1;
        } else if (lead >= 0xC2 && lead <= 0xDF) {
            cp = lead & 0x1F;
            length = 2;
        } else if (lead >= 0xE0 && lead <= 0xEF) {
            cp = lead & 0x0F;
            length = 3;
        } else if (lead >= 0xF0 && lead <= 0xF4) {
            cp = lead & 0x07;
            length = 4;
        }
        bool valid = length != 0 && offset + length <= bytes.size();
        for (size_t i = 1; valid && i < length; ++i) {
            const unsigned char continuation =
                static_cast<unsigned char>(bytes[offset + i]);
            if ((continuation & 0xC0) != 0x80) valid = false;
            else cp = (cp << 6) | (continuation & 0x3F);
        }
        if (valid) {
            valid = (length != 2 || cp >= 0x80) &&
                    (length != 3 || (cp >= 0x800 &&
                                     !(cp >= 0xD800 && cp <= 0xDFFF))) &&
                    (length != 4 || (cp >= 0x10000 && cp <= 0x10FFFF));
        }
        if (!valid) {
            cp = 0xFFFD;
            length = 1;
            decoded.valid = false;
        }
        emit(cp, offset + length);
        offset += length;
    }
    return decoded;
}

std::string EncodeUtf8(const std::wstring& text) {
    std::string output;
    for (size_t i = 0; i < text.size(); ++i) {
        char32_t cp = static_cast<char32_t>(text[i]);
#ifdef _WIN32
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < text.size() &&
            static_cast<unsigned>(text[i + 1]) >= 0xDC00 &&
            static_cast<unsigned>(text[i + 1]) <= 0xDFFF) {
            cp = 0x10000 + ((cp - 0xD800) << 10) +
                 (static_cast<char32_t>(text[++i]) - 0xDC00);
        }
#endif
        AppendUtf8(output, cp);
    }
    return output;
}

bool CompileRegex(const std::string& pattern, std::regex& re,
                  std::regex::flag_type flags, std::string* error) {
    if (pattern.size() > 262144) {
        if (error) *error = "translated pattern exceeds the 256-KiB limit";
        return false;
    }
    try {
        re = std::regex(pattern, flags);
        return true;
    } catch (const std::regex_error& ex) {
        if (error) *error = ex.what();
        return false;
    }
}

bool CompileRegex(const std::string& pattern, std::wregex& re,
                  std::regex_constants::syntax_option_type flags,
                  std::string* error) {
    if (pattern.size() > 262144) {
        if (error) *error = "translated pattern exceeds the 256-KiB limit";
        return false;
    }
    try {
        try {
            re.imbue(std::locale(""));
        } catch (const std::exception&) {
        }
        re.assign(NormalizeUnicodeAtoms(DecodeUtf8(pattern).text), flags);
        return true;
    } catch (const std::regex_error& ex) {
        if (error) *error = ex.what();
        return false;
    }
}

std::string TranslatePosixRegex(const std::string& pattern, bool extended) {
    std::string translated;
    bool in_class = false;
    for (size_t i = 0; i < pattern.size(); ++i) {
        const char ch = pattern[i];
        if (!in_class && ch == '[') {
            in_class = true;
            translated += ch;
            if (i + 1 < pattern.size() && pattern[i + 1] == '^') translated += pattern[++i];
            else if (i + 1 < pattern.size() && pattern[i + 1] == ']') translated += pattern[++i];
            continue;
        }
        if (in_class) {
            if (ch == ']') {
                in_class = false;
                translated += ch;
                continue;
            }
            if (ch == '[' && i + 1 < pattern.size() && pattern[i + 1] == ':') {
                const size_t end = pattern.find(":]", i + 2);
                if (end != std::string::npos) {
                const std::string name = pattern.substr(i + 2, end - (i + 2));
                static const std::vector<std::string> valid = {
                    "alnum", "alpha", "blank", "cntrl", "digit", "graph",
                    "lower", "print", "punct", "space", "upper", "xdigit"
                };
                if (std::find(valid.begin(), valid.end(), name) != valid.end()) {
                    translated += UnicodeClass(name);
                        i = end + 1;
                        continue;
                    }
                return pattern;
                }
            }
            if (static_cast<unsigned char>(ch) < 0x80 && ch >= 0x20) {
                const size_t wide_end =
                    i + 1 < pattern.size() && pattern[i + 1] == '-'
                        ? i + 2
                        : std::string::npos;
                if (wide_end < pattern.size() &&
                    static_cast<unsigned char>(pattern[wide_end]) < 0x80 &&
                    ch != '\\' && pattern[wide_end] != ']') {
                    translated += LocaleRange(
                        static_cast<unsigned char>(ch),
                        static_cast<unsigned char>(pattern[wide_end]));
                    i = wide_end;
                    continue;
                }
            }
            if (ch == '[' && i + 1 < pattern.size() &&
                (pattern[i + 1] == '.' || pattern[i + 1] == '=')) {
                const char marker = pattern[i + 1];
                const size_t end = pattern.find(std::string(1, marker) + "]", i + 2);
                if (end != std::string::npos) {
                const std::string symbol =
                    pattern.substr(i + 2, end - i - 2);
                if (marker == '=') translated += EquivalenceClass(symbol);
                else {
                    for (unsigned char element : symbol) {
                        if (element == '\\' || element == ']' || element == '[' ||
                            element == '^' || element == '-') translated += '\\';
                        translated.push_back(static_cast<char>(element));
                    }
                }
                i = end + 1;
                continue;
                }
            }
            translated += ch;
            continue;
        }
        if (ch == '\\' && i + 1 < pattern.size()) {
            const char escaped = pattern[++i];
            if (!extended) {
                static const std::string operators = "(){}+?|";
                if (operators.find(escaped) != std::string::npos) translated += escaped;
                else if (escaped == '<' || escaped == '>') translated += "\\b";
                else {
                    translated += '\\';
                    translated += escaped;
                }
            } else {
                if (escaped >= '1' && escaped <= '9') {
                    translated += '\\';
                    translated += escaped;
                } else if (escaped == '\\' || escaped == '.' || escaped == '[' || escaped == ']' ||
                    escaped == '(' || escaped == ')' || escaped == '{' || escaped == '}' ||
                    escaped == '*' || escaped == '+' || escaped == '?' || escaped == '|' ||
                    escaped == '^' || escaped == '$' ||
                    std::string("dDsSwWbBhv").find(escaped) != std::string::npos) {
                    translated += '\\';
                    translated += escaped;
                } else {
                    translated += escaped;
                }
            }
            continue;
        }
        if (!extended && std::string("(){}+?|").find(ch) != std::string::npos) {
            translated += '\\';
            translated += ch;
            continue;
        }
        translated += ch;
    }
    return translated;
}

bool LooksBinary(const std::string& bytes) {
    if (bytes.find('\0') != std::string::npos) return true;
    const DecodedUtf8 decoded = DecodeUtf8(bytes);
    if (!decoded.valid) return true;
    if (decoded.text.empty()) return false;
    size_t controls = 0;
    size_t total = 0;
    for (size_t i = 0; i < decoded.text.size(); ++i, ++total) {
        const wchar_t ch = decoded.text[i];
        if (ch == L'\n' || ch == L'\r' || ch == L'\t' ||
            ch == L'\f' || ch == L'\b') continue;
        if (ch < 0x20 || (ch >= 0x7F && ch <= 0x9F)) ++controls;
    }
    return controls != 0 && (controls == 1 || controls * 100 / total >= 2);
}

} // namespace GrepSafe

const std::string COLOR_RESET = "\033[0m";
const std::string COLOR_MATCH = "\033[1;31m";
const std::string COLOR_FILE = "\033[35m";
const std::string COLOR_LINE = "\033[32m";
const std::string COLOR_SEP = "\033[36m";

size_t GrepStringUtils::TopLevelOperator(const std::string& expression, const std::string& op) {
    int depth = 0;
    char quote = '\0';
    for (size_t i = 0; i + op.size() <= expression.size(); ++i) {
        const char ch = expression[i];
        if (quote != '\0') {
            if (ch == quote) {
                size_t slashes = 0, k = i;
                while (k > 0 && expression[k - 1] == '\\') { ++slashes; --k; }
                if ((slashes % 2) == 0) quote = '\0';
            }
            continue;
        }
        if (ch == '\'' || ch == '"') { quote = ch; continue; }
        if (ch == '(') { ++depth; continue; }
        if (ch == ')' && depth > 0) { --depth; continue; }
        if (depth == 0 && expression.compare(i, op.size(), op) == 0) return i;
    }
    return std::string::npos;
}

std::string GrepStringUtils::Trim(const std::string& value) {
    const size_t first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const size_t last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

std::string GrepStringUtils::JsonEscape(const std::string& value) {
    std::string out;
    for (unsigned char ch : value) {
        if (ch == '"') out += "\\\"";
        else if (ch == '\\') out += "\\\\";
        else if (ch == '\n') out += "\\n";
        else if (ch == '\r') out += "\\r";
        else if (ch == '\t') out += "\\t";
        else if (ch < 0x20) out += ' ';
        else out += static_cast<char>(ch);
    }
    return out;
}

#ifdef _WIN32
std::string GrepStringUtils::WideUtf8(const wchar_t* value) {
    if (!value) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, value, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string out(size - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, value, -1, out.data(), size, nullptr, nullptr);
    return out;
}

std::string GrepStringUtils::VariantJson(const VARIANT& value) {
    VARIANT converted;
    VariantInit(&converted);
    if (FAILED(VariantChangeType(&converted, const_cast<VARIANT*>(&value), 0, VT_BSTR))) return "null";
    std::string out = "\"" + JsonEscape(WideUtf8(converted.bstrVal)) + "\"";
    VariantClear(&converted);
    return out;
}

bool GrepWindowsObjectLoader::LoadRegistry(const std::string& spec, std::string& output, std::string& error) {
    const size_t slash = spec.find('\\');
    const std::string root_name = slash == std::string::npos ? spec : spec.substr(0, slash);
    const std::string sub_key = slash == std::string::npos ? "" : spec.substr(slash + 1);
    HKEY root = nullptr;
    if (_stricmp(root_name.c_str(), "HKLM") == 0 || _stricmp(root_name.c_str(), "HKEY_LOCAL_MACHINE") == 0) root = HKEY_LOCAL_MACHINE;
    else if (_stricmp(root_name.c_str(), "HKCU") == 0 || _stricmp(root_name.c_str(), "HKEY_CURRENT_USER") == 0) root = HKEY_CURRENT_USER;
    else if (_stricmp(root_name.c_str(), "HKCR") == 0 || _stricmp(root_name.c_str(), "HKEY_CLASSES_ROOT") == 0) root = HKEY_CLASSES_ROOT;
    else if (_stricmp(root_name.c_str(), "HKU") == 0 || _stricmp(root_name.c_str(), "HKEY_USERS") == 0) root = HKEY_USERS;
    else { error = "invalid registry root '" + root_name + "'"; return false; }

    HKEY key = nullptr;
    if (RegOpenKeyExA(root, sub_key.c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS) {
        error = "cannot open registry key '" + spec + "'";
        return false;
    }
    for (DWORD index = 0;; ++index) {
        wchar_t name[16384] = {};
        DWORD name_size = static_cast<DWORD>(sizeof(name) / sizeof(name[0]));
        DWORD type = 0, data_size = 65536;
        BYTE data[65536] = {};
        const LONG status = RegEnumValueW(key, index, name, &name_size, nullptr, &type, data, &data_size);
        if (status == ERROR_NO_MORE_ITEMS) break;
        if (status != ERROR_SUCCESS) continue;

        std::string value;
        if (type == REG_DWORD && data_size >= sizeof(DWORD)) value = std::to_string(*reinterpret_cast<DWORD*>(data));
        else if (type == REG_QWORD && data_size >= sizeof(ULONGLONG)) value = std::to_string(*reinterpret_cast<ULONGLONG*>(data));
        else if (type == REG_SZ || type == REG_EXPAND_SZ) {
            const size_t chars = data_size / sizeof(wchar_t);
            std::wstring wide(reinterpret_cast<const wchar_t*>(data), chars);
            if (!wide.empty() && wide.back() == L'\0') wide.pop_back();
            value = GrepStringUtils::WideUtf8(wide.c_str());
        } else {
            value.assign(reinterpret_cast<char*>(data), data_size);
        }
        output += "{\"name\":\"" + GrepStringUtils::JsonEscape(GrepStringUtils::WideUtf8(name)) +
                  "\",\"value\":\"" + GrepStringUtils::JsonEscape(value) + "\"}\n";
    }
    RegCloseKey(key);
    return true;
}

bool GrepWindowsObjectLoader::LoadWmi(const std::string& spec, std::string& output, std::string& error) {
    const size_t pipe = spec.find('|');
    const std::string query = pipe == std::string::npos ? spec : spec.substr(0, pipe);
    std::wstring name_space = L"ROOT\\CIMV2";
    if (pipe != std::string::npos) {
        const std::string text = spec.substr(pipe + 1);
        const int n = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
        name_space.resize(n > 0 ? n - 1 : 0);
        if (n > 0) MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, name_space.data(), n);
    }
    const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool uninitialize = SUCCEEDED(init);
    if (FAILED(init) && init != RPC_E_CHANGED_MODE) { error = "cannot initialize COM for WMI"; return false; }

    IWbemLocator* locator = nullptr;
    IWbemServices* services = nullptr;
    IEnumWbemClassObject* rows = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_IWbemLocator, reinterpret_cast<void**>(&locator));
    if (SUCCEEDED(hr)) hr = locator->ConnectServer(_bstr_t(name_space.c_str()), nullptr, nullptr, nullptr, 0, nullptr, nullptr, &services);
    if (SUCCEEDED(hr)) hr = CoSetProxyBlanket(services, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
                                               RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);
    const int query_size = MultiByteToWideChar(CP_UTF8, 0, query.data(), static_cast<int>(query.size()), nullptr, 0);
    std::wstring wide_query(query_size, L'\0');
    if (query_size > 0) MultiByteToWideChar(CP_UTF8, 0, query.data(), static_cast<int>(query.size()), wide_query.data(), query_size);
    if (SUCCEEDED(hr)) hr = services->ExecQuery(_bstr_t(L"WQL"), _bstr_t(wide_query.c_str()),
                                                 WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, &rows);
    if (SUCCEEDED(hr)) {
        IWbemClassObject* row = nullptr;
        ULONG count = 0;
        while (rows->Next(WBEM_INFINITE, 1, &row, &count) == S_OK && count == 1) {
            SAFEARRAY* names = nullptr;
            row->GetNames(nullptr, WBEM_FLAG_NONSYSTEM_ONLY, nullptr, &names);
            output += "{";
            if (names) {
                LONG lo = 0, hi = -1;
                SafeArrayGetLBound(names, 1, &lo);
                SafeArrayGetUBound(names, 1, &hi);
                for (LONG i = lo; i <= hi; ++i) {
                    BSTR property = nullptr;
                    SafeArrayGetElement(names, &i, &property);
                    VARIANT value;
                    VariantInit(&value);
                    row->Get(property, 0, &value, nullptr, nullptr);
                    if (i > lo) output += ",";
                    output += "\"" + GrepStringUtils::JsonEscape(GrepStringUtils::WideUtf8(property)) +
                              "\":" + GrepStringUtils::VariantJson(value);
                    VariantClear(&value);
                    SysFreeString(property);
                }
                SafeArrayDestroy(names);
            }
            output += "}\n";
            row->Release();
        }
    }
    if (rows) rows->Release();
    if (services) services->Release();
    if (locator) locator->Release();
    if (uninitialize) CoUninitialize();
    if (FAILED(hr)) { error = "WMI query failed"; return false; }
    return true;
}
#endif

bool GrepWindowsObjectLoader::LoadObjectInput(const std::string& source, std::string& output, std::string& error) {
#ifdef _WIN32
    if (source.rfind("registry:", 0) == 0) return LoadRegistry(source.substr(9), output, error);
    return LoadWmi(source.substr(4), output, error);
#else
    (void)source;
    (void)output;
    error = "registry and WMI input require Windows";
    return false;
#endif
}
