#include "grep.hpp"

Value ObjectEvaluator::resolve_path(const Value& root, const std::string& path_str) const {
    if (path_str.empty()) return root;
    std::string path = path_str;
    if (path.front() == '.') path.erase(0, 1);
    for (size_t i = 0; i < path.size(); ++i) {
        if (path[i] == '[') path[i] = '.';
        if (path[i] == ']') path.erase(i--, 1);
    }
    std::istringstream stream(path);
    std::string segment;
    Value current = root;
    while (std::getline(stream, segment, '.')) {
        if (!segment.empty()) current = current.get_path(segment);
    }
    return current;
}

bool ObjectEvaluator::valid_expression(const std::string& expression) const {
    std::string trimmed = GrepStringUtils::Trim(expression);
    if (trimmed.empty()) return false;
    if (trimmed.size() >= 2 && trimmed.front() == '(' && trimmed.back() == ')') {
        int depth = 0;
        bool closes_at_end = true;
        char quote = '\0';
        for (size_t i = 0; i < trimmed.size(); ++i) {
            const char ch = trimmed[i];
            if (quote != '\0') {
                if (ch == quote) quote = '\0';
                continue;
            }
            if (ch == '\'' || ch == '"') quote = ch;
            else if (ch == '(') ++depth;
            else if (ch == ')' && --depth == 0 && i + 1 < trimmed.size()) {
                closes_at_end = false;
            }
        }
        if (closes_at_end && depth == 0 && quote == '\0') {
            return valid_expression(trimmed.substr(1, trimmed.size() - 2));
        }
    }
    const size_t or_pos = GrepStringUtils::TopLevelOperator(trimmed, "||");
    if (or_pos != std::string::npos) {
        return valid_expression(trimmed.substr(0, or_pos)) &&
               valid_expression(trimmed.substr(or_pos + 2));
    }
    const size_t and_pos = GrepStringUtils::TopLevelOperator(trimmed, "&&");
    if (and_pos != std::string::npos) {
        return valid_expression(trimmed.substr(0, and_pos)) &&
               valid_expression(trimmed.substr(and_pos + 2));
    }
    if (trimmed.front() == '!') return valid_expression(trimmed.substr(1));

    std::regex operation;
    std::smatch match;
    if (!GrepSafe::CompileRegex(R"((.+?)\s*(==|!=|>=|<=|>|<|~|!~)\s*(.+))", operation) ||
        !std::regex_match(trimmed, match, operation)) {
        return trimmed.front() == '.' &&
            trimmed.find_first_of(" \t\r\n()") == std::string::npos;
    }
    const std::string lhs = GrepStringUtils::Trim(match[1].str());
    std::string rhs = GrepStringUtils::Trim(match[3].str());
    if (lhs.empty() || lhs.front() != '.' || rhs.empty()) return false;
    if (rhs.size() >= 2 &&
        ((rhs.front() == '\'' && rhs.back() == '\'') ||
         (rhs.front() == '"' && rhs.back() == '"'))) {
        rhs = rhs.substr(1, rhs.size() - 2);
    } else if (rhs.front() == '.') {
        return rhs.find_first_of(" \t\r\n()") == std::string::npos;
    }
    if (match[2].str() == "~" || match[2].str() == "!~") {
        std::regex compiled;
        return GrepSafe::CompileRegex(rhs, compiled, std::regex::ECMAScript);
    }
    return true;
}

bool ObjectEvaluator::eval_expression(const std::string& expr, const Value& obj,
                                      const std::string& raw_line, bool ignore_case) const {
    if (expr.empty()) return true;
    std::string trimmed = GrepStringUtils::Trim(expr);
    while (trimmed.size() >= 2 && trimmed.front() == '(' && trimmed.back() == ')') {
        int depth = 0;
        bool balanced = true;
        char quote = '\0';
        for (size_t i = 0; i + 1 < trimmed.size(); ++i) {
            const char ch = trimmed[i];
            if (quote != '\0') {
                if (ch == quote) {
                    size_t slashes = 0, k = i;
                    while (k > 0 && trimmed[k - 1] == '\\') { ++slashes; --k; }
                    if ((slashes % 2) == 0) quote = '\0';
                }
                continue;
            }
            if (ch == '\'' || ch == '"') quote = ch;
            else if (ch == '(') ++depth;
            else if (ch == ')' && --depth == 0) { balanced = false; break; }
        }
        if (!balanced || depth != 1 || quote != '\0') break;
        trimmed = GrepStringUtils::Trim(trimmed.substr(1, trimmed.size() - 2));
    }

    const size_t or_pos = GrepStringUtils::TopLevelOperator(trimmed, "||");
    if (or_pos != std::string::npos) {
        return eval_expression(trimmed.substr(0, or_pos), obj, raw_line, ignore_case) ||
               eval_expression(trimmed.substr(or_pos + 2), obj, raw_line, ignore_case);
    }
    const size_t and_pos = GrepStringUtils::TopLevelOperator(trimmed, "&&");
    if (and_pos != std::string::npos) {
        return eval_expression(trimmed.substr(0, and_pos), obj, raw_line, ignore_case) &&
               eval_expression(trimmed.substr(and_pos + 2), obj, raw_line, ignore_case);
    }
    if (!trimmed.empty() && trimmed.front() == '!') {
        return !eval_expression(trimmed.substr(1), obj, raw_line, ignore_case);
    }

    std::regex op_regex;
    std::smatch match;
    if (GrepSafe::CompileRegex(R"((.+?)\s*(==|!=|>=|<=|>|<|~|!~)\s*(.+))", op_regex) &&
        std::regex_match(trimmed, match, op_regex)) {
        const std::string lhs_text = GrepStringUtils::Trim(match[1].str());
        const std::string op = match[2].str();
        const std::string rhs_text = GrepStringUtils::Trim(match[3].str());
        Value lhs = (!lhs_text.empty() && lhs_text.front() == '.') ? resolve_path(obj, lhs_text) : Value(lhs_text);
        Value rhs = (!rhs_text.empty() && rhs_text.front() == '.') ? resolve_path(obj, rhs_text) : Value(rhs_text);
        if (rhs_text.size() >= 2 &&
            ((rhs_text.front() == '"' && rhs_text.back() == '"') ||
             (rhs_text.front() == '\'' && rhs_text.back() == '\''))) {
            rhs = Value(rhs_text.substr(1, rhs_text.size() - 2));
        }
        if (op == "==") return lhs.to_string() == rhs.to_string();
        if (op == "!=") return lhs.to_string() != rhs.to_string();
        if (op == "~" || op == "!~") {
            static std::map<std::string, std::wregex> regex_cache;
            std::regex_constants::syntax_option_type flags =
                std::regex_constants::ECMAScript;
            if (ignore_case) flags |= std::regex_constants::icase;
            const std::string key = (ignore_case ? "i:" : "s:") + rhs.to_string();
            auto cached = regex_cache.find(key);
            if (cached == regex_cache.end()) {
                std::wregex compiled;
                if (!GrepSafe::CompileRegex(rhs.to_string(), compiled, flags)) return false;
                cached = regex_cache.emplace(key, std::move(compiled)).first;
            }
            const bool found = std::regex_search(
                GrepSafe::DecodeUtf8(lhs.to_string()).text, cached->second);
            return op == "~" ? found : !found;
        }
        const double lhs_number = lhs.to_number();
        const double rhs_number = rhs.to_number();
        if (op == "<") return lhs_number < rhs_number;
        if (op == "<=") return lhs_number <= rhs_number;
        if (op == ">") return lhs_number > rhs_number;
        if (op == ">=") return lhs_number >= rhs_number;
    }
    if (!trimmed.empty() && trimmed.front() == '.') return resolve_path(obj, trimmed).to_bool();
    return !trimmed.empty();
}
