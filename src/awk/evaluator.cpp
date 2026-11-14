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
#include <iomanip>
#include <iostream>
#include <regex>
#include <sstream>
#include <unordered_map>
#include <vector>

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
        out_val = std::stod(s, &p);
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
    std::regex op_re;
    std::smatch match;
    if (AwkSafe::CompileRegex(R"((.+?)\s*(==|!=|>=|<=|>|<|~|!~)\s*(.+))", op_re) && std::regex_match(trimmed, match, op_re)) {
        std::string lhs_str = trim(match[1].str());
        std::string op      = match[2].str();
        std::string rhs_str = trim(match[3].str());

        Value lhs = eval_expression(lhs_str, ctx);
        Value rhs = eval_expression(rhs_str, ctx);

        double l_num = 0.0, r_num = 0.0;
        bool l_is_num = is_numeric_str(lhs.to_string(), l_num);
        bool r_is_num = is_numeric_str(rhs.to_string(), r_num);

        if (op == "==") {
            return (l_is_num && r_is_num) ? (l_num == r_num) : (lhs.to_string() == rhs.to_string());
        }
        if (op == "!=") {
            return (l_is_num && r_is_num) ? (l_num != r_num) : (lhs.to_string() != rhs.to_string());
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
                if (!AwkSafe::CompileRegex(pat, new_re, flags)) return false;
                cached = regex_cache.emplace(cache_key, std::move(new_re)).first;
            }
            bool matched = std::regex_search(lhs.to_string(), cached->second);
            return (op == "~") ? matched : !matched;
        }

        if (l_is_num && r_is_num) {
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

    return eval_expression(trimmed, ctx).to_bool();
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

    std::string ofs = ctx.opts ? ctx.opts->ofs : " ";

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
        double d = std::get<double>(val.data);
        if (d == static_cast<long long>(d)) return std::to_string(static_cast<long long>(d));
        std::ostringstream ss;
        ss << std::setprecision(10) << d;
        return ss.str();
    }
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
            while (j < fmt.size() && (std::isdigit(static_cast<unsigned char>(fmt[j])) || fmt[j] == '-' || fmt[j] == '+' || fmt[j] == '.' || fmt[j] == ' ' || fmt[j] == '#')) {
                j++;
            }
            if (j < fmt.size()) {
                char spec = fmt[j];
                std::string sub_fmt = fmt.substr(i, j - i + 1);
                char buf[512];
                if (arg_idx < args.size()) {
                    const Value& v = args[arg_idx++];
                    if (spec == 's') {
                        snprintf(buf, sizeof(buf), sub_fmt.c_str(), v.to_string().c_str());
                    } else if (spec == 'd' || spec == 'i') {
                        snprintf(buf, sizeof(buf), sub_fmt.c_str(), static_cast<long long>(v.to_number()));
                    } else if (spec == 'f' || spec == 'g' || spec == 'e') {
                        snprintf(buf, sizeof(buf), sub_fmt.c_str(), v.to_number());
                    } else {
                        snprintf(buf, sizeof(buf), "%s", v.to_string().c_str());
                    }
                    out += buf;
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

    // Built-in Function Calls: fname(...)
    size_t f_paren = s.find('(');
    if (f_paren != std::string::npos && s.back() == ')') {
        std::string fname = trim(s.substr(0, f_paren));
        std::string inner = s.substr(f_paren + 1, s.size() - f_paren - 2);
        std::vector<std::string> args = SplitArgs(inner);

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
                size_t start_1 = args.size() > 1 ? static_cast<size_t>(std::max(1.0, eval_expression(args[1], ctx).to_number())) : 1;
                size_t length = args.size() > 2 ? static_cast<size_t>(std::max(0.0, eval_expression(args[2], ctx).to_number())) : std::string::npos;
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
        if (fname == "sprintf") {
            if (args.empty()) return Value("");
            std::string fmt = eval_expression(args[0], ctx).to_string();
            std::vector<Value> vargs;
            for (size_t a = 1; a < args.size(); ++a) {
                vargs.push_back(eval_expression(args[a], ctx));
            }
            return Value(SprintfFormat(fmt, vargs));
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
                if (AwkSafe::CompileRegex(pattern, re, flags)) {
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
                } else {
                    size_t st = 0, en;
                    while ((en = target.find(sep, st)) != std::string::npos) {
                        parts.push_back(target.substr(st, en - st));
                        st = en + sep.length();
                    }
                    parts.push_back(target.substr(st));
                }
                for (size_t i = 0; i < parts.size(); ++i) {
                    ctx.set_nested_var(arr_name, {std::to_string(i + 1)}, Value(parts[i]));
                }
                return Value(static_cast<double>(parts.size()));
            }
            return Value(0.0);
        }
    }

    // Binary Operators (+, -, *, /, %)
    // Addition / Subtraction
    size_t add_op = find_top_level_operator(s, "+");
    size_t sub_op = find_top_level_operator(s, "-");
    if (add_op != std::string::npos || (sub_op != std::string::npos && sub_op > 0)) {
        size_t op_pos = (add_op != std::string::npos) ? add_op : sub_op;
        char op_char = s[op_pos];
        std::string lhs_s = s.substr(0, op_pos);
        std::string rhs_s = s.substr(op_pos + 1);
        double l = eval_expression(lhs_s, ctx).to_number();
        double r = eval_expression(rhs_s, ctx).to_number();
        return Value(op_char == '+' ? (l + r) : (l - r));
    }

    // Multiplication / Division / Modulo
    size_t mul_op = find_top_level_operator(s, "*");
    size_t div_op = find_top_level_operator(s, "/");
    size_t mod_op = find_top_level_operator(s, "%");
    if (mul_op != std::string::npos || div_op != std::string::npos || mod_op != std::string::npos) {
        size_t op_pos = mul_op != std::string::npos ? mul_op : (div_op != std::string::npos ? div_op : mod_op);
        char op_char = s[op_pos];
        std::string lhs_s = s.substr(0, op_pos);
        std::string rhs_s = s.substr(op_pos + 1);
        double l = eval_expression(lhs_s, ctx).to_number();
        double r = eval_expression(rhs_s, ctx).to_number();
        if (op_char == '*') return Value(l * r);
        if (op_char == '/') {
            if (r == 0.0) {
                throw std::runtime_error("division by zero at line " + std::to_string(ctx.NR) + " in " + ctx.FILENAME);
            }
            return Value(l / r);
        }
        if (op_char == '%') {
            if (r == 0.0) {
                throw std::runtime_error("division by zero at line " + std::to_string(ctx.NR) + " in " + ctx.FILENAME);
            }
            return Value(static_cast<double>(static_cast<long long>(l) % static_cast<long long>(r)));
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
            double cur_val = ctx.resolve(v).to_number();
            double new_val = is_inc ? (cur_val + 1.0) : (cur_val - 1.0);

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
                ctx.set_nested_var(base, keys, Value(new_val));
            } else {
                ctx.set_var(v, Value(new_val));
            }
            continue;
        }

        // Variable assignment: += or -=
        size_t plus_eq = stmt.find("+=");
        size_t minus_eq = stmt.find("-=");
        if (plus_eq != std::string::npos || minus_eq != std::string::npos) {
            size_t op_p = plus_eq != std::string::npos ? plus_eq : minus_eq;
            std::string v = trim(stmt.substr(0, op_p));
            double rhs = eval_expression(stmt.substr(op_p + 2), ctx).to_number();
            double cur_val = ctx.resolve(v).to_number();
            double new_val = plus_eq != std::string::npos ? (cur_val + rhs) : (cur_val - rhs);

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
                ctx.set_nested_var(base, keys, Value(new_val));
            } else {
                ctx.set_var(v, Value(new_val));
            }
            continue;
        }

        // Multi-dimensional assignment: arr[k1][k2] = expr (Suggestion 7)
        size_t eq_pos = find_top_level_operator(stmt, "=");
        if (eq_pos != std::string::npos && eq_pos > 0 && stmt[eq_pos - 1] != '=' && stmt[eq_pos - 1] != '!' && stmt[eq_pos - 1] != '<' && stmt[eq_pos - 1] != '>') {
            std::string lhs = trim(stmt.substr(0, eq_pos));
            std::string rhs = trim(stmt.substr(eq_pos + 1));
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
                std::cout << out;
                std::cout.flush();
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
                            }
                        } else if (arr_val.type == Value::ARRAY) {
                            const auto& arr = std::get<Array>(arr_val.data);
                            for (size_t i = 0; i < arr.size(); ++i) {
                                ctx.set_var(key_var, Value(static_cast<double>(i)));
                                execute_action(loop_body, ctx);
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
            if (p_args.empty()) p_args = "$0";
            std::vector<std::string> args = SplitArgs(p_args);
            std::string ofs = ctx.opts ? ctx.opts->ofs : " ";
            for (size_t a = 0; a < args.size(); ++a) {
                if (a > 0) std::cout << ofs;
                std::cout << eval_expression(args[a], ctx).to_string();
            }
            std::cout << "\n";
            continue;
        }

        // Implicit print for field projections (e.g., $1, $2)
        if (stmt.rfind("match(", 0) != 0 && stmt.rfind("split(", 0) != 0) {
            if (stmt.find(',') != std::string::npos || (!stmt.empty() && (stmt[0] == '$' || stmt[0] == '.'))) {
                std::vector<std::string> args = SplitArgs(stmt);
                std::string ofs = ctx.opts ? ctx.opts->ofs : " ";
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
            eval_expression(stmt, ctx);
        } catch (const std::exception& ex) {
            if (ctx.opts && ctx.opts->lint_mode) {
                std::cerr << "awk: error: " << ex.what() << "\n";
            }
        }
    }
}
