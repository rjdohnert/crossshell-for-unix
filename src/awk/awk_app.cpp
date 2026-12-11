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

#define _CRT_SECURE_NO_WARNINGS
#include "awk_app.hpp"
#include "win_loader.hpp"
#include <fstream>
#include <iostream>
#include <filesystem>
#include <clocale>
#include <locale>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace {
std::string PrettyAction(const std::string& action) {
    std::string result;
    int depth = 0;
    char quote = '\0';
    for (size_t i = 0; i < action.size(); ++i) {
        const char c = action[i];
        if (quote) {
            result.push_back(c);
            if (c == quote && (i == 0 || action[i - 1] != '\\')) quote = '\0';
            continue;
        }
        if (c == '"' || c == '\'') {
            quote = c;
            result.push_back(c);
        } else if (c == ';' && depth == 0) {
            result += "\n        ";
        } else if (c == '{') {
            ++depth;
            result += " {\n        ";
        } else if (c == '}') {
            if (depth > 0) --depth;
            result += "\n    }";
        } else if (c == '\n') {
            result += "\n        ";
        } else {
            result.push_back(c);
        }
    }
    size_t start = result.find_first_not_of(" \t\r\n");
    size_t end = result.find_last_not_of(" \t\r\n");
    return start == std::string::npos ? "" : result.substr(start, end - start + 1);
}
}

int AwkApplication::Run(int argc, char* argv[]) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    std::ios_base::sync_with_stdio(false);
    std::cin.tie(nullptr);

    AwkOptions opts;
    bool exitEarly = false;
    if (!m_parser.Parse(argc, argv, opts, exitEarly)) {
        return 2;
    }
    if (exitEarly) {
        return 0;
    }
    if (opts.use_lc_numeric) {
        if (std::setlocale(LC_NUMERIC, "") == nullptr) {
            std::cerr << "awk: warning: requested locale is unavailable; using C numeric locale\n";
        } else {
            try {
                std::locale::global(std::locale(""));
                std::cout.imbue(std::locale());
            } catch (const std::exception&) {
                std::cerr << "awk: warning: cannot imbue requested numeric locale\n";
            }
        }
    }

    std::string parse_error;
    for (const auto& script_file : opts.script_files) {
        if (!m_scriptLoader.LoadScriptFile(script_file, opts, parse_error)) {
            std::cerr << "awk: " << parse_error << "\n";
            return 2;
        }
    }
    for (const auto& source : opts.source_scripts) {
        if (!m_scriptLoader.ParseInlineScript(source, opts, parse_error)) {
            std::cerr << "awk: program error: " << parse_error << "\n";
            return 2;
        }
    }
    auto validate_fragment = [&](const std::string& label, const std::string& fragment, bool condition) {
        if (fragment.empty()) return true;
        AwkOptions validation;
        const std::string wrapped = condition ? fragment + " { }" : "BEGIN { " + fragment + " }";
        if (!m_scriptLoader.ParseInlineScript(wrapped, validation, parse_error)) {
            std::cerr << "awk: program error in " << label << ": " << parse_error << "\n";
            return false;
        }
        return true;
    };
    if (!validate_fragment("BEGIN action", opts.begin_action, false) ||
        !validate_fragment("END action", opts.end_action, false) ||
        !validate_fragment("condition", opts.condition, true) ||
        !validate_fragment("print action", opts.print_fmt, false)) return 2;

    if (opts.posix_mode || opts.traditional_mode) {
        if (opts.json_only || opts.text_only || opts.is_csv || opts.has_header ||
            opts.raw_bytes || opts.inplace_edit || opts.ignore_case ||
            opts.record_delim != '\n' || !opts.object_sources.empty() ||
            !opts.condition.empty() || !opts.print_fmt.empty()) {
            std::cerr << "awk: compatibility mode cannot be combined with CrossShell input, output, or editing extensions\n";
            return 2;
        }
    }
    if (opts.sandbox_mode) {
        if (!opts.object_sources.empty() || opts.inplace_edit ||
            (opts.dump_variables && opts.dump_variables_file != "-") ||
            (opts.pretty_print && opts.pretty_print_file != "-") ||
            (opts.profile && opts.profile_file != "-")) {
            std::cerr << "awk: sandbox mode forbids object sources and file-writing options\n";
            return 2;
        }
    }
    if (opts.pretty_print) {
        std::ostream* target = &std::cout;
        std::ofstream pretty_file;
        if (!opts.pretty_print_file.empty() && opts.pretty_print_file != "-") {
            pretty_file.open(opts.pretty_print_file, std::ios::binary | std::ios::trunc);
            if (!pretty_file) {
                std::cerr << "awk: cannot create pretty-print output '" << opts.pretty_print_file << "'\n";
                return 2;
            }
            target = &pretty_file;
        }
        for (const auto& [name, function] : opts.functions) {
            *target << "function " << name << "(";
            for (size_t i = 0; i < function.parameters.size(); ++i) {
                if (i) *target << ", ";
                *target << function.parameters[i];
            }
            *target << ") {\n        " << PrettyAction(function.body) << "\n}\n";
        }
        if (!opts.begin_action.empty()) *target << "BEGIN {\n        " << PrettyAction(opts.begin_action) << "\n}\n";
        for (const auto& rule : opts.rules) {
            if (!rule.pattern.empty()) *target << rule.pattern << " ";
            if (rule.action.empty()) *target << "\n";
            else *target << "{\n        " << PrettyAction(rule.action) << "\n}\n";
        }
        if (!opts.condition.empty() || !opts.print_fmt.empty()) {
            if (!opts.condition.empty()) *target << opts.condition << " ";
            if (opts.print_fmt.empty()) *target << "\n";
            else *target << "{\n        " << PrettyAction(opts.print_fmt) << "\n}\n";
        }
        if (!opts.end_action.empty()) *target << "END {\n        " << PrettyAction(opts.end_action) << "\n}\n";
        if (!target->good()) return 2;
        return 0;
    }

    if (opts.check_syntax) {
        std::cout << "Syntax OK\n";
        return 0;
    }

    long long total_records = 0;
    RecordContext ctx;
    ctx.initialize_variables(opts);
    ctx.current_input = &std::cin;
    int status = 0;
    bool runtime_failure = false;

    try {
        if (!opts.begin_action.empty()) {
            m_evaluator.execute_action(opts.begin_action, ctx);
        }
    } catch (const std::exception& ex) {
        std::cerr << "awk: " << ex.what() << "\n";
        runtime_failure = true;
        status = 2;
    }

    opts.files.insert(opts.files.end(), opts.object_sources.begin(), opts.object_sources.end());
    if (opts.files.empty()) {
        opts.files.push_back("-");
    }

    for (const auto& fname : opts.files) {
        if (runtime_failure || ctx.exit_requested) break;
        std::istream* stream_ptr = &std::cin;
        std::ifstream file_stream;
        std::istringstream object_stream;
        std::vector<char> file_buf(65536);

        std::streambuf* cout_buf = std::cout.rdbuf();
        std::ofstream inplace_out;
        std::string temp_fname;
        bool is_inplace_file = (opts.inplace_edit && fname != "-" && fname.rfind("registry:", 0) != 0 && fname.rfind("wmi:", 0) != 0);

        if (is_inplace_file) {
            temp_fname = fname + ".tmp.csawk." + std::to_string(
#ifdef _WIN32
                static_cast<unsigned long long>(GetCurrentProcessId())
#else
                0ULL
#endif
            );
            std::error_code ignored;
            std::filesystem::remove(temp_fname, ignored);
            inplace_out.open(temp_fname, std::ios::binary);
            if (!inplace_out.is_open()) {
                std::cerr << "awk: cannot create inplace temporary file '" << temp_fname << "'\n";
                status = 2;
                runtime_failure = true;
                break;
            }
            std::cout.rdbuf(inplace_out.rdbuf());
        }

        if (fname.rfind("registry:", 0) == 0 || fname.rfind("wmi:", 0) == 0) {
            std::string content, error;
            if (!WindowsObjectLoader::LoadObjectInput(fname, content, error)) {
                std::cerr << "awk: " << error << "\n";
                status = 2;
                runtime_failure = true;
                continue;
            }
            object_stream.str(std::move(content));
            stream_ptr = &object_stream;
        } else if (fname != "-") {
            file_stream.rdbuf()->pubsetbuf(file_buf.data(), file_buf.size());
            file_stream.open(fname, std::ios::binary);
            if (!file_stream.is_open()) {
                std::cerr << "awk: fatal: cannot open file '" << fname << "'\n";
                if (is_inplace_file && inplace_out.is_open()) {
                    std::cout.rdbuf(cout_buf);
                    inplace_out.close();
                    std::remove(temp_fname.c_str());
                }
                status = 2;
                runtime_failure = true;
                continue;
            }
            stream_ptr = &file_stream;
        }

        std::string line;
        long long file_records = 0;
        bool header_processed = false;
        ctx.current_input = stream_ptr;

        while (std::getline(*stream_ptr, line, opts.record_delim)) {
            if (opts.is_csv) {
                auto count_quotes = [](const std::string& s) {
                    size_t q = 0;
                    for (char c : s) if (c == '"') q++;
                    return q;
                };
                while ((count_quotes(line) % 2) != 0) {
                    std::string next_part;
                    if (!std::getline(*stream_ptr, next_part, opts.record_delim)) break;
                    line += "\n" + next_part;
                }
            }
            if (!line.empty() && line.back() == '\r') line.pop_back();

            if (opts.has_header && !header_processed) {
                ctx.header_map.clear();
                std::vector<std::string> cols;
                std::string effective_fs = opts.fs;
                const auto global_fs = ctx.global_vars.find("FS");
                if (global_fs != ctx.global_vars.end()) effective_fs = global_fs->second.to_string();
                if (opts.is_csv) {
                    char d = (effective_fs.empty() || effective_fs == " ") ? ',' : effective_fs[0];
                    cols = RecordContext::ParseCsvLine(line, d);
                } else if (effective_fs.empty()) {
                    for (char byte : line) cols.emplace_back(1, byte);
                } else if (effective_fs == " ") {
                    std::istringstream iss(line);
                    std::string tok;
                    while (iss >> tok) cols.push_back(tok);
                } else {
                    size_t start = 0, end;
                    while ((end = line.find(effective_fs, start)) != std::string::npos) {
                        cols.push_back(line.substr(start, end - start));
                        start = end + effective_fs.length();
                    }
                    cols.push_back(line.substr(start));
                }
                for (size_t c = 0; c < cols.size(); ++c) {
                    std::string col_name = cols[c];
                    if (col_name.size() >= 2 && col_name.front() == '"' && col_name.back() == '"') {
                        col_name = col_name.substr(1, col_name.size() - 2);
                    }
                    ctx.header_map[col_name] = c + 1;
                }
                header_processed = true;
                continue;
            }

            total_records++;
            file_records++;
            ctx.load(line, opts, total_records, file_records, fname);

            try {
                const bool passes_condition = m_evaluator.eval_condition(opts.condition, ctx);
                if (passes_condition && !opts.rules.empty()) {
                    for (size_t rule_index = 0; rule_index < opts.rules.size(); ++rule_index) {
                        const auto& rule = opts.rules[rule_index];
                        if (!m_evaluator.eval_pattern(rule.pattern, rule_index, ctx)) continue;
                        if (opts.profile) ++ctx.profile_counts[std::to_string(rule_index + 1)];
                        if (rule.action.empty()) {
                            std::cout << ctx.raw_line << "\n";
                        } else {
                            ctx.push_scope();
                            m_evaluator.execute_action(rule.action, ctx);
                            ctx.pop_scope();
                            if (ctx.next_requested) break;
                        }
                    }
                    if (!ctx.next_requested && !opts.print_fmt.empty()) {
                        ctx.push_scope();
                        m_evaluator.execute_action(opts.print_fmt, ctx);
                        ctx.pop_scope();
                    }
                } else if (passes_condition) {
                    if (opts.print_fmt.empty()) {
                        std::cout << ctx.raw_line << "\n";
                    } else {
                        ctx.push_scope();
                        m_evaluator.execute_action(opts.print_fmt, ctx);
                        ctx.pop_scope();
                    }
                }
            } catch (const std::exception& ex) {
                std::cerr << "awk: runtime error at " << fname << ":" << file_records << ": " << ex.what() << "\n";
                status = 2;
                runtime_failure = true;
                break;
            }
            total_records = ctx.NR;
            file_records = ctx.FNR;
            if (ctx.next_requested) {
                ctx.next_requested = false;
                continue;
            }
            if (ctx.exit_requested) break;
        }
        if (stream_ptr->bad()) {
            std::cerr << "awk: read error while processing '" << fname << "'\n";
            status = 2;
            runtime_failure = true;
        }

        if (is_inplace_file && inplace_out.is_open()) {
            std::cout.rdbuf(cout_buf);
            inplace_out.flush();
            const bool output_ok = inplace_out.good();
            inplace_out.close();
            file_stream.close();
            if (runtime_failure || !output_ok) {
                std::remove(temp_fname.c_str());
                status = 2;
                continue;
            }
            bool replaced = false;
            if (!opts.inplace_ext.empty()) {
                std::string bak = fname + opts.inplace_ext;
                std::remove(bak.c_str());
#ifdef _WIN32
                if (MoveFileExA(fname.c_str(), bak.c_str(), MOVEFILE_WRITE_THROUGH) == 0) {
                    std::cerr << "awk: cannot create backup '" << bak << "'\n";
                    std::remove(temp_fname.c_str());
                    status = 2;
                    continue;
                }
                replaced = MoveFileExA(temp_fname.c_str(), fname.c_str(), MOVEFILE_WRITE_THROUGH) != 0;
                if (!replaced) MoveFileExA(bak.c_str(), fname.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
#else
                if (std::rename(fname.c_str(), bak.c_str()) != 0) {
                    std::remove(temp_fname.c_str());
                    status = 2;
                    continue;
                }
                replaced = std::rename(temp_fname.c_str(), fname.c_str()) == 0;
                if (!replaced) std::rename(bak.c_str(), fname.c_str());
#endif
            } else {
#ifdef _WIN32
                replaced = MoveFileExA(temp_fname.c_str(), fname.c_str(),
                                       MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
                replaced = std::rename(temp_fname.c_str(), fname.c_str()) == 0;
#endif
            }
            if (!replaced) {
                std::cerr << "awk: atomic replacement failed for '" << fname << "'\n";
                std::remove(temp_fname.c_str());
                status = 2;
            }
        }
    }

    if (!opts.end_action.empty()) {
        try {
            m_evaluator.execute_action(opts.end_action, ctx);
        } catch (const std::exception& ex) {
            std::cerr << "awk: " << ex.what() << "\n";
            status = 2;
        }
    }

    if (ctx.exit_requested && ctx.exit_status != 0) status = ctx.exit_status;

    if (opts.dump_variables) {
        std::ostream* output = &std::cout;
        std::ofstream dump_file;
        if (opts.dump_variables_file != "-") {
            dump_file.open(opts.dump_variables_file, std::ios::binary | std::ios::trunc);
            if (!dump_file) {
                std::cerr << "awk: cannot write variable dump '" << opts.dump_variables_file << "'\n";
                status = 2;
            } else {
                output = &dump_file;
            }
        }
        if (dump_file || opts.dump_variables_file == "-") {
            *output << "NR = " << ctx.NR << "\nFNR = " << ctx.FNR << "\nNF = " << ctx.NF
                    << "\nFILENAME = " << ctx.FILENAME << "\nFS = " << opts.fs
                    << "\nOFS = " << opts.ofs << "\n";
            for (const auto& [name, value] : ctx.global_vars) *output << name << " = " << value.to_string() << "\n";
        }
    }
    if (opts.profile) {
        std::ostream* output = &std::cout;
        std::ofstream profile_file;
        if (opts.profile_file != "-") {
            profile_file.open(opts.profile_file, std::ios::binary | std::ios::trunc);
            output = profile_file ? &profile_file : &std::cout;
            if (!profile_file) status = 2;
        }
        *output << "# awk rule execution profile\n";
        for (const auto& [rule, count] : ctx.profile_counts) *output << "rule " << rule << ": " << count << "\n";
    }

    return status;
}
