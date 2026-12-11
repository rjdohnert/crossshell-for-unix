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

#ifndef AWK_CONTEXT_HPP
#define AWK_CONTEXT_HPP

#include "value.hpp"
#include <cstdio>
#include <fstream>
#include <istream>
#include <map>
#include <memory>
#include <string>
#include <vector>

struct AwkRule {
    std::string pattern;
    std::string action;
};

struct AwkFunction {
    std::string name;
    std::vector<std::string> parameters;
    std::string body;
};

struct AwkOptions {
    std::string fs = " ";                   // Field separator
    std::string ofs = " ";                  // Output field separator
    bool has_header = false;                // -H Header mode
    bool is_csv = false;                    // --csv RFC 4180 CSV mode
    bool raw_bytes = false;                 // --bytes raw byte string mode (disables UTF-8)
    bool inplace_edit = false;              // --inplace in-place file editing
    std::string inplace_ext = "";           // Backup extension for --inplace
    bool check_syntax = false;              // --check dry-run syntax verification
    bool json_only = false;                 // -j
    bool text_only = false;                 // -t
    bool ignore_case = false;               // -i
    char record_delim = '\n';               // -0 null delimited
    std::string condition = "";             // -c
    std::string print_fmt = "";             // -p
    std::string begin_action = "";          // -B
    std::string end_action = "";            // -E
    std::vector<AwkRule> rules;
    std::map<std::string, AwkFunction> functions;
    std::map<std::string, Value> user_vars; // -v
    std::vector<std::string> source_scripts;// -e / --source
    bool posix_mode = false;
    bool traditional_mode = false;
    bool lint_mode = false;
    bool sandbox_mode = false;
    bool non_decimal_data = false;
    bool use_lc_numeric = false;
    bool bignum_mode = false;
    bool show_copyright = false;
    bool dump_variables = false;
    bool pretty_print = false;
    bool profile = false;
    std::string dump_variables_file = "awkvars.out";
    std::string pretty_print_file;
    std::string profile_file = "awkprof.out";
    bool end_of_options = false;
    std::vector<std::string> files;
    std::vector<std::string> object_sources;
    std::vector<std::string> script_files;
};

class ScriptLoader {
public:
    [[nodiscard]] std::string CleanLiteral(const std::string& raw) const;
    [[nodiscard]] bool ParseInlineScript(const std::string& script_text, AwkOptions& options, std::string& error) const;
    [[nodiscard]] bool LoadScriptFile(const std::string& path, AwkOptions& options, std::string& error) const;
};

struct RecordContext {
    long long NR = 0;                       // Record Number across all files
    long long FNR = 0;                      // Record Number in current file
    long long NF = 0;                       // Number of Fields
    std::string FILENAME = "-";
    std::string raw_line;
    std::vector<std::string> fields;        // $0, $1, $2...
    std::map<std::string, size_t> header_map;
    Value parsed_obj;
    bool is_object = false;
    const AwkOptions* opts = nullptr;

    // Runtime state & variable scoping (Suggestion 3 & 7)
    std::map<std::string, Value> global_vars;
    std::vector<std::map<std::string, Value>> local_scopes;
    std::vector<std::map<std::string, Value*>> local_aliases;
    std::map<std::string, long long> profile_counts;
    bool exit_requested = false;
    bool next_requested = false;
    bool break_requested = false;
    bool continue_requested = false;
    bool return_requested = false;
    Value return_value;
    int exit_status = 0;
    std::vector<bool> range_active;
    std::istream* current_input = nullptr;

    enum class GetlineSource { Current, File, Command };
    [[nodiscard]] int getline_next(const std::string& variable, GetlineSource source,
                                   const std::string& source_name);
    void write_output(const std::string& text, const std::string& destination, bool append, bool pipe);
    [[nodiscard]] bool close_destination(const std::string& destination);
    ~RecordContext();

    // Stream aggregations (Improvement 4)
    std::vector<double> stream_data;
    void collect_val(double d) { stream_data.push_back(d); }
    [[nodiscard]] double get_sum() const;
    [[nodiscard]] double get_min() const;
    [[nodiscard]] double get_max() const;
    [[nodiscard]] double get_avg() const;
    [[nodiscard]] double get_count() const { return static_cast<double>(stream_data.size()); }

    void push_scope();
    void pop_scope();
    Value* find_var(const std::string& name);
    void bind_alias(const std::string& name, Value* value);
    Value* ensure_var(const std::string& name);
    void set_local_var(const std::string& name, const Value& val);
    void set_var(const std::string& name, const Value& val);
    void set_nested_var(const std::string& base_var, const std::vector<std::string>& keys, const Value& val);
    void initialize_variables(const AwkOptions& options);

    static std::vector<std::string> ParseCsvLine(const std::string& line, char delim = ',');

    void load(const std::string& line, const AwkOptions& options, long long rec_nr, long long rec_fnr, const std::string& fname);
    [[nodiscard]] Value resolve(const std::string& raw_token) const;

private:
    std::map<std::string, std::unique_ptr<std::ifstream>> input_files;
    std::map<std::string, FILE*> input_pipes;
    std::map<std::string, std::unique_ptr<std::ofstream>> output_files;
    std::map<std::string, FILE*> output_pipes;
};

#endif // AWK_CONTEXT_HPP
