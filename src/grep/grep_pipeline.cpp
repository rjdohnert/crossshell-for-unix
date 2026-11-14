#include "grep.hpp"

StreamProcessor::StreamProcessor(const GrepOptions& options, GrepEngine& grep_engine)
    : opts(options), engine(grep_engine) {}

void StreamProcessor::CollectFilesRecursive(const fs::path& dir, std::vector<std::string>& files) const {
    std::error_code error;
    for (const auto& entry : fs::recursive_directory_iterator(dir, error)) {
        if (entry.is_regular_file()) files.push_back(entry.path().string());
    }
}

long long StreamProcessor::ProcessStream(std::istream& input, const std::string& filename, bool show_filename) {
    auto print_filename_prefix = [&](char separator) {
        if (!show_filename) return;
        if (opts.color) std::cout << COLOR_FILE;
        std::cout << filename;
        if (opts.color) std::cout << COLOR_SEP;
        std::cout << separator;
        if (opts.color) std::cout << COLOR_RESET;
    };
    auto print_line_prefix = [&](long long line_number, char separator) {
        if (!opts.line_number) return;
        if (opts.color) std::cout << COLOR_LINE;
        std::cout << line_number;
        if (opts.color) std::cout << COLOR_SEP;
        std::cout << separator;
        if (opts.color) std::cout << COLOR_RESET;
    };

    std::string raw_line;
    long long line_number = 0;
    long long match_count = 0;
    unsigned long long byte_offset = 0;
    int after_context_left = 0;
    std::deque<ContextLine> before_buffer;
    if (opts.max_count == 0) raw_line.clear();

    while (opts.max_count != 0 && std::getline(input, raw_line)) {
        const unsigned long long line_offset = byte_offset;
        byte_offset += raw_line.size() + 1;
        if (!opts.text_mode && raw_line.find('\0') != std::string::npos) {
            if (opts.binary_files_without_match) return 0;
            if (!opts.binary_mode) {
                if (!opts.no_messages && !opts.quiet) std::cerr << "grep: " << filename << ": binary file matches\n";
                return 1;
            }
        }
        if (!raw_line.empty() && raw_line.back() == '\r') raw_line.pop_back();
        ++line_number;

        MatchResult result = engine.evaluate_line(raw_line);
        if (result.matched) {
            ++match_count;
            if (opts.files_with_matches) {
                if (!opts.quiet) std::cout << filename << (opts.null_output ? '\0' : '\n');
                return match_count;
            }
            if (opts.quiet) return match_count;
            if (opts.count_only) {
                if (opts.max_count > 0 && match_count >= opts.max_count) break;
                continue;
            }

            while (!before_buffer.empty()) {
                const auto& buffered = before_buffer.front();
                print_filename_prefix('-');
                print_line_prefix(buffered.line_num, '-');
                std::cout << buffered.line << (opts.null_output ? '\0' : '\n');
                before_buffer.pop_front();
            }
            print_filename_prefix(':');
            if (opts.byte_offset) std::cout << line_offset << ":";
            print_line_prefix(line_number, ':');

            const bool spans_refer_to_output = opts.key_path.empty() && opts.extract_path.empty();
            if (opts.only_matching && spans_refer_to_output) {
                for (const auto& span : result.match_spans) {
                    if (span.second == 0) continue;
                    if (opts.color) std::cout << COLOR_MATCH;
                    std::cout << result.text_to_display.substr(span.first, span.second);
                    if (opts.color) std::cout << COLOR_RESET;
                    std::cout << (opts.null_output ? '\0' : '\n');
                }
            } else if (opts.color && !result.match_spans.empty() && spans_refer_to_output) {
                std::sort(result.match_spans.begin(), result.match_spans.end());
                std::vector<std::pair<size_t, size_t>> merged;
                for (const auto& span : result.match_spans) {
                    if (span.first >= result.text_to_display.size()) continue;
                    const size_t end = (std::min)(result.text_to_display.size(), span.first + span.second);
                    if (merged.empty() || span.first > merged.back().first + merged.back().second) {
                        merged.push_back({span.first, end - span.first});
                    } else {
                        const size_t merged_end = (std::max)(merged.back().first + merged.back().second, end);
                        merged.back().second = merged_end - merged.back().first;
                    }
                }
                size_t last = 0;
                for (const auto& span : merged) {
                    if (span.first > last) std::cout << result.text_to_display.substr(last, span.first - last);
                    std::cout << COLOR_MATCH << result.text_to_display.substr(span.first, span.second) << COLOR_RESET;
                    last = span.first + span.second;
                }
                if (last < result.text_to_display.size()) std::cout << result.text_to_display.substr(last);
                std::cout << (opts.null_output ? '\0' : '\n');
            } else {
                std::cout << result.text_to_display << (opts.null_output ? '\0' : '\n');
            }

            after_context_left = opts.after_context;
            if (opts.max_count > 0 && match_count >= opts.max_count) break;
        } else {
            if (opts.files_without_match || opts.count_only || opts.files_with_matches) continue;
            if (after_context_left > 0) {
                print_filename_prefix('-');
                print_line_prefix(line_number, '-');
                std::cout << raw_line << (opts.null_output ? '\0' : '\n');
                --after_context_left;
            } else if (opts.before_context > 0) {
                before_buffer.push_back({line_number, raw_line});
                if (static_cast<int>(before_buffer.size()) > opts.before_context) before_buffer.pop_front();
            }
        }
    }

    if (opts.files_without_match && match_count == 0) {
        if (!opts.quiet) std::cout << filename << (opts.null_output ? '\0' : '\n');
        return 1;
    }
    if (opts.count_only && !opts.quiet) {
        print_filename_prefix(':');
        std::cout << match_count << (opts.null_output ? '\0' : '\n');
    }
    return match_count;
}
