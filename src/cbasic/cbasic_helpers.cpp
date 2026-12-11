#include "cbasic_common.hpp"
#include <cmath>
#include <iostream>
#include <sstream>
#include <iomanip>
#include <limits>

fs::path g_virtualRoot;
bool g_sandboxDisabled = false;

bool isPathWithinRoot(const fs::path& root, const fs::path& target) {
    auto rootIt = root.begin();
    auto targetIt = target.begin();
    for (; rootIt != root.end(); ++rootIt, ++targetIt) {
        if (targetIt == target.end() || *rootIt != *targetIt) {
            return false;
        }
    }
    return true;
}

bool resolveSandboxPath(const std::string& inputPath, std::string& resolvedOut, std::string& errorOut) {
    if (inputPath.empty()) {
        errorOut = "Empty path is not allowed.";
        return false;
    }

    std::error_code ec;
    if (g_sandboxDisabled) {
        fs::path requested(inputPath);
        fs::path target = fs::absolute(requested, ec).lexically_normal();
        if (ec) {
            errorOut = "Invalid path.";
            return false;
        }
        resolvedOut = target.string();
        return true;
    }
    fs::path root = fs::absolute(g_virtualRoot, ec).lexically_normal();
    if (ec) {
        errorOut = "Sandbox root is unavailable.";
        return false;
    }
    root = fs::weakly_canonical(root, ec);
    if (ec) {
        errorOut = "Sandbox root is unavailable.";
        return false;
    }

    fs::path requested(inputPath);
    fs::path combined = requested.is_absolute() ? requested : (root / requested);
    fs::path target = fs::absolute(combined, ec).lexically_normal();
    if (ec) {
        errorOut = "Invalid path.";
        return false;
    }
    target = fs::weakly_canonical(target, ec);
    if (ec) {
        errorOut = "Invalid path.";
        return false;
    }

    if (!isPathWithinRoot(root, target)) {
        errorOut = "Path escapes sandbox: " + inputPath;
        return false;
    }

    resolvedOut = target.string();
    return true;
}

std::string getSandboxRootDisplay() {
    std::error_code ec;
    fs::path root = fs::absolute(g_virtualRoot, ec).lexically_normal();
    if (ec) return g_virtualRoot.string();
    return root.string();
}

bool isNumber(const Value& val) {
    return std::holds_alternative<int64_t>(val) ||
           std::holds_alternative<double>(val) ||
           std::holds_alternative<bool>(val);
}

bool isInt(const Value& val) {
    return std::holds_alternative<int64_t>(val);
}

bool isDouble(const Value& val) {
    return std::holds_alternative<double>(val);
}

bool isBool(const Value& val) {
    return std::holds_alternative<bool>(val);
}

bool isString(const Value& val) {
    return std::holds_alternative<std::string>(val);
}

bool isByteBuffer(const Value& val) {
    return std::holds_alternative<ByteBuffer>(val);
}

std::shared_ptr<UserTypeInstance> UserTypeInstance::clone() const {
    auto copy = std::make_shared<UserTypeInstance>();
    copy->typeName = typeName;
    copy->fields = fields;
    return copy;
}

bool isUserType(const Value& val) {
    return std::holds_alternative<std::shared_ptr<UserTypeInstance>>(val);
}

int64_t asInt64(const Value& val) {
    if (std::holds_alternative<int64_t>(val)) return std::get<int64_t>(val);
    if (std::holds_alternative<double>(val)) return static_cast<int64_t>(std::llround(std::get<double>(val)));
    if (std::holds_alternative<bool>(val)) return std::get<bool>(val) ? 1 : 0;
    if (std::holds_alternative<std::string>(val)) {
        try {
            return std::stoll(std::get<std::string>(val), nullptr, 0);
        } catch (...) {
            return 0;
        }
    }
    if (std::holds_alternative<ByteBuffer>(val)) return static_cast<int64_t>(std::get<ByteBuffer>(val).size());
    return 0;
}

double asDouble(const Value& val) {
    if (std::holds_alternative<double>(val)) return std::get<double>(val);
    if (std::holds_alternative<int64_t>(val)) return static_cast<double>(std::get<int64_t>(val));
    if (std::holds_alternative<bool>(val)) return std::get<bool>(val) ? 1.0 : 0.0;
    if (std::holds_alternative<std::string>(val)) {
        try {
            return std::stod(std::get<std::string>(val));
        } catch (...) {
            return 0.0;
        }
    }
    if (std::holds_alternative<ByteBuffer>(val)) return static_cast<double>(std::get<ByteBuffer>(val).size());
    return 0.0;
}

std::string bytesToHex(const ByteBuffer& bytes) {
    std::ostringstream oss;
    oss << std::hex << std::uppercase << std::setfill('0');
    for (uint8_t b : bytes) {
        oss << std::setw(2) << static_cast<int>(b);
    }
    return oss.str();
}

ByteBuffer hexToBytes(const std::string& hex) {
    ByteBuffer bytes;
    std::string clean;
    for (char c : hex) {
        if (std::isxdigit(static_cast<unsigned char>(c))) clean += c;
    }
    if (clean.size() % 2 != 0) clean = "0" + clean;
    for (size_t i = 0; i < clean.size(); i += 2) {
        std::string byteStr = clean.substr(i, 2);
        try {
            uint8_t byteVal = static_cast<uint8_t>(std::stoul(byteStr, nullptr, 16));
            bytes.push_back(byteVal);
        } catch (...) {}
    }
    return bytes;
}

ByteBuffer asByteBuffer(const Value& val) {
    if (std::holds_alternative<ByteBuffer>(val)) return std::get<ByteBuffer>(val);
    if (std::holds_alternative<std::string>(val)) {
        const std::string& s = std::get<std::string>(val);
        return ByteBuffer(s.begin(), s.end());
    }
    return ByteBuffer();
}

std::string valueToString(const Value& val) {
    if (std::holds_alternative<int64_t>(val)) {
        return std::to_string(std::get<int64_t>(val));
    }
    if (std::holds_alternative<double>(val)) {
        double d = std::get<double>(val);
        if (std::floor(d) == d && !std::isinf(d) && !std::isnan(d) &&
            d >= static_cast<double>(std::numeric_limits<int64_t>::min()) &&
            d <= static_cast<double>(std::numeric_limits<int64_t>::max())) {
            return std::to_string(static_cast<long long>(d));
        }
        std::ostringstream oss;
        oss << d;
        return oss.str();
    }
    if (std::holds_alternative<bool>(val)) {
        return std::get<bool>(val) ? "TRUE" : "FALSE";
    }
    if (std::holds_alternative<std::string>(val)) {
        return std::get<std::string>(val);
    }
    if (std::holds_alternative<ByteBuffer>(val)) {
        const auto& b = std::get<ByteBuffer>(val);
        return "<Buffer len=" + std::to_string(b.size()) + " hex=" + bytesToHex(b).substr(0, 32) + (b.size() > 16 ? "..." : "") + ">";
    }
    if (std::holds_alternative<std::shared_ptr<UserTypeInstance>>(val)) {
        auto inst = std::get<std::shared_ptr<UserTypeInstance>>(val);
        if (!inst) return "{}";
        std::string s = "{";
        bool first = true;
        for (const auto& kv : inst->fields) {
            if (!first) s += ", ";
            first = false;
            s += kv.first + ": " + valueToString(kv.second);
        }
        s += "}";
        return s;
    }
    return "";
}

bool valueToBool(const Value& val) {
    if (std::holds_alternative<bool>(val)) return std::get<bool>(val);
    if (std::holds_alternative<int64_t>(val)) return std::get<int64_t>(val) != 0;
    if (std::holds_alternative<double>(val)) return std::get<double>(val) != 0.0;
    if (std::holds_alternative<std::string>(val)) return !std::get<std::string>(val).empty();
    if (std::holds_alternative<ByteBuffer>(val)) return !std::get<ByteBuffer>(val).empty();
    if (std::holds_alternative<std::shared_ptr<UserTypeInstance>>(val)) return std::get<std::shared_ptr<UserTypeInstance>>(val) != nullptr;
    return false;
}

std::string ensureExtension(std::string filename, const std::string& defaultExt) {
    size_t first = filename.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    size_t last = filename.find_last_not_of(" \t\r\n");
    filename = filename.substr(first, (last - first + 1));

    if (filename.length() >= 2 && filename.front() == '"' && filename.back() == '"') {
        filename = filename.substr(1, filename.length() - 2);
    }

    first = filename.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    last = filename.find_last_not_of(" \t\r\n");
    filename = filename.substr(first, (last - first + 1));

    if (filename.find_last_of('.') == std::string::npos) {
        filename += defaultExt;
    }
    return filename;
}

void printErrorLine(const std::string& message) {
    std::cerr << "\033[31m" << message << "\033[0m" << std::endl;
}
