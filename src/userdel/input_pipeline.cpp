#include "input_pipeline.hpp"

#include "string_utils.hpp"
#include "windows_user_manager.hpp"

namespace {

constexpr size_t maximumLineLength = 64 * 1024;

struct WipingString {
    std::string& value;
    ~WipingString() {
        if (!value.empty()) {
            SecureZeroMemory(value.data(), value.size());
            value.clear();
        }
    }
};

bool ReadBoundedLine(std::string& line, bool& tooLong, bool& ioError) {
    line.clear();
    tooLong = false;
    ioError = false;
    char character = 0;
    while (std::cin.get(character)) {
        if (character == '\n') {
            return true;
        }
        if (line.size() < maximumLineLength) {
            line.push_back(character);
        } else {
            tooLong = true;
        }
    }
    if (std::cin.bad()) {
        ioError = true;
        return false;
    }
    return !line.empty() || tooLong;
}

bool ParseUserNames(std::wstring_view line, std::vector<std::wstring>& names,
                    std::wstring& error) {
    names.clear();
    if (line.find(L':') != std::wstring_view::npos) {
        error = L"Colon-delimited records are not supported; provide usernames only.";
        return false;
    }

    size_t start = 0;
    while (start <= line.size()) {
        const size_t delimiter = line.find(L',', start);
        const size_t length = delimiter == std::wstring_view::npos
                                  ? line.size() - start
                                  : delimiter - start;
        std::wstring name = StringUtils::Trim(line.substr(start, length));
        if (name.empty()) {
            error = L"Username list contains an empty entry.";
            return false;
        }
        names.push_back(std::move(name));
        if (delimiter == std::wstring_view::npos) {
            break;
        }
        start = delimiter + 1;
    }
    return true;
}

}  // namespace

bool InputPipeline::IsPipeActive() {
    return !_isatty(_fileno(stdin));
}

int InputPipeline::ProcessBatchPipe(const DeleteOptions& baseOptions) {
    if (_setmode(_fileno(stdin), _O_BINARY) == -1) {
        std::wcerr << L"userdel: unable to configure standard input for UTF-8.\n";
        return 4;
    }

    std::string line;
    WipingString lineWiper{line};
    size_t lineNumber = 0;
    size_t userCount = 0;
    size_t successCount = 0;
    int firstError = 0;

    while (true) {
        bool tooLong = false;
        bool ioError = false;
        const bool hasLine = ReadBoundedLine(line, tooLong, ioError);
        if (ioError) {
            std::wcerr << L"userdel: error reading standard input.\n";
            if (firstError == 0) {
                firstError = 4;
            }
            break;
        }
        if (!hasLine) {
            break;
        }
        ++lineNumber;
        if (lineNumber == 1 && line.size() >= 3 &&
            static_cast<unsigned char>(line[0]) == 0xef &&
            static_cast<unsigned char>(line[1]) == 0xbb &&
            static_cast<unsigned char>(line[2]) == 0xbf) {
            line.erase(0, 3);
        }
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }

        if (tooLong) {
            ++userCount;
            std::wcerr << L"[ERROR] line " << lineNumber
                       << L": input exceeds the 64 KiB limit.\n";
            if (firstError == 0) {
                firstError = 2;
            }
            if (!line.empty()) {
                SecureZeroMemory(line.data(), line.size());
                line.clear();
            }
            continue;
        }

        const size_t firstCharacter = line.find_first_not_of(" \t\r");
        if (line.empty() || firstCharacter == std::string::npos ||
            line[firstCharacter] == '#') {
            if (!line.empty()) {
                SecureZeroMemory(line.data(), line.size());
                line.clear();
            }
            continue;
        }
        ++userCount;

        std::wstring decodedLine;
        std::wstring error;
        if (!StringUtils::ToWideUtf8(line, decodedLine, error)) {
            std::wcerr << L"[ERROR] line " << lineNumber << L": " << error
                       << L"\n";
            if (firstError == 0) {
                firstError = 2;
            }
        } else {
            std::vector<std::wstring> userNames;
            if (!ParseUserNames(decodedLine, userNames, error)) {
                std::wcerr << L"[ERROR] line " << lineNumber << L": " << error
                           << L"\n";
                if (firstError == 0) {
                    firstError = 2;
                }
            } else {
                for (const std::wstring& userName : userNames) {
                    DeleteOptions options = baseOptions;
                    options.username = userName;
                    const int result =
                        WindowsUserManager::DeleteAccount(options, error);
                    if (result == 0) {
                        ++successCount;
                        if (baseOptions.verbose) {
                            std::wcout << L"[SUCCESS] Deleted user: "
                                       << StringUtils::SafeText(userName)
                                       << L"\n";
                        }
                    } else {
                        std::wcerr << L"[ERROR] line " << lineNumber << L": "
                                   << StringUtils::SafeText(userName) << L": "
                                   << error << L"\n";
                        if (firstError == 0) {
                            firstError = result;
                        }
                    }
                }
                if (userNames.size() > 1) {
                    userCount += userNames.size() - 1;
                }
            }
        }
        if (!line.empty()) {
            SecureZeroMemory(line.data(), line.size());
            line.clear();
        }
    }

    std::wcout << L"Batch deletion finished: " << successCount << L"/"
               << userCount << L" accounts deleted.\n";
    return firstError;
}
