#include "less_app.hpp"

#include "less_engine.hpp"
#include "less_options.hpp"

#include <io.h>

#include <fstream>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace {
bool writeNonInteractive(std::istream& input, const std::string& filename, bool lineNumbers) {
    std::string line;
    size_t lineNumber = 0;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        ++lineNumber;
        if (lineNumbers) std::cout << lineNumber << " ";
        std::cout << line << '\n';
    }
    if (input.bad() || !std::cout) {
        std::cerr << "less: error reading or writing " << filename << "\n";
        return false;
    }
    return true;
}

bool readInteractive(std::istream& input, const std::string& filename,
    std::vector<std::string>& lines) {
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(std::move(line));
    }
    if (input.bad()) {
        std::cerr << "less: error reading " << filename << "\n";
        return false;
    }
    return true;
}
}

int LessApp::run(int argc, char* argv[]) {
    LessOptions options;
    if (!LessOptions::parse(argc, argv, options)) return 1;
    if (options.showHelp) {
        LessOptions::printHelp();
        return 0;
    }
    if (options.showVersion) {
        std::cout << "less 1.0\n";
        return 0;
    }

    const bool interactive = _isatty(_fileno(stdout)) != 0;
    int result = 0;
    for (const std::string& file : options.files) {
        std::ifstream inputFile;
        std::istream* input = nullptr;
        if (file == "-") {
            input = &std::cin;
        } else {
            inputFile.open(file, std::ios::binary);
            if (!inputFile) {
                std::cerr << "less: cannot open " << file << "\n";
                result = 1;
                continue;
            }
            input = &inputFile;
        }

        if (!interactive) {
            if (!writeNonInteractive(*input, file, options.showLineNumbers)) result = 1;
            continue;
        }

        std::vector<std::string> lines;
        if (!readInteractive(*input, file, lines)) {
            result = 1;
            continue;
        }
        TextPagerEngine pager(std::move(lines), file, options);
        pager.run();
    }
    return result;
}
