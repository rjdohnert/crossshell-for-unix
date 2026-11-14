#pragma once

#include "sed.hpp"
#include "parser.hpp"

class SedStringUtils {
public:
    static std::string TranslateReplacement(const std::string& rep);
    static std::string JsonEscape(const std::string& value);
#ifdef _WIN32
    static std::string WideUtf8(const wchar_t* value);
    static std::wstring Utf8ToWide(const std::string& value);
    static std::string VariantJson(const VARIANT& value);
#endif
};

class SedWindowsObjectLoader {
public:
#ifdef _WIN32
    static bool LoadRegistry(const std::string& spec, std::string& output, std::string& error);
    static bool LoadWmi(const std::string& spec, std::string& output, std::string& error);
#endif
    static bool LoadObjectInput(const std::string& source, std::string& output, std::string& error);
};

class Evaluator {
    static std::string trim(const std::string& s);

public:
    [[nodiscard]] bool eval_condition(const std::string& expr, const Value& obj,
                                      bool extended_regex, std::string& error) const;
    [[nodiscard]] bool match_address(const Address& addr, long long line_nr,
                                     const std::string& line, const Value& obj,
                                     bool extended_regex, std::string& error) const;
};

class SedEngine {
public:
    SedEngine(const std::vector<SedCommand>& commands, const SedOptions& options);
    [[nodiscard]] bool valid() const;
    [[nodiscard]] const std::string& error() const;
    [[nodiscard]] bool finished() const;
    [[nodiscard]] bool ProcessStream(std::istream& in, std::ostream& out, std::string& error) const;

private:
    const std::vector<SedCommand>& m_commands;
    const SedOptions& m_options;
    Evaluator m_evaluator;
    std::string m_error;
    mutable long long m_global_line_nr = 0;
    mutable bool m_quit = false;
};
