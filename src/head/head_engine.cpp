#include "head_engine.hpp"

#include "head_reporter.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <sstream>
#include <utility>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

HeadEngine::HeadEngine(HeadOptions options) : m_options(std::move(options)) {}

bool HeadEngine::stream(std::istream& input, long long limit, bool use_bytes, std::ostream& output) {
    if (limit <= 0) return true;
    if (use_bytes) {
        char buffer[4096];
        long long remaining = limit;
        while (remaining > 0) {
            const auto to_read = static_cast<std::streamsize>((std::min)(remaining, static_cast<long long>(sizeof(buffer))));
            input.read(buffer, to_read);
            const std::streamsize bytes_read = input.gcount();
            if (bytes_read > 0) {
                output.write(buffer, bytes_read);
                if (!output) return false;
                remaining -= bytes_read;
            }
            if (bytes_read < to_read) break;
        }
    } else {
        char ch = '\0';
        long long lines = 0;
        while (lines < limit && input.get(ch)) {
            output.put(ch);
            if (!output) return false;
            if (ch == '\n') ++lines;
        }
    }
    return !input.bad() && static_cast<bool>(output);
}

int HeadEngine::execute() {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif

    const bool show_headers = m_options.verbose ||
        (!m_options.quiet && m_options.files.size() > 1);
    HeadReporter reporter(m_options.outputFormat, m_options.pipeCommand);
    std::string reporter_error;
    if (!reporter.open(reporter_error)) {
        std::cerr << (reporter_error.empty() ? reporter.error() : reporter_error) << '\n';
        return 1;
    }

    std::ostream& output = reporter.stream();
    bool success = true;
    bool first_output = true;
    for (const auto& file : m_options.files) {
        const long long limit = m_options.useBytes ? m_options.byteCount : m_options.lineCount;
        if (file == "-") {
            if (!first_output && show_headers) output << '\n';
            if (show_headers) output << "==> standard input <==\n";
            if (!stream(std::cin, limit, m_options.useBytes, output)) {
                std::cerr << "head: failed processing standard input\n";
                success = false;
                break;
            }
            first_output = false;
            continue;
        }

        std::ifstream input(file, std::ios_base::in | std::ios_base::binary);
        if (!input.is_open()) {
            std::cerr << "head: " << file << ": cannot open input file\n";
            success = false;
            continue;
        }
        if (!first_output && show_headers) output << '\n';
        if (show_headers) output << "==> " << file << " <==\n";
        if (!stream(input, limit, m_options.useBytes, output)) {
            std::cerr << "head: " << file << ": failed while reading or writing\n";
            success = false;
            break;
        }
        first_output = false;
    }

    if (!reporter.finish(reporter_error)) {
        std::cerr << (reporter_error.empty() ? reporter.error() : reporter_error) << '\n';
        success = false;
    }
    return success ? 0 : 1;
}
