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
#include <cstdio>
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
        if (c == '#') {
            const size_t newline = text.find('\n', i);
            if (newline == std::string::npos) return std::string::npos;
            i = newline;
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
        if (c == '#' && i > open_brace) {
            const size_t newline = text.find('\n', i);
            if (newline == std::string::npos) return std::string::npos;
            i = newline;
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

std::string DecodeStringLiteral(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '\\' || i + 1 >= text.size()) { out.push_back(text[i]); continue; }
        const char escaped = text[++i];
        switch (escaped) {
            case 'a': out.push_back('\a'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'v': out.push_back('\v'); break;
            case '\\': out.push_back('\\'); break;
            case '"': out.push_back('"'); break;
            case '\'': out.push_back('\''); break;
            case 'x': {
                int value = 0, count = 0;
                while (count < 2 && i + 1 < text.size() && std::isxdigit(static_cast<unsigned char>(text[i + 1]))) {
                    const char digit = text[++i];
                    value = value * 16 + (digit <= '9' ? digit - '0' :
                        std::tolower(static_cast<unsigned char>(digit)) - 'a' + 10);
                    ++count;
                }
                if (count) out.push_back(static_cast<char>(value));
                else out.push_back('x');
                break;
            }
            default:
                if (escaped >= '0' && escaped <= '7') {
                    int value = escaped - '0', count = 1;
                    while (count < 3 && i + 1 < text.size() && text[i + 1] >= '0' && text[i + 1] <= '7') {
                        value = value * 8 + (text[++i] - '0');
                        ++count;
                    }
                    out.push_back(static_cast<char>(value));
                } else {
                    out.push_back('\\');
                    out.push_back(escaped);
                }
        }
    }
    return out;
}

bool ValidateActionSyntax(const std::string& action, std::string& error) {
    char quote = '\0';
    int paren = 0;
    int bracket = 0;
    for (size_t i = 0; i < action.size(); ++i) {
        const char c = action[i];
        if (quote) {
            if (c == quote && !IsEscaped(action, i)) quote = '\0';
            continue;
        }
        if (c == '"' || c == '\'') quote = c;
        else if (c == '(') ++paren;
        else if (c == ')') --paren;
        else if (c == '[') ++bracket;
        else if (c == ']') --bracket;
        if (paren < 0 || bracket < 0) {
            error = "unmatched closing delimiter in action";
            return false;
        }
    }
    if (quote || paren || bracket) {
        error = "unbalanced action";
        return false;
    }
    for (const std::string keyword : {"if", "while", "for"}) {
        size_t at = action.find(keyword);
        while (at != std::string::npos) {
            char active_quote = '\0';
            bool in_comment = false;
            for (size_t q = 0; q < at; ++q) {
                if (in_comment) {
                    if (action[q] == '\n') in_comment = false;
                    continue;
                }
                if (!active_quote && action[q] == '#') {
                    in_comment = true;
                    continue;
                }
                if ((action[q] == '"' || action[q] == '\'') && !IsEscaped(action, q)) {
                    if (!active_quote) active_quote = action[q];
                    else if (active_quote == action[q]) active_quote = '\0';
                }
            }
            const bool before_ok = active_quote == '\0' && !in_comment &&
                (at == 0 || !std::isalnum(static_cast<unsigned char>(action[at - 1])));
            const bool after_ok = at + keyword.size() == action.size() ||
                std::isspace(static_cast<unsigned char>(action[at + keyword.size()])) ||
                action[at + keyword.size()] == '(';
            if (before_ok && after_ok) {
                const size_t open = action.find('(', at + keyword.size());
                const size_t close = open == std::string::npos ? std::string::npos :
                    action.find(')', open + 1);
                if (open == std::string::npos || close == std::string::npos) {
                    error = "malformed " + keyword + " statement";
                    return false;
                }
                const size_t body = action.find_first_not_of(" \t\r\n", close + 1);
                if (body == std::string::npos) {
                    error = keyword + " statement has no body";
                    return false;
                }
                break;
            }
            at = action.find(keyword, at + keyword.size());
        }
    }
    const std::string trimmed = TrimScriptText(action);
    if (!trimmed.empty()) {
        const char last = trimmed.back();
        if (last == '+' && trimmed.size() >= 2 && trimmed[trimmed.size() - 2] == '+') return true;
        if (last == '-' && trimmed.size() >= 2 && trimmed[trimmed.size() - 2] == '-') return true;
        if (std::string("=+-*/%^<>&|,").find(last) != std::string::npos) {
            error = "action ends with an incomplete expression";
            return false;
        }
    }
    return true;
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

bool ScriptLoader::ParseInlineScript(const std::string& script_text, AwkOptions& options, std::string& error) const {
    error.clear();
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
        if (StartsWithKeyword(script_text, pos, "function")) {
            size_t name_start = pos + 8;
            while (name_start < script_text.size() &&
                   std::isspace(static_cast<unsigned char>(script_text[name_start]))) ++name_start;
            size_t name_end = name_start;
            while (name_end < script_text.size() &&
                   (std::isalnum(static_cast<unsigned char>(script_text[name_end])) ||
                    script_text[name_end] == '_')) ++name_end;
            size_t open_paren = name_end;
            while (open_paren < script_text.size() &&
                   std::isspace(static_cast<unsigned char>(script_text[open_paren]))) ++open_paren;
            if (name_end == name_start || open_paren >= script_text.size() ||
                script_text[open_paren] != '(') {
                error = "malformed function definition";
                return false;
            }
            int depth = 1;
            size_t close_paren = open_paren + 1;
            char quote = '\0';
            for (; close_paren < script_text.size() && depth; ++close_paren) {
                const char c = script_text[close_paren];
                if (quote) {
                    if (c == quote && !IsEscaped(script_text, close_paren)) quote = '\0';
                } else if (c == '"' || c == '\'') quote = c;
                else if (c == '(') ++depth;
                else if (c == ')' && --depth == 0) break;
            }
            if (close_paren >= script_text.size()) {
                error = "unterminated function parameter list";
                return false;
            }
            size_t body_open = close_paren + 1;
            while (body_open < script_text.size() &&
                   std::isspace(static_cast<unsigned char>(script_text[body_open]))) ++body_open;
            if (body_open >= script_text.size() || script_text[body_open] != '{') {
                error = "function definition has no body";
                return false;
            }
            const size_t body_close = FindBlockEnd(script_text, body_open);
            if (body_close == std::string::npos) {
                error = "unterminated function body";
                return false;
            }

            AwkFunction function;
            function.name = script_text.substr(name_start, name_end - name_start);
            const std::string parameter_text =
                script_text.substr(open_paren + 1, close_paren - open_paren - 1);
            std::stringstream parameter_stream(parameter_text);
            std::string parameter;
            while (std::getline(parameter_stream, parameter, ',')) {
                parameter = TrimScriptText(parameter);
                if (parameter.empty() ||
                    parameter.find_first_not_of(
                        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_0123456789") != std::string::npos ||
                    std::isdigit(static_cast<unsigned char>(parameter[0]))) {
                    error = "invalid function parameter '" + parameter + "'";
                    return false;
                }
                function.parameters.push_back(parameter);
            }
            function.body = TrimScriptText(
                script_text.substr(body_open + 1, body_close - body_open - 1));
            if (!ValidateActionSyntax(function.body, error)) return false;
            options.functions[function.name] = std::move(function);
            pos = body_close + 1;
            continue;
        }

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
                if (close == std::string::npos) {
                    error = "unterminated BEGIN/END action";
                    return false;
                }
                const std::string action = script_text.substr(pos + 1, close - pos - 1);
                if (!ValidateActionSyntax(action, error)) return false;
                AppendAction(*special_action, action);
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
                if (!ValidateActionSyntax(bare, error)) return false;
                options.rules.push_back({"", bare});
            } else {
                if (!bare.empty() && bare.back() != '/' &&
                    std::string("=+-*%^<>&|,").find(bare.back()) != std::string::npos) {
                    error = "pattern ends with an incomplete expression";
                    return false;
                }
                options.rules.push_back({bare, ""});
            }
            break;
        }

        const size_t close = FindBlockEnd(script_text, open);
        if (close == std::string::npos) {
            error = "unterminated action block";
            return false;
        }
        const std::string pattern = TrimScriptText(script_text.substr(pos, open - pos));
        const std::string action = TrimScriptText(script_text.substr(open + 1, close - open - 1));
        if (!pattern.empty() && pattern.back() != '/' &&
            std::string("=+-*%^<>&|,").find(pattern.back()) != std::string::npos) {
            error = "pattern ends with an incomplete expression";
            return false;
        }
        if (!ValidateActionSyntax(action, error)) return false;
        options.rules.push_back({pattern, action});
        pos = close + 1;
    }
    char quote = '\0';
    int paren = 0;
    int bracket = 0;
    for (size_t i = 0; i < script_text.size(); ++i) {
        const char c = script_text[i];
        if (quote) {
            if (c == quote && !IsEscaped(script_text, i)) quote = '\0';
        } else if ((c == '"' || c == '\'') && !IsEscaped(script_text, i)) {
            quote = c;
        } else if (c == '/' && !IsEscaped(script_text, i)) {
            const size_t end = FindRegexEnd(script_text, i);
            if (end != std::string::npos) i = end;
        } else if (c == '(') ++paren;
        else if (c == ')') --paren;
        else if (c == '[') ++bracket;
        else if (c == ']') --bracket;
    }
    if (quote || paren != 0 || bracket != 0) {
        error = "unbalanced quote, parenthesis, or bracket in program";
        return false;
    }
    return true;
}

bool ScriptLoader::LoadScriptFile(const std::string& path, AwkOptions& options, std::string& error) const {
    std::ifstream script(path);
    if (!script.is_open()) {
        error = "cannot open script file '" + path + "'";
        return false;
    }
    std::string full_text((std::istreambuf_iterator<char>(script)), std::istreambuf_iterator<char>());
    return ParseInlineScript(full_text, options, error);
}

RecordContext::~RecordContext() {
    for (auto& entry : input_pipes) {
#ifdef _WIN32
        _pclose(entry.second);
#else
        pclose(entry.second);
#endif
    }
    for (auto& entry : output_pipes) {
#ifdef _WIN32
        _pclose(entry.second);
#else
        pclose(entry.second);
#endif
    }
}

int RecordContext::getline_next(const std::string& variable, GetlineSource source,
                                const std::string& source_name) {
    std::string line;
    bool read = false;
    const char delimiter = opts ? opts->record_delim : '\n';

    if (source == GetlineSource::Current || source_name == "-") {
        if (!current_input) return -1;
        read = static_cast<bool>(std::getline(*current_input, line, delimiter));
        if (!read) return current_input->bad() ? -1 : 0;
        ++NR;
        ++FNR;
    } else if (source == GetlineSource::File) {
        auto found = input_files.find(source_name);
        if (found == input_files.end()) {
            auto stream = std::make_unique<std::ifstream>(source_name, std::ios::binary);
            if (!stream->is_open()) return -1;
            found = input_files.emplace(source_name, std::move(stream)).first;
        }
        read = static_cast<bool>(std::getline(*found->second, line, delimiter));
        if (!read) return found->second->bad() ? -1 : 0;
    } else {
        if (opts && opts->sandbox_mode) {
            throw std::runtime_error("command getline is forbidden in sandbox mode");
        }
        auto found = input_pipes.find(source_name);
        if (found == input_pipes.end()) {
#ifdef _WIN32
            FILE* pipe = _popen(source_name.c_str(), "r");
#else
            FILE* pipe = popen(source_name.c_str(), "r");
#endif
            if (!pipe) return -1;
            found = input_pipes.emplace(source_name, pipe).first;
        }
        char buffer[4096];
        while (fgets(buffer, static_cast<int>(sizeof(buffer)), found->second)) {
            line += buffer;
            if (line.back() == '\n' || (delimiter == '\0' &&
                                        std::char_traits<char>::find(buffer, sizeof(buffer), '\0'))) break;
        }
        if (line.empty()) return feof(found->second) ? 0 : -1;
        while (!line.empty() && (line.back() == '\n' || (delimiter == '\n' && line.back() == '\r'))) {
            line.pop_back();
        }
        if (delimiter != '\n' && delimiter != '\0') {
            const size_t at = line.find(delimiter);
            if (at != std::string::npos) line.erase(at);
        }
        read = true;
    }

    if (!line.empty() && line.back() == '\r' && delimiter == '\n') line.pop_back();
    if (variable.empty()) {
        load(line, *opts, NR, FNR, FILENAME);
    } else {
        set_var(variable, Value(line));
    }
    return read ? 1 : 0;
}

void RecordContext::write_output(const std::string& text, const std::string& destination,
                                 bool append, bool pipe) {
    if (pipe) {
        if (opts && opts->sandbox_mode) {
            throw std::runtime_error("command output is forbidden in sandbox mode");
        }
        auto found = output_pipes.find(destination);
        if (found == output_pipes.end()) {
#ifdef _WIN32
            FILE* stream = _popen(destination.c_str(), "w");
#else
            FILE* stream = popen(destination.c_str(), "w");
#endif
            if (!stream) throw std::runtime_error("cannot open command pipe '" + destination + "'");
            found = output_pipes.emplace(destination, stream).first;
        }
        if (fwrite(text.data(), 1, text.size(), found->second) != text.size() ||
            fflush(found->second) != 0) {
            throw std::runtime_error("write error to command pipe '" + destination + "'");
        }
        return;
    }

    auto found = output_files.find(destination);
    if (found == output_files.end()) {
        auto stream = std::make_unique<std::ofstream>(
            destination, std::ios::binary | (append ? std::ios::app : std::ios::trunc));
        if (!stream->is_open()) {
            throw std::runtime_error("cannot open output file '" + destination + "'");
        }
        found = output_files.emplace(destination, std::move(stream)).first;
    }
    *found->second << text;
    found->second->flush();
    if (!*found->second) throw std::runtime_error("write error to output file '" + destination + "'");
}

bool RecordContext::close_destination(const std::string& destination) {
    bool closed = false;
    if (auto file = output_files.find(destination); file != output_files.end()) {
        output_files.erase(file);
        closed = true;
    }
    if (auto input = input_files.find(destination); input != input_files.end()) {
        input_files.erase(input);
        closed = true;
    }
    if (auto pipe = input_pipes.find(destination); pipe != input_pipes.end()) {
#ifdef _WIN32
        _pclose(pipe->second);
#else
        pclose(pipe->second);
#endif
        input_pipes.erase(pipe);
        closed = true;
    }
    if (auto pipe = output_pipes.find(destination); pipe != output_pipes.end()) {
#ifdef _WIN32
        _pclose(pipe->second);
#else
        pclose(pipe->second);
#endif
        output_pipes.erase(pipe);
        closed = true;
    }
    return closed;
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
    local_aliases.emplace_back();
}

void RecordContext::pop_scope() {
    if (!local_scopes.empty()) {
        local_scopes.pop_back();
    }
    if (!local_aliases.empty()) {
        local_aliases.pop_back();
    }
}

Value* RecordContext::find_var(const std::string& name) {
    auto alias = local_aliases.rbegin();
    for (auto scope = local_scopes.rbegin();
         scope != local_scopes.rend(); ++scope, ++alias) {
        auto linked = alias->find(name);
        if (linked != alias->end()) return linked->second;
        auto value = scope->find(name);
        if (value != scope->end()) return &value->second;
    }
    auto global = global_vars.find(name);
    return global == global_vars.end() ? nullptr : &global->second;
}

void RecordContext::bind_alias(const std::string& name, Value* value) {
    if (local_aliases.empty()) local_aliases.emplace_back();
    local_aliases.back()[name] = value;
}

Value* RecordContext::ensure_var(const std::string& name) {
    if (Value* existing = find_var(name)) return existing;
    return &global_vars[name];
}

void RecordContext::set_local_var(const std::string& name, const Value& val) {
    if (local_scopes.empty()) {
        local_scopes.emplace_back();
        local_aliases.emplace_back();
    }
    local_scopes.back()[name] = val;
}

void RecordContext::set_var(const std::string& name, const Value& val) {
    for (auto it = local_aliases.rbegin(); it != local_aliases.rend(); ++it) {
        auto alias = it->find(name);
        if (alias != it->end()) {
            *alias->second = val;
            return;
        }
    }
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
    for (auto it = local_aliases.rbegin(); it != local_aliases.rend(); ++it) {
        auto alias = it->find(base_var);
        if (alias != it->end()) {
            target = alias->second;
            break;
        }
    }
    for (auto it = local_scopes.rbegin(); it != local_scopes.rend(); ++it) {
        if (target) break;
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

void RecordContext::initialize_variables(const AwkOptions& options) {
    opts = &options;
    global_vars = options.user_vars;
}

void RecordContext::load(const std::string& line, const AwkOptions& options, long long rec_nr, long long rec_fnr, const std::string& fname) {
    opts = &options;
    NR = rec_nr;
    FNR = rec_fnr;
    FILENAME = fname;
    raw_line = line;
    fields.clear();
    fields.push_back(line); // $0

    std::string effective_fs = options.fs;
    auto global_fs = global_vars.find("FS");
    if (global_fs != global_vars.end()) effective_fs = global_fs->second.to_string();
    else {
        auto user_fs = options.user_vars.find("FS");
        if (user_fs != options.user_vars.end()) effective_fs = user_fs->second.to_string();
    }

    // Parse Text Fields
    if (!options.json_only) {
        if (options.is_csv) {
            char d = (effective_fs.empty() || effective_fs == " ") ? ',' : effective_fs[0];
            std::vector<std::string> parsed = ParseCsvLine(line, d);
            for (auto& f : parsed) fields.push_back(std::move(f));
        } else if (effective_fs.empty()) {
            for (char byte : line) fields.emplace_back(1, byte);
        } else if (effective_fs == " ") {
            std::istringstream iss(line);
            std::string token;
            while (iss >> token) fields.push_back(token);
        } else {
            size_t start = 0, end;
            while ((end = line.find(effective_fs, start)) != std::string::npos) {
                fields.push_back(line.substr(start, end - start));
                start = end + effective_fs.length();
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
    if (token == "FS") {
        for (auto it = local_scopes.rbegin(); it != local_scopes.rend(); ++it) {
            auto value = it->find("FS");
            if (value != it->end()) return value->second;
        }
        auto value = global_vars.find("FS");
        if (value != global_vars.end()) return value->second;
        auto user_value = opts ? opts->user_vars.find("FS") : std::map<std::string, Value>::const_iterator();
        if (opts && user_value != opts->user_vars.end()) return user_value->second;
        return Value(opts ? opts->fs : " ");
    }
    if (token == "OFS") {
        for (auto it = local_scopes.rbegin(); it != local_scopes.rend(); ++it) {
            auto value = it->find("OFS");
            if (value != it->end()) return value->second;
        }
        auto value = global_vars.find("OFS");
        if (value != global_vars.end()) return value->second;
        auto user_value = opts ? opts->user_vars.find("OFS") : std::map<std::string, Value>::const_iterator();
        if (opts && user_value != opts->user_vars.end()) return user_value->second;
        return Value(opts ? opts->ofs : " ");
    }
    if (token == "$0") return Value(raw_line);
    if (token == "$NF" && NF > 0) return Value(fields.back());

    // 1. Check Local Variable Scopes (Suggestion 3)
    for (auto it = local_aliases.rbegin(); it != local_aliases.rend(); ++it) {
        auto alias = it->find(token);
        if (alias != it->end() && alias->second) return *alias->second;
    }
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
        if (opts && opts->bignum_mode &&
            !token.empty() &&
            token.find_first_not_of("+-0123456789") == std::string::npos) {
            std::string integer = token;
            bool negative = integer[0] == '-';
            if (integer[0] == '+' || integer[0] == '-') integer.erase(0, 1);
            const size_t first = integer.find_first_not_of('0');
            integer = first == std::string::npos ? "0" : integer.substr(first);
            if (negative && integer != "0") integer.insert(integer.begin(), '-');
            return Value::big_integer(integer);
        }
        size_t p;
        double d = std::stod(token, &p);
        if (p == token.size()) return Value(d);
    } catch (...) {}

    // Literal String (without quotes)
    if (token.size() >= 2 && ((token.front() == '"' && token.back() == '"') || (token.front() == '\'' && token.back() == '\''))) {
        return Value(DecodeStringLiteral(token.substr(1, token.size() - 2)));
    }

    return Value(token);
}
