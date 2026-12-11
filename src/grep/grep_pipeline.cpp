#include "grep.hpp"

#include <functional>
#include <unordered_set>

namespace {

bool WildcardMatch(const std::string& text, const std::string& pattern) {
    size_t text_pos = 0;
    size_t pattern_pos = 0;
    size_t star = std::string::npos;
    size_t star_text = 0;
    while (text_pos < text.size()) {
        if (pattern_pos < pattern.size() &&
            (pattern[pattern_pos] == '?' ||
             pattern[pattern_pos] == text[text_pos])) {
            ++pattern_pos;
            ++text_pos;
            continue;
        }
        if (pattern_pos < pattern.size() && pattern[pattern_pos] == '*') {
            star = pattern_pos++;
            star_text = text_pos;
            continue;
        }
        if (pattern_pos < pattern.size() && pattern[pattern_pos] == '[') {
            const size_t end = pattern.find(']', pattern_pos + 1);
            if (end != std::string::npos) {
                bool negate = pattern_pos + 1 < end && (pattern[pattern_pos + 1] == '!' ||
                                                       pattern[pattern_pos + 1] == '^');
                size_t item = pattern_pos + (negate ? 2 : 1);
                bool found = false;
                while (item < end) {
                    if (item + 2 < end && pattern[item + 1] == '-') {
                        const unsigned char value = static_cast<unsigned char>(text[text_pos]);
                        if (value >= static_cast<unsigned char>(pattern[item]) &&
                            value <= static_cast<unsigned char>(pattern[item + 2])) found = true;
                        item += 3;
                    } else {
                        if (pattern[item] == text[text_pos]) found = true;
                        ++item;
                    }
                }
                if (found != negate) {
                    pattern_pos = end + 1;
                    ++text_pos;
                    continue;
                }
            }
        }
        if (star == std::string::npos) return false;
        pattern_pos = star + 1;
        text_pos = ++star_text;
    }
    while (pattern_pos < pattern.size() && pattern[pattern_pos] == '*') ++pattern_pos;
    return pattern_pos == pattern.size();
}

bool MatchesAny(const std::string& name, const std::vector<std::string>& globs) {
    for (const auto& glob : globs) {
        if (WildcardMatch(name, glob)) return true;
    }
    return false;
}

struct InputLine {
    std::string text;
    unsigned long long offset = 0;
    long long number = 0;
};

std::vector<InputLine> SplitInput(const std::string& bytes) {
    std::vector<InputLine> lines;
    size_t start = 0;
    long long number = 1;
    for (size_t i = 0; i < bytes.size(); ++i) {
        if (bytes[i] != '\n') continue;
        std::string text = bytes.substr(start, i - start);
        if (!text.empty() && text.back() == '\r') text.pop_back();
        lines.push_back({std::move(text), static_cast<unsigned long long>(start), number++});
        start = i + 1;
    }
    if (start < bytes.size()) {
        lines.push_back({bytes.substr(start), static_cast<unsigned long long>(start), number});
    }
    return lines;
}

} // namespace

StreamProcessor::StreamProcessor(const GrepOptions& options, GrepEngine& grep_engine)
    : opts(options), engine(grep_engine) {}

bool StreamProcessor::CollectFilesRecursive(const fs::path& dir, std::vector<std::string>& files,
                                            std::vector<std::string>& errors) const {
    bool ok = true;
    std::unordered_set<std::string> visited;
    std::function<void(const fs::path&)> visit = [&](const fs::path& current) {
        std::error_code canonical_error;
        fs::path identity = fs::canonical(current, canonical_error);
        if (canonical_error) {
            errors.push_back(current.string() + ": " + canonical_error.message());
            ok = false;
            return;
        }
        std::string identity_key = identity.string();
#ifdef _WIN32
        std::transform(identity_key.begin(), identity_key.end(), identity_key.begin(),
            [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
#endif
        if (!visited.insert(identity_key).second) return;

        std::error_code iteration_error;
        fs::directory_iterator iterator(current, iteration_error);
        const fs::directory_iterator end;
        if (iteration_error) {
            errors.push_back(current.string() + ": " + iteration_error.message());
            ok = false;
            return;
        }
        for (; iterator != end; iterator.increment(iteration_error)) {
            if (iteration_error) {
                errors.push_back(current.string() + ": " + iteration_error.message());
                iteration_error.clear();
                ok = false;
                continue;
            }
            const fs::path path = iterator->path();
            std::error_code status_error;
            const fs::file_status link_status =
                iterator->symlink_status(status_error);
            if (status_error) {
                errors.push_back(path.string() + ": " + status_error.message());
                ok = false;
                continue;
            }
            bool link = fs::is_symlink(link_status);
#ifdef _WIN32
            if (!link) {
                const DWORD attributes = GetFileAttributesW(path.c_str());
                link = attributes != INVALID_FILE_ATTRIBUTES &&
                       (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
            }
#endif
            if (link && !opts.follow_symlinks) continue;
            fs::file_status status = link_status;
            if (link) {
                status = fs::status(path, status_error);
                if (status_error) {
                    errors.push_back(path.string() + ": " + status_error.message());
                    ok = false;
                    continue;
                }
            }
            if (fs::is_directory(status)) {
                if (!MatchesAny(path.filename().string(), opts.exclude_dir_globs)) {
                    visit(path);
                }
            } else if (fs::is_regular_file(status)) {
                const std::string name = path.filename().string();
                const bool included =
                    opts.include_globs.empty() || MatchesAny(name, opts.include_globs);
                const bool excluded = MatchesAny(name, opts.exclude_globs);
                if (included && !excluded) files.push_back(path.string());
            }
        }
        if (iteration_error) {
            errors.push_back(current.string() + ": " + iteration_error.message());
            ok = false;
        }
    };
    visit(dir);
    return ok;
}

StreamResult StreamProcessor::ProcessStream(std::istream& input, const std::string& filename,
                                             bool show_filename) {
    StreamResult output_result;
    std::string bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    if (input.bad()) {
        output_result.io_error = true;
        if (!opts.no_messages) std::cerr << "grep: " << filename << ": error reading input\n";
        return output_result;
    }

    const bool is_binary = GrepSafe::LooksBinary(bytes);
    const std::vector<InputLine> lines = SplitInput(bytes);
    std::vector<MatchResult> results(lines.size());
    std::vector<bool> matches(lines.size(), false);
    if (!(is_binary && opts.binary_action == "without-match")) {
        for (size_t i = 0; i < lines.size(); ++i) {
            results[i] = engine.evaluate_line(lines[i].text);
            matches[i] = results[i].matched;
            if (matches[i] && (opts.max_count < 0 ||
                               output_result.match_count < opts.max_count)) {
                ++output_result.match_count;
            } else if (matches[i]) {
                matches[i] = false;
            }
        }
    }

    if (opts.files_with_matches) {
        output_result.selected = output_result.match_count > 0;
        if (output_result.selected && !opts.quiet) {
            std::cout << filename << (opts.null_output ? '\0' : '\n');
        }
        return output_result;
    }
    if (opts.files_without_match) {
        output_result.selected = output_result.match_count == 0;
        if (output_result.selected && !opts.quiet) {
            std::cout << filename << (opts.null_output ? '\0' : '\n');
        }
        return output_result;
    }

    if (is_binary && opts.binary_action != "text") {
        output_result.selected = output_result.match_count > 0;
        if (output_result.selected && opts.binary_action == "binary" && !opts.quiet &&
            !opts.count_only) {
            std::cout << "Binary file " << filename << " matches\n";
        } else if (opts.count_only && !opts.quiet) {
            if (show_filename) std::cout << filename << ":";
            std::cout << output_result.match_count << '\n';
        }
        return output_result;
    }

    output_result.selected = output_result.match_count > 0;
    if (opts.quiet) return output_result;
    auto print_filename_prefix = [&](char separator) {
        if (!show_filename) return;
        if (opts.color) std::cout << COLOR_FILE;
        std::cout << filename;
        if (opts.color) std::cout << COLOR_RESET;
        if (opts.color) std::cout << COLOR_SEP;
        std::cout << separator;
        if (opts.color) std::cout << COLOR_RESET;
    };
    auto print_line_prefix = [&](const InputLine& line, char separator) {
        if (opts.byte_offset) std::cout << line.offset << separator;
        if (opts.line_number) {
            if (opts.color) std::cout << COLOR_LINE;
            std::cout << line.number;
            if (opts.color) std::cout << COLOR_RESET;
            if (opts.color) std::cout << COLOR_SEP;
            std::cout << separator;
            if (opts.color) std::cout << COLOR_RESET;
        }
    };

    if (opts.count_only) {
        print_filename_prefix(':');
        std::cout << output_result.match_count << '\n';
        return output_result;
    }

    std::vector<bool> print_line(lines.size(), false);
    for (size_t i = 0; i < lines.size(); ++i) {
        if (!matches[i]) continue;
        const size_t first = opts.before_context >= 0 &&
            static_cast<size_t>(opts.before_context) > i
            ? 0 : i - static_cast<size_t>(opts.before_context);
        const size_t last = (std::min)(lines.size() - 1,
            i + static_cast<size_t>(opts.after_context));
        for (size_t j = first; j <= last; ++j) print_line[j] = true;
    }
    bool printed_group = false;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (!print_line[i]) continue;
        if ((opts.before_context > 0 || opts.after_context > 0) &&
            printed_group && i > 0 && !print_line[i - 1]) {
            if (opts.color) std::cout << COLOR_SEP;
            std::cout << "--\n";
            if (opts.color) std::cout << COLOR_RESET;
        }
        printed_group = true;
        const char separator = matches[i] ? ':' : '-';
        MatchResult& result = results[i];
        const bool spans_refer_to_output = opts.extract_path.empty();
        if (opts.only_matching && matches[i] && spans_refer_to_output) {
            for (const auto& span : result.match_spans) {
                if (span.second == 0) continue;
                print_filename_prefix(separator);
                print_line_prefix(lines[i], separator);
                if (opts.color) std::cout << COLOR_MATCH;
                std::cout << result.text_to_display.substr(span.first, span.second);
                if (opts.color) std::cout << COLOR_RESET;
                std::cout << '\n';
            }
            continue;
        }
        print_filename_prefix(separator);
        print_line_prefix(lines[i], separator);
        if (opts.color && matches[i] && !result.match_spans.empty() && spans_refer_to_output) {
            std::sort(result.match_spans.begin(), result.match_spans.end());
            std::vector<std::pair<size_t, size_t>> spans;
            for (const auto& span : result.match_spans) {
                if (span.first >= result.text_to_display.size()) continue;
                const size_t end = (std::min)(result.text_to_display.size(),
                                              span.first + span.second);
                if (spans.empty() || span.first > spans.back().first + spans.back().second) {
                    spans.push_back({span.first, end - span.first});
                } else {
                    const size_t merged_end = (std::max)(
                        spans.back().first + spans.back().second, end);
                    spans.back().second = merged_end - spans.back().first;
                }
            }
            size_t last = 0;
            for (const auto& span : spans) {
                if (span.first > last) {
                    std::cout << result.text_to_display.substr(last, span.first - last);
                }
                std::cout << COLOR_MATCH << result.text_to_display.substr(span.first, span.second)
                          << COLOR_RESET;
                last = span.first + span.second;
            }
            std::cout << result.text_to_display.substr(last) << '\n';
        } else {
            std::cout << result.text_to_display << '\n';
        }
    }
    return output_result;
}
