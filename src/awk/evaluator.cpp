/*
 * BSD 3-Clause License
 *
 * Copyright (c) 2026, Roberto J Dohnert
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice, this
 *    list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright notice,
 *    this list of conditions and the following disclaimer in the documentation
 *    and/or other materials provided with the distribution.
 * 3. Neither the name of the project nor the names of its contributors may be
 *    used to endorse or promote products derived from this software without
 *    specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 *
 * CrossShell for UNIX
 */

#include "evaluator.hpp"
#include "string_utils.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <iostream>
#include <regex>
#include <sstream>
#include <unordered_map>
#include <vector>

namespace {
std::string TrimText(const std::string& text) {
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    const size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

size_t FindLastTopLevel(const std::string& expression, const std::string& op) {
    int depth = 0;
    char quote = '\0';
    size_t found = std::string::npos;
    for (size_t i = 0; i + op.size() <= expression.size(); ++i) {
        const char ch = expression[i];
        if (quote) {
            if (ch == quote && (i == 0 || expression[i - 1] != '\\')) quote = '\0';
            continue;
        }
        if (ch == '"' || ch == '\'') { quote = ch; continue; }
        if (ch == '(' || ch == '[') ++depth;
        else if ((ch == ')' || ch == ']') && depth > 0) --depth;
        else if (depth == 0 && expression.compare(i, op.size(), op) == 0) {
            const bool exponent_sign = op.size() == 1 && (op[0] == '+' || op[0] == '-') &&
                i > 0 && (expression[i - 1] == 'e' || expression[i - 1] == 'E') &&
                i > 1 && std::isdigit(static_cast<unsigned char>(expression[i - 2]));
            if (!exponent_sign) found = i;
        }
    }
    return found;
}

bool StartsKeyword(const std::string& text, const std::string& keyword) {
    return text.compare(0, keyword.size(), keyword) == 0 &&
        (text.size() == keyword.size() || std::isspace(static_cast<unsigned char>(text[keyword.size()])) ||
         text[keyword.size()] == '(' || text[keyword.size()] == '{');
}

size_t FindMatching(const std::string& text, size_t open, char open_char, char close_char) {
    int depth = 0;
    char quote = '\0';
    for (size_t i = open; i < text.size(); ++i) {
        const char c = text[i];
        if (quote) {
            if (c == quote && (i == 0 || text[i - 1] != '\\')) quote = '\0';
            continue;
        }
        if (c == '"' || c == '\'') { quote = c; continue; }
        if (c == open_char) ++depth;
        else if (c == close_char && --depth == 0) return i;
    }
    return std::string::npos;
}

std::string StatementBody(const std::string& text, size_t& consumed) {
    size_t start = text.find_first_not_of(" \t\r\n", consumed);
    if (start == std::string::npos) { consumed = text.size(); return {}; }
    if (text[start] == '{') {
        const size_t close = FindMatching(text, start, '{', '}');
        if (close == std::string::npos) throw std::runtime_error("unterminated statement block");
        consumed = close + 1;
        return text.substr(start + 1, close - start - 1);
    }
    size_t end = start;
    bool in_quote = false;
    int depth = 0;
    for (; end < text.size(); ++end) {
        const char c = text[end];
        if (in_quote) {
            if (c == '"' && (end == 0 || text[end - 1] != '\\')) in_quote = false;
        } else if (c == '"') in_quote = true;
        else if (c == '(') ++depth;
        else if (c == ')') --depth;
        else if (depth == 0 && (c == ';' || c == '\n')) break;
    }
    consumed = end + (end < text.size() ? 1U : 0U);
    return text.substr(start, end - start);
}

std::string StripBigSign(const std::string& value, bool& negative) {
    negative = !value.empty() && value[0] == '-';
    std::string result = (!value.empty() && (value[0] == '-' || value[0] == '+')) ? value.substr(1) : value;
    const size_t first = result.find_first_not_of('0');
    result = first == std::string::npos ? "0" : result.substr(first);
    if (result == "0") negative = false;
    return result;
}

bool BigAbsLess(const std::string& a, const std::string& b) {
    return a.size() < b.size() || (a.size() == b.size() && a < b);
}

int BigCompare(const std::string& a, const std::string& b) {
    bool an = false, bn = false;
    const std::string aa = StripBigSign(a, an), bb = StripBigSign(b, bn);
    if (an != bn) return an ? -1 : 1;
    int result = BigAbsLess(aa, bb) ? -1 : (BigAbsLess(bb, aa) ? 1 : 0);
    return an ? -result : result;
}

std::string BigAddAbs(const std::string& a, const std::string& b) {
    std::string out;
    int carry = 0;
    size_t i = a.size(), j = b.size();
    while (i || j || carry) {
        const int sum = carry + (i ? a[--i] - '0' : 0) + (j ? b[--j] - '0' : 0);
        out.push_back(static_cast<char>('0' + sum % 10));
        carry = sum / 10;
    }
    std::reverse(out.begin(), out.end());
    return out;
}

std::string BigSubAbs(const std::string& larger, const std::string& smaller) {
    std::string out;
    int borrow = 0;
    size_t i = larger.size(), j = smaller.size();
    while (i) {
        int digit = larger[--i] - '0' - borrow - (j ? smaller[--j] - '0' : 0);
        borrow = digit < 0 ? 1 : 0;
        if (digit < 0) digit += 10;
        out.push_back(static_cast<char>('0' + digit));
    }
    while (out.size() > 1 && out.back() == '0') out.pop_back();
    std::reverse(out.begin(), out.end());
    return out;
}

std::string BigAdd(const std::string& a, const std::string& b) {
    bool an = false, bn = false;
    const std::string aa = StripBigSign(a, an), bb = StripBigSign(b, bn);
    std::string result;
    bool negative = false;
    if (an == bn) {
        result = BigAddAbs(aa, bb);
        negative = an;
    } else if (BigAbsLess(aa, bb)) {
        result = BigSubAbs(bb, aa);
        negative = bn;
    } else {
        result = BigSubAbs(aa, bb);
        negative = an;
    }
    if (negative && result != "0") result.insert(result.begin(), '-');
    return result;
}

std::string BigMultiply(const std::string& a, const std::string& b) {
    bool an = false, bn = false;
    const std::string aa = StripBigSign(a, an), bb = StripBigSign(b, bn);
    if (aa == "0" || bb == "0") return "0";
    std::vector<int> digits(aa.size() + bb.size(), 0);
    for (size_t i = aa.size(); i-- > 0;) {
        for (size_t j = bb.size(); j-- > 0;) {
            const int index = static_cast<int>(i + j + 1);
            const int product = (aa[i] - '0') * (bb[j] - '0');
            const int sum = product + digits[static_cast<size_t>(index)];
            digits[static_cast<size_t>(index)] = sum % 10;
            digits[static_cast<size_t>(index - 1)] += sum / 10;
        }
    }
    std::string result;
    bool started = false;
    for (int digit : digits) {
        if (digit == 0 && !started) continue;
        started = true;
        result.push_back(static_cast<char>('0' + digit));
    }
    if (result.empty()) result = "0";
    if (an != bn) result.insert(result.begin(), '-');
    return result;
}

std::pair<std::string, std::string> BigDivide(const std::string& dividend,
                                               const std::string& divisor) {
    bool negative_dividend = false, negative_divisor = false;
    std::string number = StripBigSign(dividend, negative_dividend);
    const std::string denominator = StripBigSign(divisor, negative_divisor);
    if (denominator == "0") throw std::runtime_error("division by zero");
    std::string quotient, remainder = "0";
    for (char digit : number) {
        remainder = (remainder == "0" ? std::string(1, digit) : remainder + digit);
        bool ignored = false;
        remainder = StripBigSign(remainder, ignored);
        int qdigit = 0;
        while (qdigit < 9 && BigCompare(remainder, denominator) >= 0) {
            remainder = BigAdd(remainder, "-" + denominator);
            ++qdigit;
        }
        quotient.push_back(static_cast<char>('0' + qdigit));
    }
    const size_t first = quotient.find_first_not_of('0');
    quotient = first == std::string::npos ? "0" : quotient.substr(first);
    if (negative_dividend != negative_divisor && quotient != "0") {
        quotient.insert(quotient.begin(), '-');
    }
    if (negative_dividend && remainder != "0") remainder.insert(remainder.begin(), '-');
    return {quotient, remainder};
}

std::string BigPower(const std::string& base, const std::string& exponent) {
    bool negative = false;
    const std::string power_text = StripBigSign(exponent, negative);
    if (negative) throw std::runtime_error("negative integer exponent is unsupported in bignum mode");
    if (power_text.size() > 6) throw std::runtime_error("bignum exponent is too large");
    unsigned long long power = std::stoull(power_text);
    if (power > 1000000ULL) throw std::runtime_error("bignum exponent is too large");
    std::string result = "1", factor = base;
    while (power) {
        if (power & 1ULL) result = BigMultiply(result, factor);
        power >>= 1U;
        if (power) factor = BigMultiply(factor, factor);
    }
    return result;
}

bool IsIntegerText(const Value& value) {
    const std::string text = value.to_string();
    if (text.empty()) return false;
    size_t start = (text[0] == '-' || text[0] == '+') ? 1 : 0;
    if (start == text.size()) return false;
    return text.find_first_not_of("0123456789", start) == std::string::npos;
}

bool TryParseGetline(const std::string& expression, std::string& target,
                     RecordContext::GetlineSource& source, std::string& source_expression) {
    target.clear();
    source = RecordContext::GetlineSource::Current;
    source_expression.clear();
    const std::string text = TrimText(expression);

    int depth = 0;
    char quote = '\0';
    size_t pipe = std::string::npos;
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (quote) {
            if (c == quote && (i == 0 || text[i - 1] != '\\')) quote = '\0';
            continue;
        }
        if (c == '"' || c == '\'') { quote = c; continue; }
        if (c == '(' || c == '[') ++depth;
        else if ((c == ')' || c == ']') && depth > 0) --depth;
        else if (depth == 0 && c == '|' &&
                 (i + 1 >= text.size() || text[i + 1] != '|')) pipe = i;
    }
    if (pipe != std::string::npos) {
        const std::string after = TrimText(text.substr(pipe + 1));
        if (!StartsKeyword(after, "getline")) return false;
        source = RecordContext::GetlineSource::Command;
        source_expression = TrimText(text.substr(0, pipe));
        target = TrimText(after.substr(7));
        return true;
    }

    if (!StartsKeyword(text, "getline")) return false;
    std::string remainder = TrimText(text.substr(7));
    size_t redirection = std::string::npos;
    depth = 0;
    quote = '\0';
    for (size_t i = 0; i < remainder.size(); ++i) {
        const char c = remainder[i];
        if (quote) {
            if (c == quote && (i == 0 || remainder[i - 1] != '\\')) quote = '\0';
            continue;
        }
        if (c == '"' || c == '\'') { quote = c; continue; }
        if (c == '(' || c == '[') ++depth;
        else if ((c == ')' || c == ']') && depth > 0) --depth;
        else if (depth == 0 && c == '<') { redirection = i; break; }
    }
    if (redirection != std::string::npos) {
        target = TrimText(remainder.substr(0, redirection));
        source = RecordContext::GetlineSource::File;
        source_expression = TrimText(remainder.substr(redirection + 1));
        if (source_expression.empty()) return false;
    } else {
        target = remainder;
    }
    return true;
}

size_t FindTopLevelConcatenation(const std::string& expression) {
    int depth = 0;
    char quote = '\0';
    for (size_t i = 0; i + 1 < expression.size(); ++i) {
        const char c = expression[i];
        if (quote) {
            if (c == quote && expression[i - 1] != '\\') quote = '\0';
            continue;
        }
        if (c == '"' || c == '\'') { quote = c; continue; }
        if (c == '(' || c == '[') ++depth;
        else if ((c == ')' || c == ']') && depth > 0) --depth;
        else if (i > 0 && depth == 0 && std::isspace(static_cast<unsigned char>(c)) &&
                 !std::isspace(static_cast<unsigned char>(expression[i - 1]))) {
            size_t next = i;
            while (next < expression.size() && std::isspace(static_cast<unsigned char>(expression[next]))) ++next;
            if (next < expression.size() && expression[i - 1] != '+' && expression[i - 1] != '-' &&
                expression[i - 1] != '*' && expression[i - 1] != '/' && expression[i - 1] != '%' &&
                expression[i - 1] != '=' && expression[i - 1] != '<' && expression[i - 1] != '>' &&
                expression[next] != '+' && expression[next] != '-' && expression[next] != '*' &&
                expression[next] != '/' && expression[next] != '%' && expression[next] != '=') return i;
        }
    }
    return std::string::npos;
}

size_t FindAssignment(const std::string& text) {
    int depth = 0;
    char quote = '\0';
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (quote) {
            if (c == quote && (i == 0 || text[i - 1] != '\\')) quote = '\0';
            continue;
        }
        if (c == '"' || c == '\'') { quote = c; continue; }
        if (c == '(' || c == '[') ++depth;
        else if ((c == ')' || c == ']') && depth > 0) --depth;
        else if (depth == 0 && c == '=') {
            const char before = i ? text[i - 1] : '\0';
            const char after = i + 1 < text.size() ? text[i + 1] : '\0';
            if (before != '=' && before != '!' && before != '<' && before != '>' &&
                before != '+' && before != '-' && after != '=') return i;
        }
    }
    return std::string::npos;
}

std::pair<size_t, std::string> FindTopLevelComparison(const std::string& text) {
    int depth = 0;
    char quote = '\0';
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (quote) {
            if (c == quote && (i == 0 || text[i - 1] != '\\')) quote = '\0';
            continue;
        }
        if (c == '"' || c == '\'') { quote = c; continue; }
        if (c == '(' || c == '[') ++depth;
        else if ((c == ')' || c == ']') && depth > 0) --depth;
        else if (depth == 0) {
            for (const std::string& op : {"!~", "==", "!=", ">=", "<=", ">", "<", "~"}) {
                if (text.compare(i, op.size(), op) == 0) return {i, op};
            }
        }
    }
    return {std::string::npos, ""};
}
}

size_t Evaluator::find_top_level_operator(const std::string& expression, const std::string& op) {
    int depth = 0;
    char quote = '\0';
    for (size_t i = 0; i + op.size() <= expression.size(); ++i) {
        char ch = expression[i];
        if (quote != '\0') {
            if (ch == quote) {
                size_t backslashes = 0;
                size_t k = i;
                while (k > 0 && expression[k - 1] == '\\') { ++backslashes; --k; }
                if ((backslashes % 2) == 0) quote = '\0';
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

std::string Evaluator::trim(const std::string& s) {
    auto start = std::find_if_not(s.begin(), s.end(), [](int c){ return std::isspace(c); });
    auto end = std::find_if_not(s.rbegin(), s.rend(), [](int c){ return std::isspace(c); }).base();
    return (end <= start ? std::string() : std::string(start, end));
}

bool Evaluator::is_numeric_str(const std::string& s, double& out_val) {
    if (s.empty()) return false;
    try {
        size_t p = 0;
        out_val = static_cast<double>(std::stold(s, &p));
        while (p < s.size() && std::isspace(static_cast<unsigned char>(s[p]))) p++;
        return p == s.size();
    } catch (...) {
        return false;
    }
}

std::string Evaluator::interpolate_segment(const std::string& seg, const RecordContext& ctx) {
    std::string s = trim(seg);
    if (s.empty()) return "";
    if (!s.empty() && s[0] == '`') s.erase(0, 1);

    if (s.size() >= 2 && ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\''))) {
        std::string content = s.substr(1, s.size() - 2);
        while (content.size() >= 2 && ((content.front() == '"' && content.back() == '"') || (content.front() == '\'' && content.back() == '\''))) {
            content = content.substr(1, content.size() - 2);
        }
        std::string unescaped;
        for (size_t k = 0; k < content.size(); ++k) {
            if (content[k] == '\\' && k + 1 < content.size()) {
                char nxt = content[k + 1];
                if (nxt == '"' || nxt == '\'' || nxt == '\\') {
                    unescaped += nxt;
                    ++k;
                } else if (nxt == 'n') {
                    unescaped += '\n';
                    ++k;
                } else if (nxt == 't') {
                    unescaped += '\t';
                    ++k;
                } else {
                    unescaped += content[k];
                }
            } else {
                unescaped += content[k];
            }
        }
        return unescaped;
    }

    if (s == "NR" || s == "NF" || s == "FNR" || s == "FILENAME" || s == "FS" || s == "OFS" ||
        (s.size() > 1 && s[0] == '$') || (s.size() > 1 && s[0] == '.')) {
        return ctx.resolve(s).to_string();
    }

    std::string result;
    size_t i = 0;
    while (i < s.size()) {
        if (s[i] == '$' || s[i] == '.') {
            size_t start = i++;
            if (s[start] == '$' && i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) {
                while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
            } else {
                while (i < s.size() && (std::isalnum(static_cast<unsigned char>(s[i])) || s[i] == '_' || s[i] == '.' || s[i] == '[' || s[i] == ']')) ++i;
            }
            std::string symbol = s.substr(start, i - start);
            result += ctx.resolve(symbol).to_string();
        } else if (s[i] == '\\' && i + 1 < s.size()) {
            i++;
            if (s[i] == 't') result += '\t';
            else if (s[i] == 'n') result += '\n';
            else if (s[i] == 'r') result += '\r';
            else result += s[i];
            i++;
        } else {
            result += s[i++];
        }
    }
    return result;
}

bool Evaluator::eval_condition(const std::string& cond, RecordContext& ctx) const {
    if (cond.empty()) return true;

    std::string trimmed = trim(cond);
    while (trimmed.size() >= 2 && trimmed.front() == '(' && trimmed.back() == ')') {
        int depth = 0;
        bool balanced = true;
        char quote = '\0';
        for (size_t i = 0; i < trimmed.size() - 1; ++i) {
            char ch = trimmed[i];
            if (quote != '\0') {
                if (ch == quote) {
                    size_t backslashes = 0;
                    size_t k = i;
                    while (k > 0 && trimmed[k - 1] == '\\') { ++backslashes; --k; }
                    if ((backslashes % 2) == 0) quote = '\0';
                }
                continue;
            }
            if (ch == '\'' || ch == '"') quote = ch;
            else if (ch == '(') ++depth;
            else if (ch == ')' && --depth == 0) { balanced = false; break; }
        }
        if (!balanced || depth != 1 || quote != '\0') break;
        trimmed = trim(trimmed.substr(1, trimmed.size() - 2));
    }

    if (trimmed.size() >= 2 && trimmed.front() == '/' && trimmed.back() == '/') {
        std::regex re;
        std::regex::flag_type flags = std::regex::ECMAScript;
        if (ctx.opts && ctx.opts->ignore_case) flags |= std::regex::icase;
        return AwkSafe::CompileAwkRegex(trimmed.substr(1, trimmed.size() - 2), re, flags) &&
            std::regex_search(ctx.raw_line, re);
    }

    // Split only outside quoted strings and parenthesized expressions.
    size_t or_pos = find_top_level_operator(trimmed, "||");
    if (or_pos != std::string::npos) {
        return eval_condition(trimmed.substr(0, or_pos), ctx) || eval_condition(trimmed.substr(or_pos + 2), ctx);
    }

    // Logical AND (&&)
    size_t and_pos = find_top_level_operator(trimmed, "&&");
    if (and_pos != std::string::npos) {
        return eval_condition(trimmed.substr(0, and_pos), ctx) && eval_condition(trimmed.substr(and_pos + 2), ctx);
    }

    // Negation (!)
    if (!trimmed.empty() && trimmed.front() == '!') {
        return !eval_condition(trimmed.substr(1), ctx);
    }

    // Comparison Operators
    const auto comparison = FindTopLevelComparison(trimmed);
    if (comparison.first != std::string::npos) {
        std::string lhs_str = trim(trimmed.substr(0, comparison.first));
        std::string op = comparison.second;
        std::string rhs_str = trim(trimmed.substr(comparison.first + op.size()));

        Value lhs = eval_expression(lhs_str, ctx);
        Value rhs = eval_expression(rhs_str, ctx);

        double l_num = 0.0, r_num = 0.0;
        bool l_is_num = is_numeric_str(lhs.to_string(), l_num);
        bool r_is_num = is_numeric_str(rhs.to_string(), r_num);
        const bool exact_integer_compare = ctx.opts && ctx.opts->bignum_mode &&
            IsIntegerText(lhs) && IsIntegerText(rhs);
        const int integer_order = exact_integer_compare ? BigCompare(lhs.to_string(), rhs.to_string()) : 0;

        if (op == "==") {
            return exact_integer_compare ? integer_order == 0 :
                ((l_is_num && r_is_num) ? (l_num == r_num) : (lhs.to_string() == rhs.to_string()));
        }
        if (op == "!=") {
            return exact_integer_compare ? integer_order != 0 :
                ((l_is_num && r_is_num) ? (l_num != r_num) : (lhs.to_string() != rhs.to_string()));
        }
        if (op == "~" || op == "!~") {
            std::regex::flag_type flags = std::regex::ECMAScript;
            if (ctx.opts && ctx.opts->ignore_case) flags |= std::regex::icase;
            static std::unordered_map<std::string, std::regex> regex_cache;
            std::string pat = rhs.to_string();
            if (pat.size() >= 2 && pat.front() == '/' && pat.back() == '/') {
                pat = pat.substr(1, pat.size() - 2);
            }
            std::string cache_key = (ctx.opts && ctx.opts->ignore_case ? "i:" : "s:") + pat;
            auto cached = regex_cache.find(cache_key);
            if (cached == regex_cache.end()) {
                std::regex new_re;
                if (!AwkSafe::CompileAwkRegex(pat, new_re, flags)) {
                    if (ctx.opts && ctx.opts->lint_mode) {
                        std::cerr << "awk: warning: invalid regular expression at record "
                                  << ctx.NR << ": " << pat << "\n";
                    }
                    return false;
                }
                cached = regex_cache.emplace(cache_key, std::move(new_re)).first;
            }
            bool matched = std::regex_search(lhs.to_string(), cached->second);
            return (op == "~") ? matched : !matched;
        }

        if (exact_integer_compare) {
            if (op == "<") return integer_order < 0;
            if (op == "<=") return integer_order <= 0;
            if (op == ">") return integer_order > 0;
            if (op == ">=") return integer_order >= 0;
        } else if (l_is_num && r_is_num) {
            if (op == "<")  return l_num < r_num;
            if (op == "<=") return l_num <= r_num;
            if (op == ">")  return l_num > r_num;
            if (op == ">=") return l_num >= r_num;
        } else {
            if (op == "<")  return lhs.to_string() < rhs.to_string();
            if (op == "<=") return lhs.to_string() <= rhs.to_string();
            if (op == ">")  return lhs.to_string() > rhs.to_string();
            if (op == ">=") return lhs.to_string() >= rhs.to_string();
        }
    }
    if (find_top_level_operator(trimmed, "==") != std::string::npos ||
        find_top_level_operator(trimmed, "!=") != std::string::npos ||
        find_top_level_operator(trimmed, ">") != std::string::npos ||
        find_top_level_operator(trimmed, "<") != std::string::npos ||
        find_top_level_operator(trimmed, "~") != std::string::npos) {
        throw std::runtime_error("malformed comparison expression");
    }

    return eval_expression(trimmed, ctx).to_bool();
}

bool Evaluator::eval_pattern(const std::string& pattern, size_t rule_index,
                             RecordContext& ctx) const {
    const std::string text = trim(pattern);
    if (ctx.range_active.size() <= rule_index) ctx.range_active.resize(rule_index + 1, false);

    int depth = 0;
    char quote = '\0';
    size_t comma = std::string::npos;
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (quote) {
            if (c == quote && (i == 0 || text[i - 1] != '\\')) quote = '\0';
            continue;
        }
        if (c == '"' || c == '\'') { quote = c; continue; }
        if (c == '(' || c == '[') ++depth;
        else if ((c == ')' || c == ']') && depth > 0) --depth;
        else if (depth == 0 && c == ',') { comma = i; break; }
    }
    if (comma == std::string::npos) return eval_condition(text, ctx);

    if (!ctx.range_active[rule_index]) {
        if (!eval_condition(trim(text.substr(0, comma)), ctx)) return false;
        ctx.range_active[rule_index] = true;
        return true;
    }
    const bool end = eval_condition(trim(text.substr(comma + 1)), ctx);
    if (end) ctx.range_active[rule_index] = false;
    return true;
}

std::string Evaluator::interpolate(const std::string& fmt, const RecordContext& ctx) const {
    if (fmt.empty()) return ctx.raw_line;

    std::vector<std::string> parts;
    std::string current;
    char in_quote = '\0';
    for (size_t i = 0; i < fmt.size(); ++i) {
        char c = fmt[i];
        if (in_quote) {
            if (c == in_quote && (i == 0 || fmt[i - 1] != '\\')) in_quote = '\0';
            current += c;
        } else if (c == '"' || c == '\'') {
            in_quote = c;
            current += c;
        } else if (c == ',') {
            parts.push_back(trim(current));
            current.clear();
        } else {
            current += c;
        }
    }
    if (!current.empty() || !parts.empty()) {
        parts.push_back(trim(current));
    }

    std::string ofs = ctx.resolve("OFS").to_string();

    if (parts.size() > 1) {
        std::string out;
        for (size_t p = 0; p < parts.size(); ++p) {
            if (p > 0) out += ofs;
            out += interpolate_segment(parts[p], ctx);
        }
        return out;
    }

    return interpolate_segment(fmt, ctx);
}

static std::string JsonStringifyHelper(const Value& val) {
    if (val.type == Value::NIL) return "null";
    if (val.type == Value::BOOL) return std::get<bool>(val.data) ? "true" : "false";
    if (val.type == Value::NUMBER) {
        long double d = std::get<long double>(val.data);
        if (d == static_cast<long long>(d)) return std::to_string(static_cast<long long>(d));
        std::ostringstream ss;
        ss << std::setprecision(10) << d;
        return ss.str();
    }
    if (val.type == Value::BIGINT) return std::get<std::string>(val.data);
    if (val.type == Value::STRING) return "\"" + StringUtils::JsonEscape(std::get<std::string>(val.data)) + "\"";
    if (val.type == Value::ARRAY) {
        std::string out = "[";
        const auto& arr = std::get<Array>(val.data);
        for (size_t i = 0; i < arr.size(); ++i) {
            if (i > 0) out += ", ";
            out += JsonStringifyHelper(arr[i]);
        }
        return out + "]";
    }
    if (val.type == Value::OBJECT) {
        std::string out = "{";
        const auto& obj = std::get<Object>(val.data);
        size_t idx = 0;
        for (const auto& [k, v] : obj) {
            if (idx++ > 0) out += ", ";
            out += "\"" + StringUtils::JsonEscape(k) + "\": " + JsonStringifyHelper(v);
        }
        return out + "}";
    }
    return "null";
}

static std::string FormatBigDecimal(const std::string& format, const std::string& value) {
    bool left = format.find('-') != std::string::npos;
    bool plus = format.find('+') != std::string::npos;
    bool space = format.find(' ') != std::string::npos;
    bool zero = false;
    bool negative = !value.empty() && value[0] == '-';
    std::string digits = negative ? value.substr(1) : value;
    size_t width = 0, precision = 0;
    bool have_precision = false;
    size_t at = 1;
    while (at < format.size() &&
           (format[at] == '-' || format[at] == '+' || format[at] == ' ' ||
            format[at] == '#' || format[at] == '0')) {
        if (format[at] == '-') left = true;
        else if (format[at] == '+') plus = true;
        else if (format[at] == ' ') space = true;
        else if (format[at] == '0') zero = true;
        ++at;
    }
    size_t field_start = at;
    while (at < format.size() && std::isdigit(static_cast<unsigned char>(format[at]))) ++at;
    if (field_start != at) width = static_cast<size_t>(std::stoull(format.substr(field_start, at - field_start)));
    if (at < format.size() && format[at] == '.') {
        have_precision = true;
        const size_t precision_start = ++at;
        while (at < format.size() && std::isdigit(static_cast<unsigned char>(format[at]))) ++at;
        if (at != precision_start) precision = static_cast<size_t>(std::stoull(format.substr(precision_start, at - precision_start)));
    }
    if (have_precision && precision == 0 && digits == "0") digits.clear();
    if (digits.size() < precision) digits.insert(0, precision - digits.size(), '0');
    std::string sign = negative ? "-" : (plus ? "+" : (space ? " " : ""));
    if (have_precision) zero = false;
    const size_t padding = width > sign.size() + digits.size() ? width - sign.size() - digits.size() : 0;
    if (left) return sign + digits + std::string(padding, ' ');
    if (zero) return sign + std::string(padding, '0') + digits;
    return std::string(padding, ' ') + sign + digits;
}

static std::string SprintfFormat(const std::string& fmt, const std::vector<Value>& args) {
    std::string out;
    size_t arg_idx = 0;
    for (size_t i = 0; i < fmt.size(); ++i) {
        if (fmt[i] == '%' && i + 1 < fmt.size()) {
            if (fmt[i + 1] == '%') {
                out += '%';
                ++i;
                continue;
            }
            size_t j = i + 1;
            while (j < fmt.size() && (std::isdigit(static_cast<unsigned char>(fmt[j])) || fmt[j] == '-' || fmt[j] == '+' || fmt[j] == '.' || fmt[j] == ' ' || fmt[j] == '#' || fmt[j] == '0')) {
                j++;
            }
            if (j < fmt.size()) {
                char spec = fmt[j];
                std::string sub_fmt = fmt.substr(i, j - i + 1);
                if (arg_idx < args.size()) {
                    const Value& v = args[arg_idx++];
                    if (sub_fmt.find('*') != std::string::npos || spec == 'n') {
                        throw std::runtime_error("unsafe printf conversion");
                    }
                    for (size_t digit = 1; digit < sub_fmt.size() - 1;) {
                        if (!std::isdigit(static_cast<unsigned char>(sub_fmt[digit]))) { ++digit; continue; }
                        const size_t begin = digit;
                        while (digit < sub_fmt.size() - 1 &&
                               std::isdigit(static_cast<unsigned char>(sub_fmt[digit]))) ++digit;
                        try {
                            if (std::stoull(sub_fmt.substr(begin, digit - begin)) > 1000000ULL) {
                                throw std::runtime_error("printf width or precision exceeds limit");
                            }
                        } catch (const std::invalid_argument&) {
                            throw std::runtime_error("invalid printf width or precision");
                        } catch (const std::out_of_range&) {
                            throw std::runtime_error("printf width or precision exceeds limit");
                        }
                    }
                    std::string native_fmt = sub_fmt;
                    int needed = -1;
                    std::vector<char> buf(256);
                    if (spec == 's') {
                        const std::string text = v.to_string();
                        needed = std::snprintf(buf.data(), buf.size(), native_fmt.c_str(), text.c_str());
                        if (needed >= static_cast<int>(buf.size())) {
                            buf.resize(static_cast<size_t>(needed) + 1);
                            needed = std::snprintf(buf.data(), buf.size(), native_fmt.c_str(), text.c_str());
                        }
                    } else if (spec == 'd' || spec == 'i' || spec == 'u' || spec == 'o' ||
                               spec == 'x' || spec == 'X') {
                        if (v.type == Value::BIGINT && (spec == 'd' || spec == 'i')) {
                            out += FormatBigDecimal(sub_fmt, std::get<std::string>(v.data));
                            i = j;
                            continue;
                        }
                        if (spec != 'u' && spec != 'o' && spec != 'x' && spec != 'X') {
                            native_fmt.insert(native_fmt.size() - 1, "ll");
                            needed = std::snprintf(buf.data(), buf.size(), native_fmt.c_str(),
                                                   static_cast<long long>(v.to_number()));
                            if (needed >= static_cast<int>(buf.size())) {
                                buf.resize(static_cast<size_t>(needed) + 1);
                                needed = std::snprintf(buf.data(), buf.size(), native_fmt.c_str(),
                                                       static_cast<long long>(v.to_number()));
                            }
                        } else {
                            native_fmt.insert(native_fmt.size() - 1, "ll");
                            needed = std::snprintf(buf.data(), buf.size(), native_fmt.c_str(),
                                                   static_cast<unsigned long long>(v.to_number()));
                            if (needed >= static_cast<int>(buf.size())) {
                                buf.resize(static_cast<size_t>(needed) + 1);
                                needed = std::snprintf(buf.data(), buf.size(), native_fmt.c_str(),
                                                       static_cast<unsigned long long>(v.to_number()));
                            }
                        }
                    } else if (spec == 'f' || spec == 'F' || spec == 'g' || spec == 'G' ||
                               spec == 'e' || spec == 'E' || spec == 'a' || spec == 'A') {
                        native_fmt.insert(native_fmt.size() - 1, "L");
                        needed = std::snprintf(buf.data(), buf.size(), native_fmt.c_str(), v.to_number());
                        if (needed >= static_cast<int>(buf.size())) {
                            buf.resize(static_cast<size_t>(needed) + 1);
                            needed = std::snprintf(buf.data(), buf.size(), native_fmt.c_str(), v.to_number());
                        }
                    } else if (spec == 'c') {
                        needed = std::snprintf(buf.data(), buf.size(), native_fmt.c_str(),
                                               static_cast<unsigned int>(v.to_number()));
                        if (needed >= static_cast<int>(buf.size())) {
                            buf.resize(static_cast<size_t>(needed) + 1);
                            needed = std::snprintf(buf.data(), buf.size(), native_fmt.c_str(),
                                                   static_cast<unsigned int>(v.to_number()));
                        }
                    } else {
                        throw std::runtime_error(std::string("unsupported printf conversion %") + spec);
                    }
                    if (needed < 0 || static_cast<size_t>(needed) > 16U * 1024U * 1024U) {
                        throw std::runtime_error("printf result exceeds output limit");
                    }
                    out.append(buf.data(), static_cast<size_t>(needed));
                } else {
                    throw std::runtime_error("too few arguments for printf");
                }
                i = j;
                continue;
            }
        }
        out += fmt[i];
    }
    return out;
}

static std::vector<std::string> SplitArgs(const std::string& arg_str) {
    std::vector<std::string> args;
    std::string cur;
    int depth = 0;
    char quote = '\0';
    for (size_t i = 0; i < arg_str.size(); ++i) {
        char c = arg_str[i];
        if (quote != '\0') {
            if (c == quote && (i == 0 || arg_str[i - 1] != '\\')) quote = '\0';
            cur += c;
            continue;
        }
        if (c == '"' || c == '\'') { quote = c; cur += c; continue; }
        if (c == '(' || c == '[' || c == '{') { depth++; cur += c; continue; }
        if (c == ')' || c == ']' || c == '}') { depth--; cur += c; continue; }
        if (c == ',' && depth == 0) {
            args.push_back(cur);
            cur.clear();
            continue;
        }
        cur += c;
    }
    if (!cur.empty()) args.push_back(cur);
    return args;
}

static bool ExtractOutputTarget(std::string& arguments, std::string& destination,
                                bool& append, bool& pipe) {
    int depth = 0;
    char quote = '\0';
    size_t operator_at = std::string::npos;
    size_t operator_size = 0;
    for (size_t i = 0; i < arguments.size(); ++i) {
        const char c = arguments[i];
        if (quote) {
            if (c == quote && (i == 0 || arguments[i - 1] != '\\')) quote = '\0';
            continue;
        }
        if (c == '"' || c == '\'') { quote = c; continue; }
        if (c == '(' || c == '[') ++depth;
        else if ((c == ')' || c == ']') && depth > 0) --depth;
        else if (depth == 0 && c == '|') {
            if ((i > 0 && arguments[i - 1] == '|') ||
                (i + 1 < arguments.size() && arguments[i + 1] == '|')) continue;
            operator_at = i;
            operator_size = 1;
            append = false;
            pipe = true;
        } else if (depth == 0 && c == '>' &&
                   (i == 0 || (arguments[i - 1] != '>' && arguments[i - 1] != '=' &&
                               arguments[i - 1] != '<' && arguments[i - 1] != '!'))) {
            operator_at = i;
            operator_size = 1 + (i + 1 < arguments.size() && arguments[i + 1] == '>' ? 1U : 0U);
            append = operator_size == 2;
            pipe = false;
        }
    }
    if (operator_at == std::string::npos) return false;
    destination = TrimText(arguments.substr(operator_at + operator_size));
    arguments = TrimText(arguments.substr(0, operator_at));
    if (destination.empty()) throw std::runtime_error("output redirection has no destination");
    return true;
}

static bool HasTopLevelComma(const std::string& text) {
    int depth = 0;
    char quote = '\0';
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (quote) {
            if (c == quote && (i == 0 || text[i - 1] != '\\')) quote = '\0';
        } else if (c == '"' || c == '\'') quote = c;
        else if (c == '(' || c == '[' || c == '{') ++depth;
        else if ((c == ')' || c == ']' || c == '}') && depth > 0) --depth;
        else if (c == ',' && depth == 0) return true;
    }
    return false;
}

static bool ParameterUsedAsArray(const std::string& body, const std::string& parameter) {
    size_t at = body.find(parameter);
    while (at != std::string::npos) {
        const bool before = at == 0 ||
            !(std::isalnum(static_cast<unsigned char>(body[at - 1])) || body[at - 1] == '_');
        const size_t after = at + parameter.size();
        size_t bracket = after;
        while (bracket < body.size() && std::isspace(static_cast<unsigned char>(body[bracket]))) ++bracket;
        if (before && bracket < body.size() && body[bracket] == '[') return true;
        if (before && bracket + 4 <= body.size() &&
            body.substr(bracket, 4) == " in ") return true;
        at = body.find(parameter, after);
    }
    return false;
}

Value Evaluator::eval_expression(const std::string& expr_in, RecordContext& ctx) const {
    std::string s = trim(expr_in);
    if (s.empty()) return Value("");

    // Strip outer parentheses if balanced
    while (s.size() >= 2 && s.front() == '(' && s.back() == ')') {
        int depth = 0;
        bool balanced = true;
        char quote = '\0';
        for (size_t i = 0; i < s.size() - 1; ++i) {
            char ch = s[i];
            if (quote != '\0') {
                if (ch == quote && (i == 0 || s[i - 1] != '\\')) quote = '\0';
                continue;
            }
            if (ch == '\'' || ch == '"') quote = ch;
            else if (ch == '(') ++depth;
            else if (ch == ')' && --depth == 0) { balanced = false; break; }
        }
        if (!balanced || depth != 1 || quote != '\0') break;
        s = trim(s.substr(1, s.size() - 2));
    }

    {
        std::string variable, source_expression;
        RecordContext::GetlineSource source = RecordContext::GetlineSource::Current;
        if (TryParseGetline(s, variable, source, source_expression)) {
            const std::string resolved_source = source == RecordContext::GetlineSource::Current
                ? "" : eval_expression(source_expression, ctx).to_string();
            return Value(static_cast<double>(ctx.getline_next(variable, source, resolved_source)));
        }
    }

    const size_t ternary = find_top_level_operator(s, "?");
    if (ternary != std::string::npos) {
        const size_t colon = Evaluator::find_top_level_operator(s.substr(ternary + 1), ":");
        if (colon == std::string::npos) throw std::runtime_error("malformed ternary expression");
        const size_t absolute_colon = ternary + 1 + colon;
        return eval_condition(s.substr(0, ternary), ctx)
            ? eval_expression(s.substr(ternary + 1, absolute_colon - ternary - 1), ctx)
            : eval_expression(s.substr(absolute_colon + 1), ctx);
    }
    for (const std::string& op : {"||", "&&", "==", "!=", "<=", ">=", "~", "!~", "<", ">"}) {
        if (find_top_level_operator(s, op) != std::string::npos) {
            return Value(eval_condition(s, ctx));
        }
    }
    if (s.size() >= 2 && s.front() == '/' && s.back() == '/') return Value(s);

    // Built-in Function Calls: fname(...)
    size_t f_paren = s.find('(');
    if (f_paren != std::string::npos && s.back() == ')') {
        std::string fname = trim(s.substr(0, f_paren));
        std::string inner = s.substr(f_paren + 1, s.size() - f_paren - 2);
        std::vector<std::string> args = SplitArgs(inner);

        auto user_function = ctx.opts ? ctx.opts->functions.find(fname) : std::map<std::string, AwkFunction>::const_iterator();
        if (ctx.opts && user_function != ctx.opts->functions.end()) {
            std::vector<Value> values;
            std::vector<Value*> references(args.size(), nullptr);
            values.reserve(args.size());
            for (size_t argument_index = 0; argument_index < args.size(); ++argument_index) {
                const std::string& argument = args[argument_index];
                values.push_back(eval_expression(argument, ctx));
                if (values.back().type == Value::OBJECT) {
                    references[argument_index] = ctx.find_var(trim(argument));
                } else if (argument_index < user_function->second.parameters.size() &&
                           ParameterUsedAsArray(user_function->second.body,
                                                user_function->second.parameters[argument_index])) {
                    const std::string candidate = trim(argument);
                    const bool identifier = !candidate.empty() &&
                        (std::isalpha(static_cast<unsigned char>(candidate[0])) || candidate[0] == '_') &&
                        candidate.find_first_not_of(
                            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_0123456789_") == std::string::npos;
                    if (identifier) references[argument_index] = ctx.ensure_var(candidate);
                }
            }
            if (values.size() > user_function->second.parameters.size()) {
                throw std::runtime_error("too many arguments to function '" + fname + "'");
            }
            ctx.push_scope();
            try {
                for (size_t parameter_index = 0;
                     parameter_index < user_function->second.parameters.size();
                     ++parameter_index) {
                    const std::string& parameter = user_function->second.parameters[parameter_index];
                    if (parameter_index < references.size() && references[parameter_index]) {
                        ctx.bind_alias(parameter, references[parameter_index]);
                    } else {
                        ctx.set_local_var(parameter,
                                          parameter_index < values.size() ? values[parameter_index] : Value(""));
                    }
                }
                execute_action(user_function->second.body, ctx);
                Value result = ctx.return_requested ? ctx.return_value : Value("");
                ctx.return_requested = false;
                ctx.return_value = Value();
                ctx.pop_scope();
                return result;
            } catch (...) {
                ctx.return_requested = false;
                ctx.return_value = Value();
                ctx.pop_scope();
                throw;
            }
        }

        if (fname == "length") {
            std::string target = args.empty() ? ctx.raw_line : eval_expression(args[0], ctx).to_string();
            if (ctx.opts && ctx.opts->raw_bytes) {
                return Value(static_cast<double>(target.size()));
            }
            return Value(static_cast<double>(StringUtils::Utf8Length(target)));
        }
        if (fname == "substr") {
            if (!args.empty()) {
                std::string target = eval_expression(args[0], ctx).to_string();
                size_t start_1 = args.size() > 1 ? static_cast<size_t>(std::max(1.0L, eval_expression(args[1], ctx).to_number())) : 1;
                size_t length = args.size() > 2 ? static_cast<size_t>(std::max(0.0L, eval_expression(args[2], ctx).to_number())) : std::string::npos;
                if (ctx.opts && ctx.opts->raw_bytes) {
                    size_t s0 = (start_1 > 0) ? start_1 - 1 : 0;
                    return Value(s0 < target.size() ? target.substr(s0, length) : "");
                }
                return Value(StringUtils::Utf8Substr(target, start_1, length));
            }
            return Value("");
        }
        if (fname == "json_parse") {
            std::string json_str = args.empty() ? ctx.raw_line : eval_expression(args[0], ctx).to_string();
            MiniJsonParser parser(json_str);
            return parser.parse_value();
        }
        if (fname == "json_stringify") {
            Value val = args.empty() ? ctx.parsed_obj : eval_expression(args[0], ctx);
            return Value(JsonStringifyHelper(val));
        }
        if (fname == "tolower") {
            std::string t = args.empty() ? ctx.raw_line : eval_expression(args[0], ctx).to_string();
            for (char& c : t) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return Value(t);
        }
        if (fname == "toupper") {
            std::string t = args.empty() ? ctx.raw_line : eval_expression(args[0], ctx).to_string();
            for (char& c : t) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            return Value(t);
        }
        if (fname == "index" && args.size() >= 2) {
            const std::string target = eval_expression(args[0], ctx).to_string();
            const std::string needle = eval_expression(args[1], ctx).to_string();
            const size_t pos = target.find(needle);
            return Value(static_cast<long double>(pos == std::string::npos ? 0 : pos + 1));
        }
        if (fname == "int") {
            const Value value = args.empty() ? Value(0.0L) : eval_expression(args[0], ctx);
            if (ctx.opts && ctx.opts->bignum_mode && IsIntegerText(value)) {
                return Value::big_integer(value.to_string());
            }
            return Value(std::trunc(value.to_number()));
        }
        if (fname == "sqrt" || fname == "sin" || fname == "cos" || fname == "tan" ||
            fname == "log" || fname == "exp" || fname == "atan2") {
            const long double x = args.empty() ? 0.0L : eval_expression(args[0], ctx).to_number();
            if (fname == "sqrt") return Value(std::sqrt(x));
            if (fname == "sin") return Value(std::sin(x));
            if (fname == "cos") return Value(std::cos(x));
            if (fname == "tan") return Value(std::tan(x));
            if (fname == "log") return Value(std::log(x));
            if (fname == "exp") return Value(std::exp(x));
            if (args.size() < 2) return Value(0.0L);
            return Value(std::atan2(x, eval_expression(args[1], ctx).to_number()));
        }
        if (fname == "sprintf") {
            if (args.empty()) return Value("");
            std::string fmt = eval_expression(args[0], ctx).to_string();
            std::vector<Value> vargs;
            for (size_t a = 1; a < args.size(); ++a) {
                vargs.push_back(eval_expression(args[a], ctx));
            }

            return Value(SprintfFormat(fmt, vargs));
        }
        if (fname == "close") {
            return Value(args.size() == 1 &&
                             ctx.close_destination(eval_expression(args[0], ctx).to_string())
                         ? 0.0L : -1.0L);
        }
        if (fname == "collect") {
            if (!args.empty()) {
                ctx.collect_val(eval_expression(args[0], ctx).to_number());
            }
            return Value(ctx.get_count());
        }
        if (fname == "sum") return Value(ctx.get_sum());
        if (fname == "min") return Value(ctx.get_min());
        if (fname == "max") return Value(ctx.get_max());
        if (fname == "avg") return Value(ctx.get_avg());
        if (fname == "count") return Value(ctx.get_count());
        if (fname == "match") {
            if (args.size() >= 2) {
                std::string target = eval_expression(args[0], ctx).to_string();
                std::string pattern = eval_expression(args[1], ctx).to_string();
                if (pattern.size() >= 2 && pattern.front() == '/' && pattern.back() == '/') {
                    pattern = pattern.substr(1, pattern.size() - 2);
                }
                std::regex re;
                std::regex::flag_type flags = std::regex::ECMAScript;
                if (ctx.opts && ctx.opts->ignore_case) flags |= std::regex::icase;
                if (AwkSafe::CompileAwkRegex(pattern, re, flags)) {
                    std::smatch m;
                    if (std::regex_search(target, m, re)) {
                        size_t start_pos = m.position(0) + 1; // 1-based index
                        size_t match_len = m.length(0);
                        ctx.set_var("RSTART", Value(static_cast<double>(start_pos)));
                        ctx.set_var("RLENGTH", Value(static_cast<double>(match_len)));

                        if (args.size() >= 3) {
                            std::string arr_name = trim(args[2]);
                            std::vector<std::string> keys;
                            for (size_t i = 0; i < m.size(); ++i) {
                                ctx.set_nested_var(arr_name, {std::to_string(i)}, Value(m[i].str()));
                            }
                            ctx.set_nested_var(arr_name, {"start"}, Value(static_cast<double>(start_pos)));
                            ctx.set_nested_var(arr_name, {"length"}, Value(static_cast<double>(match_len)));
                        }
                        return Value(static_cast<double>(start_pos));
                    }
                } else {
                    if (ctx.opts && ctx.opts->lint_mode) {
                        std::cerr << "awk: warning: line " << ctx.NR << " in " << ctx.FILENAME << ": invalid regex: " << pattern << "\n";
                    }
                }
            }
            ctx.set_var("RSTART", Value(0.0));
            ctx.set_var("RLENGTH", Value(-1.0));
            return Value(0.0);
        }
        if (fname == "split") {
            if (args.size() >= 2) {
                std::string target = eval_expression(args[0], ctx).to_string();
                std::string arr_name = trim(args[1]);
                std::string sep = (args.size() >= 3) ? eval_expression(args[2], ctx).to_string() : (ctx.opts ? ctx.opts->fs : " ");
                std::vector<std::string> parts;
                if (sep == " ") {
                    std::istringstream iss(target);
                    std::string tok;
                    while (iss >> tok) parts.push_back(tok);
                } else if (sep.empty()) {
                    for (char byte : target) parts.emplace_back(1, byte);
                } else {
                    std::regex separator;
                    std::regex::flag_type flags = std::regex::ECMAScript;
                    if (ctx.opts && ctx.opts->ignore_case) flags |= std::regex::icase;
                    if (!AwkSafe::CompileAwkRegex(sep, separator, flags)) {
                        throw std::runtime_error("invalid split separator");
                    }
                    for (std::sregex_token_iterator it(target.begin(), target.end(), separator, -1),
                         end; it != end; ++it) {
                        parts.push_back(it->str());
                    }
                    /*
                    size_t st = 0, en;
                    while ((en = target.find(sep, st)) != std::string::npos) {
                        parts.push_back(target.substr(st, en - st));
                        st = en + sep.length();
                    }
                    parts.push_back(target.substr(st));
                    */
                }
                for (size_t i = 0; i < parts.size(); ++i) {
                    ctx.set_nested_var(arr_name, {std::to_string(i + 1)}, Value(parts[i]));
                }
                return Value(static_cast<double>(parts.size()));
            }
            return Value(0.0);
        }
    }

    if (s[0] == '+') return eval_expression(s.substr(1), ctx);
    if (s[0] == '-') {
        const Value operand = eval_expression(s.substr(1), ctx);
        if (ctx.opts && ctx.opts->bignum_mode && IsIntegerText(operand)) {
            std::string integer = operand.to_string();
            if (!integer.empty() && integer[0] == '-') integer.erase(0, 1);
            else if (integer != "0") integer.insert(integer.begin(), '-');
            return Value::big_integer(integer);
        }
        return Value(-operand.to_number());
    }
    if (s[0] == '!') return Value(!eval_expression(s.substr(1), ctx).to_bool());

    // Binary Operators (+, -, *, /, %)
    // Addition / Subtraction
    size_t add_op = FindLastTopLevel(s, "+");
    size_t sub_op = FindLastTopLevel(s, "-");
    if (add_op != std::string::npos || (sub_op != std::string::npos && sub_op > 0)) {
        size_t op_pos = std::max(add_op != std::string::npos ? add_op : 0,
                                 sub_op != std::string::npos ? sub_op : 0);
        if (op_pos == 0 || op_pos + 1 >= s.size()) throw std::runtime_error("malformed arithmetic expression");
        char op_char = s[op_pos];
        std::string lhs_s = s.substr(0, op_pos);
        std::string rhs_s = s.substr(op_pos + 1);
        const Value lhs = eval_expression(lhs_s, ctx);
        const Value rhs = eval_expression(rhs_s, ctx);
        if (ctx.opts && ctx.opts->bignum_mode && IsIntegerText(lhs) && IsIntegerText(rhs)) {
            std::string right = rhs.to_string();
            if (op_char == '-') {
                if (!right.empty() && right[0] == '-') right.erase(0, 1);
                else if (right != "0") right.insert(right.begin(), '-');
            }
            return Value::big_integer(BigAdd(lhs.to_string(), right));
        }
        long double l = lhs.to_number();
        long double r = rhs.to_number();
        return Value(op_char == '+' ? (l + r) : (l - r));
    }

    // Multiplication / Division / Modulo
    size_t mul_op = FindLastTopLevel(s, "*");
    size_t div_op = FindLastTopLevel(s, "/");
    size_t mod_op = FindLastTopLevel(s, "%");
    if (mul_op != std::string::npos || div_op != std::string::npos || mod_op != std::string::npos) {
        size_t op_pos = std::max(mul_op != std::string::npos ? mul_op : 0,
                                 std::max(div_op != std::string::npos ? div_op : 0,
                                          mod_op != std::string::npos ? mod_op : 0));
        if (op_pos == 0 || op_pos + 1 >= s.size()) throw std::runtime_error("malformed arithmetic expression");
        char op_char = s[op_pos];
        std::string lhs_s = s.substr(0, op_pos);
        std::string rhs_s = s.substr(op_pos + 1);
        const Value lhs = eval_expression(lhs_s, ctx);
        const Value rhs = eval_expression(rhs_s, ctx);
        long double l = lhs.to_number();
        long double r = rhs.to_number();
        if (op_char == '*') {
            if (ctx.opts && ctx.opts->bignum_mode && IsIntegerText(lhs) && IsIntegerText(rhs)) {
                return Value::big_integer(BigMultiply(lhs.to_string(), rhs.to_string()));
            }
            return Value(l * r);
        }
        if (op_char == '/') {
            if (ctx.opts && ctx.opts->bignum_mode && IsIntegerText(lhs) && IsIntegerText(rhs)) {
                if (rhs.to_string() == "0") {
                    throw std::runtime_error("division by zero at line " + std::to_string(ctx.NR) + " in " + ctx.FILENAME);
                }
                const auto division = BigDivide(lhs.to_string(), rhs.to_string());
                if (division.second == "0") return Value::big_integer(division.first);
            }
            if (r == 0.0) {
                throw std::runtime_error("division by zero at line " + std::to_string(ctx.NR) + " in " + ctx.FILENAME);
            }
            return Value(l / r);
        }
        if (op_char == '%') {
            if (ctx.opts && ctx.opts->bignum_mode && IsIntegerText(lhs) && IsIntegerText(rhs)) {
                if (rhs.to_string() == "0") {
                    throw std::runtime_error("division by zero at line " + std::to_string(ctx.NR) + " in " + ctx.FILENAME);
                }
                return Value::big_integer(BigDivide(lhs.to_string(), rhs.to_string()).second);
            }
            if (r == 0.0) {
                throw std::runtime_error("division by zero at line " + std::to_string(ctx.NR) + " in " + ctx.FILENAME);
            }
            return Value(static_cast<double>(static_cast<long long>(l) % static_cast<long long>(r)));
        }
    }

    const size_t pow_op = FindLastTopLevel(s, "^");
    if (pow_op != std::string::npos) {
        if (pow_op == 0 || pow_op + 1 >= s.size()) throw std::runtime_error("malformed exponentiation expression");
        const Value base = eval_expression(s.substr(0, pow_op), ctx);
        const Value exponent = eval_expression(s.substr(pow_op + 1), ctx);
        if (ctx.opts && ctx.opts->bignum_mode && IsIntegerText(base) && IsIntegerText(exponent)) {
            return Value::big_integer(BigPower(base.to_string(), exponent.to_string()));
        }
        return Value(std::pow(base.to_number(), exponent.to_number()));
    }

    const size_t concat = FindTopLevelConcatenation(s);
    if (concat != std::string::npos) {
        return Value(eval_expression(s.substr(0, concat), ctx).to_string() +
                     eval_expression(s.substr(concat), ctx).to_string());
    }

    if (ctx.opts && ctx.opts->non_decimal_data && s.size() > 2 &&
        s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        try {
            size_t used = 0;
            const unsigned long long v = std::stoull(s, &used, 16);
            if (used == s.size()) return Value(static_cast<long double>(v));
        } catch (const std::exception&) {
            throw std::runtime_error("invalid hexadecimal number '" + s + "'");
        }
    }

    return ctx.resolve(s);
}

void Evaluator::execute_action(const std::string& action, RecordContext& ctx) const {
    std::string s = trim(action);
    if (s.empty()) return;

    // Split multiple statements by semicolon or newline
    std::vector<std::string> stmts;
    std::string cur;
    int depth = 0;
    char quote = '\0';
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (quote != '\0') {
            if (c == quote && (i == 0 || s[i - 1] != '\\')) quote = '\0';
            cur += c;
            continue;
        }
        if (c == '"' || c == '\'') { quote = c; cur += c; continue; }
        if (c == '#') {
            const size_t newline = s.find('\n', i);
            if (newline == std::string::npos) {
                i = s.size();
            } else {
                i = newline - 1;
            }
            continue;
        }
        if (c == '{' || c == '(' || c == '[') { depth++; cur += c; continue; }
        if (c == '}' || c == ')' || c == ']') { depth--; cur += c; continue; }
        if ((c == ';' || c == '\n') && depth == 0) {
            std::string t = trim(cur);
            if (!t.empty()) stmts.push_back(t);
            cur.clear();
            continue;
        }
        cur += c;
    }
    if (!trim(cur).empty()) stmts.push_back(trim(cur));

    for (const auto& raw_stmt : stmts) {
        std::string stmt = trim(raw_stmt);
        if (stmt.empty()) continue;
        if (ctx.return_requested) break;

        if (stmt == "return") {
            ctx.return_requested = true;
            ctx.return_value = Value("");
            break;
        }
        if (StartsKeyword(stmt, "return") && stmt.size() > 6) {
            ctx.return_value = eval_expression(stmt.substr(6), ctx);
            ctx.return_requested = true;
            break;
        }
        if (stmt == "next") { ctx.next_requested = true; break; }
        if (stmt == "exit") { ctx.exit_requested = true; ctx.exit_status = 0; break; }
        if (StartsKeyword(stmt, "exit") && stmt.size() > 4) {
            ctx.exit_requested = true;
            ctx.exit_status = static_cast<int>(eval_expression(stmt.substr(4), ctx).to_number());
            break;
        }
        if (stmt == "break") { ctx.break_requested = true; break; }
        if (stmt == "continue") { ctx.continue_requested = true; break; }

        if (StartsKeyword(stmt, "if")) {
            const size_t open = stmt.find('(', 2);
            const size_t close = FindMatching(stmt, open, '(', ')');
            if (open == std::string::npos || close == std::string::npos) {
                throw std::runtime_error("malformed if statement");
            }
            size_t consumed = close + 1;
            const std::string body = StatementBody(stmt, consumed);
            if (eval_condition(stmt.substr(open + 1, close - open - 1), ctx)) {
                execute_action(body, ctx);
            } else {
                const size_t else_pos = stmt.find_first_not_of(" \t\r\n", consumed);
                if (else_pos != std::string::npos && StartsKeyword(stmt.substr(else_pos), "else")) {
                    size_t else_body_pos = else_pos + 4;
                    const std::string else_body = StatementBody(stmt, else_body_pos);
                    execute_action(else_body, ctx);
                }
            }
            continue;
        }

        if (StartsKeyword(stmt, "while")) {
            const size_t open = stmt.find('(', 5);
            const size_t close = FindMatching(stmt, open, '(', ')');
            if (open == std::string::npos || close == std::string::npos) throw std::runtime_error("malformed while statement");
            size_t consumed = close + 1;
            const std::string body = StatementBody(stmt, consumed);
            size_t iterations = 0;
            while (eval_condition(stmt.substr(open + 1, close - open - 1), ctx)) {
                if (++iterations > 1000000) throw std::runtime_error("loop iteration limit exceeded");
                execute_action(body, ctx);
                if (ctx.break_requested) { ctx.break_requested = false; break; }
                if (ctx.continue_requested) ctx.continue_requested = false;
                if (ctx.return_requested || ctx.exit_requested || ctx.next_requested) break;
            }
            if (consumed < stmt.size()) execute_action(stmt.substr(consumed), ctx);
            continue;
        }

        if (StartsKeyword(stmt, "for")) {
            const size_t open = stmt.find('(', 3);
            const size_t close = FindMatching(stmt, open, '(', ')');
            if (open == std::string::npos || close == std::string::npos) throw std::runtime_error("malformed for statement");
            const std::string header = stmt.substr(open + 1, close - open - 1);
            size_t consumed = close + 1;
            const std::string body = StatementBody(stmt, consumed);
            const size_t in_pos = header.find(" in ");
            if (in_pos != std::string::npos) {
                const std::string key_var = trim(header.substr(0, in_pos));
                const std::string arr_name = trim(header.substr(in_pos + 4));
                const Value arr_val = ctx.resolve(arr_name);
                if (arr_val.type == Value::OBJECT) {
                    for (const auto& entry : std::get<Object>(arr_val.data)) {
                        ctx.set_var(key_var, Value(entry.first));
                        execute_action(body, ctx);
                        if (ctx.return_requested || ctx.exit_requested || ctx.next_requested) break;
                        if (ctx.break_requested) { ctx.break_requested = false; break; }
                        ctx.continue_requested = false;
                    }
                } else if (arr_val.type == Value::ARRAY) {
                    for (size_t i = 0; i < std::get<Array>(arr_val.data).size(); ++i) {
                        ctx.set_var(key_var, Value(static_cast<long double>(i)));
                        execute_action(body, ctx);
                        if (ctx.return_requested || ctx.exit_requested || ctx.next_requested) break;
                        if (ctx.break_requested) { ctx.break_requested = false; break; }
                        ctx.continue_requested = false;
                    }
                }
                continue;
            }
            std::vector<std::string> clauses;
            size_t clause_start = 0;
            for (size_t i = 0; i <= header.size(); ++i) {
                if (i == header.size() || header[i] == ';') {
                    clauses.push_back(trim(header.substr(clause_start, i - clause_start)));
                    clause_start = i + 1;
                }
            }
            if (clauses.size() != 3) throw std::runtime_error("for statement requires three clauses");
            execute_action(clauses[0], ctx);
            size_t iterations = 0;
            while (eval_condition(clauses[1], ctx)) {
                if (++iterations > 1000000) throw std::runtime_error("loop iteration limit exceeded");
                execute_action(body, ctx);
                if (ctx.break_requested) { ctx.break_requested = false; break; }
                ctx.continue_requested = false;
                if (ctx.return_requested || ctx.exit_requested || ctx.next_requested) break;
                execute_action(clauses[2], ctx);
            }
            if (consumed < stmt.size()) execute_action(stmt.substr(consumed), ctx);
            continue;
        }

        // Try / Catch block (Suggestion 6)
        if (stmt.rfind("try", 0) == 0) {
            size_t t_l = stmt.find('{');
            size_t t_r = stmt.find('}', t_l);
            size_t c_pos = stmt.find("catch", t_r);
            if (t_l != std::string::npos && t_r != std::string::npos && c_pos != std::string::npos) {
                std::string try_body = stmt.substr(t_l + 1, t_r - t_l - 1);
                std::string catch_hdr = stmt.substr(c_pos + 5);
                size_t p1 = catch_hdr.find('(');
                size_t p2 = catch_hdr.find(')', p1);
                std::string err_var = "err";
                if (p1 != std::string::npos && p2 != std::string::npos) {
                    err_var = trim(catch_hdr.substr(p1 + 1, p2 - p1 - 1));
                }
                size_t c_l = stmt.find('{', c_pos);
                size_t c_r = stmt.rfind('}');
                std::string catch_body = (c_l != std::string::npos && c_r > c_l) ? stmt.substr(c_l + 1, c_r - c_l - 1) : "";

                try {
                    execute_action(try_body, ctx);
                } catch (const std::exception& ex) {
                    ctx.set_var(err_var, Value(ex.what()));
                    execute_action(catch_body, ctx);
                }
                continue;
            }
        }

        // Local variable declaration: local var = expr; or local var; (Suggestion 3)
        if (stmt.rfind("local ", 0) == 0) {
            std::string decl = trim(stmt.substr(6));
            size_t eq = decl.find('=');
            if (eq != std::string::npos) {
                std::string var_name = trim(decl.substr(0, eq));
                Value val = eval_expression(decl.substr(eq + 1), ctx);
                ctx.set_local_var(var_name, val);
            } else {
                ctx.set_local_var(decl, Value(""));
            }
            continue;
        }

        // Variable assignment with increment / decrement
        if (stmt.size() > 2 && (stmt.substr(stmt.size() - 2) == "++" || stmt.substr(stmt.size() - 2) == "--")) {
            bool is_inc = (stmt.substr(stmt.size() - 2) == "++");
            std::string v = trim(stmt.substr(0, stmt.size() - 2));
            const Value current = ctx.resolve(v);
            const bool exact_integer = ctx.opts && ctx.opts->bignum_mode && IsIntegerText(current);
            double cur_val = exact_integer ? 0.0 : current.to_number();
            double new_val = is_inc ? (cur_val + 1.0) : (cur_val - 1.0);
            Value assigned = exact_integer
                ? Value::big_integer(BigAdd(current.to_string(), is_inc ? "1" : "-1"))
                : Value(new_val);

            size_t b_open = v.find('[');
            if (b_open != std::string::npos && v.back() == ']') {
                std::string base = trim(v.substr(0, b_open));
                std::string sub = v.substr(b_open);
                std::vector<std::string> keys;
                size_t p = 0;
                while (p < sub.size() && sub[p] == '[') {
                    size_t cl = sub.find(']', p);
                    if (cl == std::string::npos) break;
                    std::string k_expr = trim(sub.substr(p + 1, cl - p - 1));
                    if (k_expr.size() >= 2 && ((k_expr.front() == '"' && k_expr.back() == '"') || (k_expr.front() == '\'' && k_expr.back() == '\''))) {
                        keys.push_back(k_expr.substr(1, k_expr.size() - 2));
                    } else {
                        keys.push_back(eval_expression(k_expr, ctx).to_string());
                    }
                    p = cl + 1;
                }
                ctx.set_nested_var(base, keys, assigned);
            } else {
                ctx.set_var(v, assigned);
            }
            continue;
        }

        // Variable assignment: += or -=
        size_t plus_eq = find_top_level_operator(stmt, "+=");
        size_t minus_eq = find_top_level_operator(stmt, "-=");
        if (plus_eq != std::string::npos || minus_eq != std::string::npos) {
            size_t op_p = plus_eq != std::string::npos ? plus_eq : minus_eq;
            std::string v = trim(stmt.substr(0, op_p));
            const Value current = ctx.resolve(v);
            const Value rhs_value = eval_expression(stmt.substr(op_p + 2), ctx);
            const bool exact_integer = ctx.opts && ctx.opts->bignum_mode &&
                IsIntegerText(current) && IsIntegerText(rhs_value);
            double rhs = exact_integer ? 0.0 : rhs_value.to_number();
            double cur_val = exact_integer ? 0.0 : current.to_number();
            double new_val = plus_eq != std::string::npos ? (cur_val + rhs) : (cur_val - rhs);
            std::string exact_rhs = rhs_value.to_string();
            if (minus_eq != std::string::npos) {
                if (!exact_rhs.empty() && exact_rhs[0] == '-') exact_rhs.erase(0, 1);
                else if (exact_rhs != "0") exact_rhs.insert(exact_rhs.begin(), '-');
            }
            const Value assigned = exact_integer
                ? Value::big_integer(BigAdd(current.to_string(), exact_rhs))
                : Value(new_val);

            size_t b_open = v.find('[');
            if (b_open != std::string::npos && v.back() == ']') {
                std::string base = trim(v.substr(0, b_open));
                std::string sub = v.substr(b_open);
                std::vector<std::string> keys;
                size_t p = 0;
                while (p < sub.size() && sub[p] == '[') {
                    size_t cl = sub.find(']', p);
                    if (cl == std::string::npos) break;
                    std::string k_expr = trim(sub.substr(p + 1, cl - p - 1));
                    if (k_expr.size() >= 2 && ((k_expr.front() == '"' && k_expr.back() == '"') || (k_expr.front() == '\'' && k_expr.back() == '\''))) {
                        keys.push_back(k_expr.substr(1, k_expr.size() - 2));
                    } else {
                        keys.push_back(eval_expression(k_expr, ctx).to_string());
                    }
                    p = cl + 1;
                }
                ctx.set_nested_var(base, keys, assigned);
            } else {
                ctx.set_var(v, assigned);
            }
            continue;
        }

        // Multi-dimensional assignment: arr[k1][k2] = expr (Suggestion 7)
        const size_t eq_pos = FindAssignment(stmt);
        if (eq_pos != std::string::npos && eq_pos > 0) {
            std::string lhs = trim(stmt.substr(0, eq_pos));
            std::string rhs = trim(stmt.substr(eq_pos + 1));
            if (lhs.empty() || rhs.empty()) throw std::runtime_error("malformed assignment");
            if ((std::isdigit(static_cast<unsigned char>(lhs[0])) || lhs[0] == '"' || lhs[0] == '\'') &&
                lhs[0] != '$') throw std::runtime_error("invalid assignment target '" + lhs + "'");
            Value val = eval_expression(rhs, ctx);

            size_t b_open = lhs.find('[');
            if (b_open != std::string::npos && lhs.back() == ']') {
                std::string base = trim(lhs.substr(0, b_open));
                std::string sub = lhs.substr(b_open);
                std::vector<std::string> keys;
                size_t p = 0;
                while (p < sub.size() && sub[p] == '[') {
                    size_t cl = sub.find(']', p);
                    if (cl == std::string::npos) break;
                    std::string k_expr = trim(sub.substr(p + 1, cl - p - 1));
                    if (k_expr.size() >= 2 && ((k_expr.front() == '"' && k_expr.back() == '"') || (k_expr.front() == '\'' && k_expr.back() == '\''))) {
                        keys.push_back(k_expr.substr(1, k_expr.size() - 2));
                    } else {
                        keys.push_back(eval_expression(k_expr, ctx).to_string());
                    }
                    p = cl + 1;
                }
                ctx.set_nested_var(base, keys, val);
            } else {
                ctx.set_var(lhs, val);
            }
            continue;
        }

        // Printf statement (Improvement 2)
        if (stmt.rfind("printf", 0) == 0 && (stmt.size() == 6 || std::isspace(static_cast<unsigned char>(stmt[6])))) {
            std::string p_args = (stmt.size() > 6) ? trim(stmt.substr(6)) : "";
            std::string destination;
            bool append = false, pipe = false;
            const bool redirected = ExtractOutputTarget(p_args, destination, append, pipe);
            std::vector<std::string> args = SplitArgs(p_args);
            if (!args.empty()) {
                std::string fmt = eval_expression(args[0], ctx).to_string();
                std::vector<Value> vargs;
                for (size_t a = 1; a < args.size(); ++a) {
                    vargs.push_back(eval_expression(args[a], ctx));
                }
                std::string formatted = SprintfFormat(fmt, vargs);
                std::string out;
                for (size_t k = 0; k < formatted.size(); ++k) {
                    if (formatted[k] == '\\' && k + 1 < formatted.size()) {
                        char next = formatted[k + 1];
                        if (next == 'n') { out += '\n'; k++; }
                        else if (next == 't') { out += '\t'; k++; }
                        else if (next == 'r') { out += '\r'; k++; }
                        else if (next == '\\') { out += '\\'; k++; }
                        else out += formatted[k];
                    } else {
                        out += formatted[k];
                    }
                }
                if (redirected) {
                    ctx.write_output(out, eval_expression(destination, ctx).to_string(), append, pipe);
                } else {
                    std::cout << out;
                    std::cout.flush();
                }
            }
            continue;
        }

        // For-in array/object iteration: for (k in arr) { ... } (Improvement 3)
        if (stmt.rfind("for", 0) == 0) {
            size_t p1 = stmt.find('(');
            size_t p2 = stmt.find(')', p1);
            if (p1 != std::string::npos && p2 != std::string::npos) {
                std::string header = trim(stmt.substr(p1 + 1, p2 - p1 - 1));
                size_t in_pos = header.find(" in ");
                if (in_pos != std::string::npos) {
                    std::string key_var = trim(header.substr(0, in_pos));
                    std::string arr_name = trim(header.substr(in_pos + 4));
                    size_t b_open = stmt.find('{', p2);
                    size_t b_close = stmt.rfind('}');
                    if (b_open != std::string::npos && b_close > b_open) {
                        std::string loop_body = stmt.substr(b_open + 1, b_close - b_open - 1);
                        Value arr_val = ctx.resolve(arr_name);
                        if (arr_val.type == Value::OBJECT) {
                            for (const auto& [k, _] : std::get<Object>(arr_val.data)) {
                                ctx.set_var(key_var, Value(k));
                                execute_action(loop_body, ctx);
                                if (ctx.return_requested || ctx.exit_requested || ctx.next_requested) break;
                            }
                        } else if (arr_val.type == Value::ARRAY) {
                            const auto& arr = std::get<Array>(arr_val.data);
                            for (size_t i = 0; i < arr.size(); ++i) {
                                ctx.set_var(key_var, Value(static_cast<double>(i)));
                                execute_action(loop_body, ctx);
                                if (ctx.return_requested || ctx.exit_requested || ctx.next_requested) break;
                            }
                        }
                        continue;
                    }
                }
            }
        }

        // Print statement
        bool is_print = (stmt.rfind("print", 0) == 0 && (stmt.size() == 5 || std::isspace(static_cast<unsigned char>(stmt[5]))));
        if (is_print) {
            std::string p_args = (stmt.size() > 5) ? trim(stmt.substr(5)) : "$0";
            std::string destination;
            bool append = false, pipe = false;
            const bool redirected = ExtractOutputTarget(p_args, destination, append, pipe);
            if (p_args.empty()) p_args = "$0";
            std::vector<std::string> args = SplitArgs(p_args);
            std::string ofs = ctx.resolve("OFS").to_string();
            std::string output;
            for (size_t a = 0; a < args.size(); ++a) {
                if (a > 0) output += ofs;
                output += eval_expression(args[a], ctx).to_string();
            }
            output += "\n";
            if (redirected) {
                ctx.write_output(output, eval_expression(destination, ctx).to_string(), append, pipe);
            } else {
                std::cout << output;
            }
            continue;
        }

        // Implicit print for field projections (e.g., $1, $2)
        if (stmt.rfind("match(", 0) != 0 && stmt.rfind("split(", 0) != 0) {
            if (HasTopLevelComma(stmt) || (!stmt.empty() && (stmt[0] == '$' || stmt[0] == '.'))) {
                std::vector<std::string> args = SplitArgs(stmt);
                std::string ofs = ctx.resolve("OFS").to_string();
                for (size_t a = 0; a < args.size(); ++a) {
                    if (a > 0) std::cout << ofs;
                    std::cout << eval_expression(args[a], ctx).to_string();
                }
                std::cout << "\n";
                continue;
            }
        }

        // Expression evaluation (e.g., match(...), split(...), etc.)
        try {
            (void)eval_expression(stmt, ctx);
        } catch (const std::exception& ex) {
            if (ctx.opts && ctx.opts->lint_mode) {
                std::cerr << "awk: lint error: " << ex.what() << "\n";
            }
            throw;
        }
    }
}
