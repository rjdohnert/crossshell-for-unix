#pragma once

#include <filesystem>
#include <string>
#include <variant>
#include <vector>
#include <cstdint>

#include <unordered_map>
#include <memory>

namespace fs = std::filesystem;

using ByteBuffer = std::vector<uint8_t>;

struct UserTypeInstance;

using Value = std::variant<
    std::monostate,                         // 0: Uninitialized / Nil
    int64_t,                                // 1: Exact 64-bit signed integer (% or &)
    double,                                 // 2: IEEE 754 64-bit float (# or !)
    bool,                                   // 3: Boolean truth value (TRUE / FALSE)
    std::string,                            // 4: UTF-8 string ($)
    ByteBuffer,                             // 5: Raw binary byte buffer
    std::shared_ptr<UserTypeInstance>       // 6: User-defined type (TYPE...END TYPE)
>;

struct UserTypeInstance {
    std::string typeName;
    std::unordered_map<std::string, Value> fields;

    std::shared_ptr<UserTypeInstance> clone() const;
};

extern fs::path g_virtualRoot;
extern bool g_sandboxDisabled;

bool isPathWithinRoot(const fs::path& root, const fs::path& target);
bool resolveSandboxPath(const std::string& inputPath, std::string& resolvedOut, std::string& errorOut);
std::string getSandboxRootDisplay();

bool isNumber(const Value& val);
bool isInt(const Value& val);
bool isDouble(const Value& val);
bool isBool(const Value& val);
bool isString(const Value& val);
bool isByteBuffer(const Value& val);
bool isUserType(const Value& val);

int64_t asInt64(const Value& val);
double asDouble(const Value& val);
std::string valueToString(const Value& val);
bool valueToBool(const Value& val);
ByteBuffer asByteBuffer(const Value& val);
std::string bytesToHex(const ByteBuffer& bytes);
ByteBuffer hexToBytes(const std::string& hex);

std::string ensureExtension(std::string filename, const std::string& defaultExt = ".bas");
void printErrorLine(const std::string& message);
void printHelp();
void printVersion();
void printKeywordHelp(const std::string& keyword);
