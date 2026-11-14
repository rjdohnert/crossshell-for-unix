#ifndef CROSSSHELL_GREP_HPP
#define CROSSSHELL_GREP_HPP

#include <cerrno>
#include <cctype>
#include <cstdlib>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <regex>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wbemidl.h>
#include <comdef.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace GrepSafe {
bool ParseInteger(const std::string& text, int& value);
bool CompileRegex(const std::string& pattern, std::regex& re,
                  std::regex::flag_type flags = std::regex::ECMAScript,
                  std::string* error = nullptr);
}

class GrepStringUtils {
public:
    static size_t TopLevelOperator(const std::string& expression, const std::string& op);
    static std::string Trim(const std::string& value);
    static std::string JsonEscape(const std::string& value);
#ifdef _WIN32
    static std::string WideUtf8(const wchar_t* value);
    static std::string VariantJson(const VARIANT& value);
#endif
};

class GrepWindowsObjectLoader {
public:
#ifdef _WIN32
    static bool LoadRegistry(const std::string& spec, std::string& output, std::string& error);
    static bool LoadWmi(const std::string& spec, std::string& output, std::string& error);
#endif
    static bool LoadObjectInput(const std::string& source, std::string& output, std::string& error);
};

struct Value;
using Object = std::map<std::string, Value>;
using Array = std::vector<Value>;

struct Value {
    enum Type { NIL, BOOL, NUMBER, STRING, ARRAY, OBJECT } type = NIL;
    std::variant<std::nullptr_t, bool, double, std::string, Array, Object> data;

    Value();
    Value(bool b);
    Value(double d);
    Value(const std::string& s);
    Value(const char* s);
    Value(Array a);
    Value(Object o);
    std::string to_string() const;
    double to_number() const;
    bool to_bool() const;
    Value get_path(const std::string& key) const;
};

class MiniJsonParser {
    std::string src;
    size_t pos = 0;
    void skip_ws();
    char peek();
    char get();
    std::string parse_string();
    Value parse_number();
public:
    explicit MiniJsonParser(std::string s);
    Value parse_value();
};

struct GrepOptions {
    std::vector<std::string> patterns;
    std::string key_path;
    std::string where_expr;
    std::string extract_path;
    bool ignore_case = false;
    bool invert_match = false;
    bool fixed_strings = false;
    bool extended_regex = false;
    bool quiet = false;
    bool no_messages = false;
    bool text_mode = false;
    bool byte_offset = false;
    bool null_output = false;
    bool binary_files_without_match = false;
    bool binary_mode = false;
    bool word_regexp = false;
    bool line_regexp = false;
    bool line_number = false;
    bool count_only = false;
    bool files_with_matches = false;
    bool files_without_match = false;
    bool only_matching = false;
    bool with_filename = false;
    bool no_filename = false;
    bool recursive = false;
    bool json_mode = false;
    bool text_only = false;
    bool color = true;
    bool color_explicit = false;
    std::string directory_action = "read";
    std::string devices_action = "read";
    int max_count = -1;
    int before_context = 0;
    int after_context = 0;
    std::vector<std::string> file_paths;
    std::vector<std::string> object_sources;
};

extern const std::string COLOR_RESET;
extern const std::string COLOR_MATCH;
extern const std::string COLOR_FILE;
extern const std::string COLOR_LINE;
extern const std::string COLOR_SEP;

class ObjectEvaluator {
public:
    Value resolve_path(const Value& root, const std::string& path_str) const;
    bool eval_expression(const std::string& expr, const Value& obj,
                         const std::string& raw_line, bool ignore_case = false) const;
};

struct MatchResult {
    bool matched = false;
    std::string text_to_display;
    std::vector<std::pair<size_t, size_t>> match_spans;
};

class GrepEngine {
    GrepOptions opts;
    std::vector<std::regex> compiled_regexes;
    ObjectEvaluator object_evaluator;
    std::string compile_error;
public:
    explicit GrepEngine(GrepOptions o);
    bool valid() const;
    const std::string& error() const;
    MatchResult evaluate_line(const std::string& line);
private:
    std::string resolve_output_text(const Value& obj, const std::string& raw);
};

struct ContextLine {
    long long line_num;
    std::string line;
};

class StreamProcessor {
public:
    StreamProcessor(const GrepOptions& options, GrepEngine& grep_engine);
    void CollectFilesRecursive(const fs::path& dir, std::vector<std::string>& files) const;
    long long ProcessStream(std::istream& in, const std::string& filename, bool show_filename);
private:
    const GrepOptions& opts;
    GrepEngine& engine;
};

class OptionParser {
public:
    static void DisplayHelp();
    static void DisplayVersion();
    bool Parse(int argc, char* argv[], GrepOptions& opts, bool& exit_early) const;
};

class GrepApplication {
private:
    OptionParser parser;
public:
    int Run(int argc, char* argv[]);
};

#endif
