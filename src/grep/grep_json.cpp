#include "grep.hpp"

Value::Value() : type(NIL), data(nullptr) {}
Value::Value(bool b) : type(BOOL), data(b) {}
Value::Value(double d) : type(NUMBER), data(d) {}
Value::Value(const std::string& s) : type(STRING), data(s) {}
Value::Value(const char* s) : type(STRING), data(std::string(s)) {}
Value::Value(Array a) : type(ARRAY), data(std::move(a)) {}
Value::Value(Object o) : type(OBJECT), data(std::move(o)) {}

std::string Value::to_string() const {
    if (type == NIL) return "";
    if (type == BOOL) return std::get<bool>(data) ? "true" : "false";
    if (type == NUMBER) {
        const double number = std::get<double>(data);
        if (number == static_cast<long long>(number)) return std::to_string(static_cast<long long>(number));
        std::ostringstream stream;
        stream << std::setprecision(10) << number;
        return stream.str();
    }
    if (type == STRING) return std::get<std::string>(data);
    if (type == ARRAY) {
        std::string out = "[";
        const auto& array = std::get<Array>(data);
        for (size_t i = 0; i < array.size(); ++i) {
            out += array[i].to_string() + (i + 1 < array.size() ? ", " : "");
        }
        return out + "]";
    }
    if (type == OBJECT) {
        std::string out = "{";
        const auto& object = std::get<Object>(data);
        size_t index = 0;
        for (const auto& [key, value] : object) {
            out += "\"" + key + "\": " + value.to_string() + (++index < object.size() ? ", " : "");
        }
        return out + "}";
    }
    return "";
}

double Value::to_number() const {
    if (type == NUMBER) return std::get<double>(data);
    if (type == BOOL) return std::get<bool>(data) ? 1.0 : 0.0;
    if (type == STRING) {
        try { return std::stod(std::get<std::string>(data)); } catch (...) { return 0.0; }
    }
    return 0.0;
}

bool Value::to_bool() const {
    if (type == NIL) return false;
    if (type == BOOL) return std::get<bool>(data);
    if (type == NUMBER) return std::get<double>(data) != 0.0;
    if (type == STRING) return !std::get<std::string>(data).empty() && std::get<std::string>(data) != "0";
    if (type == ARRAY) return !std::get<Array>(data).empty();
    if (type == OBJECT) return !std::get<Object>(data).empty();
    return true;
}

Value Value::get_path(const std::string& key) const {
    if (type == OBJECT) {
        const auto& object = std::get<Object>(data);
        const auto it = object.find(key);
        if (it != object.end()) return it->second;
    } else if (type == ARRAY) {
        try {
            const size_t index = std::stoul(key);
            const auto& array = std::get<Array>(data);
            if (index < array.size()) return array[index];
        } catch (...) {}
    }
    return Value();
}

MiniJsonParser::MiniJsonParser(std::string source) : src(std::move(source)) {}

void MiniJsonParser::skip_ws() {
    while (pos < src.size() && std::isspace(static_cast<unsigned char>(src[pos]))) ++pos;
}

char MiniJsonParser::peek() {
    skip_ws();
    return pos < src.size() ? src[pos] : '\0';
}

char MiniJsonParser::get() {
    skip_ws();
    return pos < src.size() ? src[pos++] : '\0';
}

std::string MiniJsonParser::parse_string() {
    get();
    std::string out;
    while (pos < src.size()) {
        const char ch = src[pos++];
        if (ch == '"') break;
        if (ch == '\\' && pos < src.size()) {
            const char escaped = src[pos++];
            if (escaped == 'n') out += '\n';
            else if (escaped == 't') out += '\t';
            else if (escaped == 'r') out += '\r';
            else out += escaped;
        } else {
            out += ch;
        }
    }
    return out;
}

Value MiniJsonParser::parse_number() {
    const size_t start = pos;
    if (src[pos] == '-') ++pos;
    while (pos < src.size() &&
           (std::isdigit(static_cast<unsigned char>(src[pos])) || src[pos] == '.' ||
            src[pos] == 'e' || src[pos] == 'E' || src[pos] == '+' || src[pos] == '-')) {
        ++pos;
    }
    try {
        return Value(std::stod(src.substr(start, pos - start)));
    } catch (...) {
        return Value(0.0);
    }
}

Value MiniJsonParser::parse_value() {
    const char ch = peek();
    if (ch == '{') {
        get();
        Object object;
        while (peek() != '}' && peek() != '\0') {
            if (peek() == ',') { get(); continue; }
            const std::string key = parse_string();
            if (peek() == ':') get();
            object[key] = parse_value();
        }
        if (peek() == '}') get();
        return Value(std::move(object));
    }
    if (ch == '[') {
        get();
        Array array;
        while (peek() != ']' && peek() != '\0') {
            if (peek() == ',') { get(); continue; }
            array.push_back(parse_value());
        }
        if (peek() == ']') get();
        return Value(std::move(array));
    }
    if (ch == '"') return Value(parse_string());
    if (std::isdigit(static_cast<unsigned char>(ch)) || ch == '-') return parse_number();
    if (ch == 't' || ch == 'f') {
        std::string boolean;
        while (std::isalpha(static_cast<unsigned char>(peek()))) boolean += get();
        return Value(boolean == "true");
    }
    if (ch == 'n') {
        for (int i = 0; i < 4; ++i) get();
        return Value();
    }
    return Value();
}
