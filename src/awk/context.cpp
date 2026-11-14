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

#include "context.hpp"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace {

std::string TrimScriptText(const std::string& text) {
    const size_t start = text.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return "";
    const size_t end = text.find_last_not_of(" \t\r\n");
    return text.substr(start, end - start + 1);
}

bool IsEscaped(const std::string& text, size_t pos) {
    size_t backslashes = 0;
    while (pos > 0 && text[pos - 1] == '\\') {
        ++backslashes;
        --pos;
    }
    return (backslashes % 2) != 0;
}

size_t FindRegexEnd(const std::string& text, size_t start) {
    for (size_t i = start + 1; i < text.size(); ++i) {
        if (text[i] == '/' && !IsEscaped(text, i)) return i;
    }
    return std::string::npos;
}

size_t FindActionStart(const std::string& text, size_t start) {
    char quote = '\0';
    int paren_depth = 0;
    int bracket_depth = 0;
    for (size_t i = start; i < text.size(); ++i) {
        const char c = text[i];
        if (quote != '\0') {
            if (c == quote && !IsEscaped(text, i)) quote = '\0';
            continue;
        }
        if ((c == '"' || c == '\'') && !IsEscaped(text, i)) {
            quote = c;
            continue;
        }
        if (c == '/' && !IsEscaped(text, i)) {
            size_t prev = i;
            while (prev > start && std::isspace(static_cast<unsigned char>(text[prev - 1]))) --prev;
            const bool regex_allowed = prev == start ||
                std::string("=~!(:,").find(text[prev - 1]) != std::string::npos;
            if (regex_allowed) {
                const size_t regex_end = FindRegexEnd(text, i);
                if (regex_end != std::string::npos) {
                    i = regex_end;
                    continue;
                }
            }
        }
        if (c == '(') ++paren_depth;
        else if (c == ')' && paren_depth > 0) --paren_depth;
        else if (c == '[') ++bracket_depth;
        else if (c == ']' && bracket_depth > 0) --bracket_depth;
        else if (c == '{' && paren_depth == 0 && bracket_depth == 0) return i;
    }
    return std::string::npos;
}

size_t FindBlockEnd(const std::string& text, size_t open_brace) {
    int depth = 0;
    char quote = '\0';
    for (size_t i = open_brace; i < text.size(); ++i) {
        const char c = text[i];
        if (quote != '\0') {
            if (c == quote && !IsEscaped(text, i)) quote = '\0';
            continue;
        }
        if ((c == '"' || c == '\'') && !IsEscaped(text, i)) {
            quote = c;
            continue;
        }
        if (c == '{') ++depth;
        else if (c == '}' && --depth == 0) return i;
    }
    return std::string::npos;
}

void AppendAction(std::string& target, const std::string& action) {
    if (!target.empty()) target += '\n';
    target += action;
}

bool StartsWithKeyword(const std::string& text, size_t pos, const std::string& keyword) {
    if (text.compare(pos, keyword.size(), keyword) != 0) return false;
    const size_t after = pos + keyword.size();
    return after == text.size() ||
        !(std::isalnum(static_cast<unsigned char>(text[after])) || text[after] == '_');
}

} // namespace

std::string ScriptLoader::CleanLiteral(const std::string& raw) const {
    std::string s = raw;
    size_t start = s.find_first_not_of(" \t\r\n");
    size_t end = s.find_last_not_of(" \t\r\n");
    if (start == std::string::npos) return "";
    s = s.substr(start, end - start + 1);

    while (s.size() >= 2 && ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\''))) {
        s = s.substr(1, s.size() - 2);
    }
    while (s.rfind("\\\"", 0) == 0 && s.size() >= 4 && s.substr(s.size() - 2) == "\\\"") {
        s = s.substr(2, s.size() - 4);
    }

    std::string unescaped;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            char next = s[i + 1];
            if (next == '"' || next == '\'' || next == '\\') {
                unescaped += next;
                ++i;
            } else if (next == 'n') {
                unescaped += '\n';
                ++i;
            } else if (next == 't') {
                unescaped += '\t';
                ++i;
            } else {
                unescaped += s[i];
            }
        } else {
            unescaped += s[i];
        }
    }
    return unescaped;
}

static size_t FindKeyword(const std::string& str, const std::string& kw) {
    char quote = '\0';
    for (size_t i = 0; i + kw.size() <= str.size(); ++i) {
        char c = str[i];
        if (quote != '\0') {
            if (c == quote && (i == 0 || str[i - 1] != '\\')) quote = '\0';
            continue;
        }
        if (c == '"' || c == '\'') {
            quote = c;
            continue;
        }
        if (str.compare(i, kw.size(), kw) == 0) {
            bool pre_ok = (i == 0 || std::isspace(static_cast<unsigned char>(str[i - 1])));
            size_t post_idx = i + kw.size();
            bool post_ok = (post_idx >= str.size() || std::isspace(static_cast<unsigned char>(str[post_idx])) || str[post_idx] == '{');
            if (pre_ok && post_ok) return i;
        }
    }
    return std::string::npos;
}

void ScriptLoader::ParseInlineScript(const std::string& script_text, AwkOptions& options) const {
    size_t pos = 0;
    while (pos < script_text.size()) {
        while (pos < script_text.size()) {
            if (std::isspace(static_cast<unsigned char>(script_text[pos]))) {
                ++pos;
            } else if (script_text[pos] == '#') {
                const size_t newline = script_text.find('\n', pos);
                pos = newline == std::string::npos ? script_text.size() : newline + 1;
            } else {
                break;
            }
        }
        if (pos == script_text.size()) break;

        const size_t keyword_pos = pos;
        std::string* special_action = nullptr;
        if (StartsWithKeyword(script_text, pos, "BEGIN")) {
            pos += 5;
            special_action = &options.begin_action;
        } else if (StartsWithKeyword(script_text, pos, "END")) {
            pos += 3;
            special_action = &options.end_action;
        }

        if (special_action) {
            while (pos < script_text.size() &&
                   std::isspace(static_cast<unsigned char>(script_text[pos]))) ++pos;
            if (pos < script_text.size() && script_text[pos] == '{') {
                const size_t close = FindBlockEnd(script_text, pos);
                if (close == std::string::npos) return;
                AppendAction(*special_action, script_text.substr(pos + 1, close - pos - 1));
                pos = close + 1;
                continue;
            }
            pos = keyword_pos;
        }

        const size_t open = FindActionStart(script_text, pos);
        if (open == std::string::npos) {
            const std::string bare = TrimScriptText(script_text.substr(pos));
            if (bare.empty()) break;
            if (bare.rfind("print", 0) == 0 || bare.rfind("printf", 0) == 0) {
                options.rules.push_back({"", bare});
            } else {
                options.rules.push_back({bare, ""});
            }
            break;
        }

        const size_t close = FindBlockEnd(script_text, open);
        if (close == std::string::npos) return;
        options.rules.push_back({
            TrimScriptText(script_text.substr(pos, open - pos)),
            TrimScriptText(script_text.substr(open + 1, close - open - 1))
        });
        pos = close + 1;
    }
}

bool ScriptLoader::LoadScriptFile(const std::string& path, AwkOptions& options) const {
    std::ifstream script(path);
    if (!script.is_open()) return false;
    std::string full_text((std::istreambuf_iterator<char>(script)), std::istreambuf_iterator<char>());
    ParseInlineScript(full_text, options);
    return true;
}

double RecordContext::get_sum() const {
    double s = 0.0;
    for (double v : stream_data) s += v;
    return s;
}

double RecordContext::get_min() const {
    if (stream_data.empty()) return 0.0;
    double m = stream_data[0];
    for (double v : stream_data) if (v < m) m = v;
    return m;
}

double RecordContext::get_max() const {
    if (stream_data.empty()) return 0.0;
    double m = stream_data[0];
    for (double v : stream_data) if (v > m) m = v;
    return m;
}

double RecordContext::get_avg() const {
    if (stream_data.empty()) return 0.0;
    return get_sum() / static_cast<double>(stream_data.size());
}

std::vector<std::string> RecordContext::ParseCsvLine(const std::string& line, char delim) {
    std::vector<std::string> result;
    std::string field;
    bool in_quotes = false;

    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (in_quotes) {
            if (c == '"') {
                if (i + 1 < line.size() && line[i + 1] == '"') {
                    field += '"';
                    ++i;
                } else {
                    in_quotes = false;
                }
            } else {
                field += c;
            }
        } else {
            if (c == '"') {
                in_quotes = true;
            } else if (c == delim) {
                result.push_back(field);
                field.clear();
            } else {
                field += c;
            }
        }
    }
    result.push_back(field);
    return result;
}

void RecordContext::push_scope() {
    local_scopes.emplace_back();
}

void RecordContext::pop_scope() {
    if (!local_scopes.empty()) {
        local_scopes.pop_back();
    }
}

void RecordContext::set_local_var(const std::string& name, const Value& val) {
    if (local_scopes.empty()) {
        local_scopes.emplace_back();
    }
    local_scopes.back()[name] = val;
}

void RecordContext::set_var(const std::string& name, const Value& val) {
    for (auto it = local_scopes.rbegin(); it != local_scopes.rend(); ++it) {
        auto fit = it->find(name);
        if (fit != it->end()) {
            fit->second = val;
            return;
        }
    }
    global_vars[name] = val;
}

void RecordContext::set_nested_var(const std::string& base_var, const std::vector<std::string>& keys, const Value& val) {
    if (keys.empty()) {
        set_var(base_var, val);
        return;
    }
    Value* target = nullptr;
    for (auto it = local_scopes.rbegin(); it != local_scopes.rend(); ++it) {
        auto fit = it->find(base_var);
        if (fit != it->end()) {
            target = &(fit->second);
            break;
        }
    }
    if (!target) {
        target = &global_vars[base_var];
    }
    if (target->type != Value::OBJECT) {
        *target = Value(Object{});
    }

    Value* curr = target;
    for (size_t i = 0; i < keys.size(); ++i) {
        const std::string& k = keys[i];
        if (curr->type != Value::OBJECT) {
            *curr = Value(Object{});
        }
        auto& obj = std::get<Object>(curr->data);
        if (i + 1 == keys.size()) {
            obj[k] = val;
        } else {
            curr = &obj[k];
        }
    }
}

void RecordContext::load(const std::string& line, const AwkOptions& options, long long rec_nr, long long rec_fnr, const std::string& fname) {
    opts = &options;
    NR = rec_nr;
    FNR = rec_fnr;
    FILENAME = fname;
    raw_line = line;
    fields.clear();
    fields.push_back(line); // $0

    // Parse Text Fields
    if (!options.json_only) {
        if (options.is_csv) {
            char d = (options.fs.empty() || options.fs == " ") ? ',' : options.fs[0];
            std::vector<std::string> parsed = ParseCsvLine(line, d);
            for (auto& f : parsed) fields.push_back(std::move(f));
        } else if (options.fs == " ") {
            std::istringstream iss(line);
            std::string token;
            while (iss >> token) fields.push_back(token);
        } else {
            size_t start = 0, end;
            while ((end = line.find(options.fs, start)) != std::string::npos) {
                fields.push_back(line.substr(start, end - start));
                start = end + options.fs.length();
            }
            fields.push_back(line.substr(start));
        }
        NF = static_cast<long long>(fields.size()) - 1;
    }

    // Parse Object (JSON Lines auto-detection or forced)
    if (!options.text_only) {
        std::string trimmed = line;
        trimmed.erase(trimmed.begin(), std::find_if(trimmed.begin(), trimmed.end(), [](unsigned char ch) { return !std::isspace(ch); }));
        if (!trimmed.empty() && (trimmed.front() == '{' || trimmed.front() == '[')) {
            MiniJsonParser parser(trimmed);
            parsed_obj = parser.parse_value();
            is_object = (parsed_obj.type == Value::OBJECT || parsed_obj.type == Value::ARRAY);
        } else {
            is_object = false;
            parsed_obj = Value();
        }
    }
}

Value RecordContext::resolve(const std::string& raw_token) const {
    std::string token = raw_token;
    if (!token.empty() && token[0] == '`') token.erase(0, 1);

    if (token == "NR") return Value(static_cast<double>(NR));
    if (token == "FNR") return Value(static_cast<double>(FNR));
    if (token == "NF") return Value(static_cast<double>(NF));
    if (token == "FILENAME") return Value(FILENAME);
    if (token == "FS") return Value(opts ? opts->fs : " ");
    if (token == "OFS") return Value(opts ? opts->ofs : " ");
    if (token == "$0") return Value(raw_line);
    if (token == "$NF" && NF > 0) return Value(fields.back());

    // 1. Check Local Variable Scopes (Suggestion 3)
    for (auto it = local_scopes.rbegin(); it != local_scopes.rend(); ++it) {
        auto lit = it->find(token);
        if (lit != it->end()) return lit->second;
    }

    // 2. Check Global Variables (Suggestion 3)
    auto git = global_vars.find(token);
    if (git != global_vars.end()) return git->second;

    // User Variables (-v var=val)
    if (opts) {
        auto it = opts->user_vars.find(token);
        if (it != opts->user_vars.end()) return it->second;
    }

    // Positional Fields ($1, $2, ...) and Named Fields ($Name, $["Name"], $"Name") (Suggestion 2)
    if (token.size() > 1 && token[0] == '$') {
        std::string col_id = token.substr(1);
        if (col_id.size() >= 2 && col_id.front() == '[' && col_id.back() == ']') {
            col_id = col_id.substr(1, col_id.size() - 2);
        }
        if (col_id.size() >= 2 && ((col_id.front() == '"' && col_id.back() == '"') || (col_id.front() == '\'' && col_id.back() == '\''))) {
            col_id = col_id.substr(1, col_id.size() - 2);
        }

        if (!col_id.empty() && std::isdigit(static_cast<unsigned char>(col_id[0]))) {
            try {
                size_t idx = std::stoul(col_id);
                if (idx < fields.size()) return Value(fields[idx]);
            } catch (...) {}
        } else if (!header_map.empty()) {
            auto hit = header_map.find(col_id);
            if (hit != header_map.end() && hit->second < fields.size()) {
                return Value(fields[hit->second]);
            }
        }
        return Value("");
    }

    // Multi-dimensional / Associative Array lookup (arr[k] or arr[k1][k2]) (Suggestion 7)
    size_t b_open = token.find('[');
    if (b_open != std::string::npos && token.back() == ']') {
        std::string base_name = token.substr(0, b_open);
        Value base_val = resolve(base_name);
        std::string sub = token.substr(b_open);
        // Parse keys [k1][k2]
        size_t pos = 0;
        Value curr = base_val;
        while (pos < sub.size() && sub[pos] == '[') {
            size_t close = sub.find(']', pos);
            if (close == std::string::npos) break;
            std::string key_expr = sub.substr(pos + 1, close - pos - 1);
            if (key_expr.size() >= 2 && ((key_expr.front() == '"' && key_expr.back() == '"') || (key_expr.front() == '\'' && key_expr.back() == '\''))) {
                key_expr = key_expr.substr(1, key_expr.size() - 2);
            } else {
                key_expr = resolve(key_expr).to_string();
            }
            curr = curr.get_path(key_expr);
            pos = close + 1;
        }
        return curr;
    }

    // Structured Object Path (.user.name, .items[0].id)
    if (!token.empty() && token[0] == '.') {
        std::string path = token.substr(1);
        for (size_t i = 0; i < path.size(); ++i) {
            if (path[i] == '[') path[i] = '.';
            if (path[i] == ']') path.erase(i--, 1);
        }

        std::istringstream ss(path);
        std::string segment;
        Value curr = parsed_obj;
        while (std::getline(ss, segment, '.')) {
            if (segment.empty()) continue;
            curr = curr.get_path(segment);
        }
        return curr;
    }

    // Direct header lookup fallback (.Header or Header)
    if (!header_map.empty()) {
        auto hit = header_map.find(token);
        if (hit != header_map.end() && hit->second < fields.size()) {
            return Value(fields[hit->second]);
        }
    }

    // Literal number
    try {
        size_t p;
        double d = std::stod(token, &p);
        if (p == token.size()) return Value(d);
    } catch (...) {}

    // Literal String (without quotes)
    if (token.size() >= 2 && ((token.front() == '"' && token.back() == '"') || (token.front() == '\'' && token.back() == '\''))) {
        return Value(token.substr(1, token.size() - 2));
    }

    return Value(token);
}
