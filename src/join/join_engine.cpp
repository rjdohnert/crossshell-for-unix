#include "join_engine.hpp"

#include "join_options.hpp"
#include "join_reporter.hpp"

#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {
using Fields = std::vector<std::wstring>;

Fields splitFields(const std::wstring& line, wchar_t delimiter) {
    Fields fields;
    if (delimiter == L'\0') {
        std::wstringstream stream(line);
        for (std::wstring field; stream >> field;) fields.push_back(std::move(field));
        return fields;
    }

    size_t start = 0;
    for (size_t pos = 0; pos <= line.size(); ++pos) {
        if (pos == line.size() || line[pos] == delimiter) {
            fields.push_back(line.substr(start, pos - start));
            start = pos + 1;
        }
    }
    return fields;
}

std::wstring buildJoinedLine(const Fields& left, size_t leftKey,
    const Fields& right, size_t rightKey, wchar_t delimiter) {
    const wchar_t outputDelimiter = delimiter == L'\0' ? L' ' : delimiter;
    std::wstring line;
    bool first = true;
    const auto append = [&](const std::wstring& field, std::wstring& output, bool& isFirst) {
        if (!isFirst) output += outputDelimiter;
        output += field;
        isFirst = false;
    };

    append(left[leftKey], line, first);
    for (size_t i = 0; i < left.size(); ++i) {
        if (i != leftKey) append(left[i], line, first);
    }
    for (size_t i = 0; i < right.size(); ++i) {
        if (i != rightKey) append(right[i], line, first);
    }
    return line;
}

bool readLines(const std::wstring& path, std::vector<std::wstring>& lines) {
    if (path == L"-") {
        for (std::wstring line; std::getline(std::wcin, line);) lines.push_back(std::move(line));
        if (std::wcin.bad()) {
            std::wcerr << L"join: error reading standard input\n";
            return false;
        }
        return true;
    }

    std::wifstream input(path);
    if (!input) {
        std::wcerr << L"join: cannot open " << path << L"\n";
        return false;
    }
    for (std::wstring line; std::getline(input, line);) lines.push_back(std::move(line));
    if (input.bad()) {
        std::wcerr << L"join: error reading " << path << L"\n";
        return false;
    }
    return true;
}

bool getKey(const Fields& fields, int index, const std::wstring*& key) {
    if (index < 0 || static_cast<size_t>(index) >= fields.size()) return false;
    key = &fields[static_cast<size_t>(index)];
    return true;
}

int execute(const JoinOptions& options) {
    std::vector<std::wstring> leftLines;
    std::vector<std::wstring> rightLines;
    if (!readLines(options.file1, leftLines) || !readLines(options.file2, rightLines)) return 1;

    std::vector<Fields> left;
    std::vector<Fields> right;
    left.reserve(leftLines.size());
    right.reserve(rightLines.size());
    for (const auto& line : leftLines) left.push_back(splitFields(line, options.delim));
    for (const auto& line : rightLines) right.push_back(splitFields(line, options.delim));

    std::unordered_map<std::wstring, std::vector<size_t>> rightByKey;
    std::vector<bool> usedRight(right.size(), false);
    const int leftKeyIndex = options.field1 - 1;
    const int rightKeyIndex = options.field2 - 1;
    for (size_t i = 0; i < right.size(); ++i) {
        const std::wstring* key = nullptr;
        if (getKey(right[i], rightKeyIndex, key)) rightByKey[*key].push_back(i);
    }

    const bool unpairedOnly = options.unpairedOnly1 || options.unpairedOnly2;
    std::wostringstream output;
    for (size_t i = 0; i < left.size(); ++i) {
        const std::wstring* key = nullptr;
        const bool hasKey = getKey(left[i], leftKeyIndex, key);
        auto matches = hasKey ? rightByKey.find(*key) : rightByKey.end();
        if (matches != rightByKey.end()) {
            for (size_t rightIndex : matches->second) {
                usedRight[rightIndex] = true;
                if (!unpairedOnly) {
                    output << buildJoinedLine(left[i], static_cast<size_t>(leftKeyIndex),
                        right[rightIndex], static_cast<size_t>(rightKeyIndex), options.delim) << L'\n';
                }
            }
        } else if (options.includeUnpaired1 || options.unpairedOnly1) {
            output << leftLines[i] << L'\n';
        }
    }

    if (options.includeUnpaired2 || options.unpairedOnly2) {
        for (size_t i = 0; i < right.size(); ++i) {
            if (!usedRight[i]) output << rightLines[i] << L'\n';
        }
    }

    return JoinReporter::dispatch(output.str(), options.outputFormat, options.pipeCommand);
}
}

int JoinApp::run(int argc, wchar_t* argv[]) {
    JoinOptions options;
    if (!JoinOptions::parse(argc, argv, options)) return 1;
    if (options.showHelp) {
        JoinOptions::printHelp();
        return 0;
    }
    if (options.showVersion) {
        std::wcout << L"join 1.0.0\n";
        return 0;
    }
    return execute(options);
}
