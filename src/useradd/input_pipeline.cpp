#include "input_pipeline.hpp"

#include "string_utils.hpp"
#include "windows_user_manager.hpp"

#include <limits>

namespace {

constexpr size_t maximumRecordLength = 64 * 1024;

struct WipingString {
    std::string& value;
    ~WipingString() {
        StringUtils::SecureClear(value);
    }
};

struct WipingStrings {
    std::vector<std::string>& values;
    ~WipingStrings() {
        for (std::string& value : values) {
            StringUtils::SecureClear(value);
        }
    }
};

struct WipingWideStrings {
    std::vector<std::wstring>& values;
    ~WipingWideStrings() {
        for (std::wstring& value : values) {
            StringUtils::SecureClear(value);
        }
    }
};

bool ParseFields(std::string_view line, std::vector<std::string>& fields,
                 std::wstring& error) {
    fields.clear();
    size_t position = 0;
    while (position <= line.size()) {
        std::string value;
        WipingString valueWiper{value};
        size_t probe = position;
        while (probe < line.size() &&
               (line[probe] == ' ' || line[probe] == '\t')) {
            ++probe;
        }

        if (probe < line.size() && line[probe] == '"') {
            position = probe + 1;
            bool closed = false;
            while (position < line.size()) {
                if (line[position] == '"') {
                    if (position + 1 < line.size() &&
                        line[position + 1] == '"') {
                        value.push_back('"');
                        position += 2;
                    } else {
                        ++position;
                        closed = true;
                        break;
                    }
                } else {
                    value.push_back(line[position++]);
                }
            }
            if (!closed) {
                error = L"Record contains an unterminated quoted field.";
                return false;
            }
            while (position < line.size() &&
                   (line[position] == ' ' || line[position] == '\t')) {
                ++position;
            }
            if (position < line.size() && line[position] != ':') {
                error = L"Unexpected characters follow a quoted field.";
                return false;
            }
        } else {
            while (position < line.size() && line[position] != ':') {
                if (line[position] == '"') {
                    error = L"Quotes must enclose an entire field.";
                    return false;
                }
                value.push_back(line[position++]);
            }
        }

        fields.push_back(std::move(value));
        if (position == line.size()) {
            break;
        }
        if (line[position] != ':') {
            error = L"Malformed record separator.";
            return false;
        }
        ++position;
        if (fields.size() >= 4) {
            error = L"Record contains more than four fields.";
            return false;
        }
    }
    return true;
}

bool ParseRecord(std::string_view line, const UserAccount& defaults,
                 UserAccount& user, std::wstring& error) {
    std::vector<std::string> rawFields;
    WipingStrings rawFieldsWiper{rawFields};
    if (!ParseFields(line, rawFields, error)) {
        return false;
    }
    if (rawFields.size() < 2 || rawFields.size() > 4) {
        error = L"Record format is username:password:[comment]:[groups].";
        return false;
    }

    std::vector<std::wstring> fields;
    WipingWideStrings fieldsWiper{fields};
    fields.reserve(rawFields.size());
    for (const std::string& rawField : rawFields) {
        std::wstring field;
        if (!StringUtils::ToWideUtf8(rawField, field, error)) {
            return false;
        }
        fields.push_back(std::move(field));
    }

    user = defaults;
    user.username = StringUtils::Trim(fields[0]);
    user.password = fields[1];
    if (fields.size() >= 3) {
        user.comment = fields[2];
    }
    if (fields.size() == 4 &&
        !StringUtils::ParseGroupList(fields[3],
                                     user.supplementaryGroups, error)) {
        return false;
    }
    if (user.username.empty()) {
        error = L"Record login name cannot be empty.";
        return false;
    }
    if (user.password.empty() && !user.accountDisabled) {
        error = L"Record password cannot be empty for an enabled account.";
        return false;
    }
    if (user.password.size() > PWLEN) {
        error = L"Record password exceeds the supported length.";
        return false;
    }
    if (user.createHomeDir) {
        user.homeDir = L"C:\\Users\\" + user.username;
    }
    return true;
}

bool ReadBoundedLine(std::string& line, bool& tooLong, bool& ioError) {
    line.clear();
    tooLong = false;
    ioError = false;
    char character = 0;
    while (std::cin.get(character)) {
        if (character == '\n') {
            return true;
        }
        if (line.size() < maximumRecordLength) {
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

}  // namespace

bool InputPipeline::IsPipeActive() {
    return !_isatty(_fileno(stdin));
}

int InputPipeline::ProcessBatchPipe(const UserAccount& defaults,
                                    bool verbose) {
    if (_setmode(_fileno(stdin), _O_BINARY) == -1) {
        std::wcerr << L"useradd: unable to configure standard input for UTF-8.\n";
        return 4;
    }

    std::string line;
    WipingString lineWiper{line};
    size_t lineNumber = 0;
    size_t recordCount = 0;
    size_t successCount = 0;
    int firstError = 0;

    while (true) {
        bool tooLong = false;
        bool ioError = false;
        const bool hasLine = ReadBoundedLine(line, tooLong, ioError);
        if (ioError) {
            std::wcerr << L"useradd: error reading standard input.\n";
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
            ++recordCount;
            std::wcerr << L"[ERROR] line " << lineNumber
                       << L": record exceeds the 64 KiB limit.\n";
            if (firstError == 0) {
                firstError = 2;
            }
            StringUtils::SecureClear(line);
            continue;
        }

        const size_t firstNonWhitespace = line.find_first_not_of(" \t\r");
        if (line.empty() || firstNonWhitespace == std::string::npos ||
            line[firstNonWhitespace] == '#') {
            StringUtils::SecureClear(line);
            continue;
        }
        ++recordCount;

        UserAccount user;
        std::wstring error;
        if (!ParseRecord(line, defaults, user, error)) {
            std::wcerr << L"[ERROR] line " << lineNumber << L": " << error
                       << L"\n";
            if (firstError == 0) {
                firstError = 2;
            }
            StringUtils::SecureClear(line);
            continue;
        }

        const int result = WindowsUserManager::CreateAccount(user, error);
        if (result == 0) {
            ++successCount;
            if (verbose) {
                std::wcout << L"[SUCCESS] Created user: "
                           << StringUtils::SafeText(user.username) << L"\n";
            }
        } else {
            std::wcerr << L"[ERROR] line " << lineNumber << L": "
                       << StringUtils::SafeText(user.username) << L": "
                       << error << L"\n";
            if (firstError == 0) {
                firstError = result;
            }
        }
        StringUtils::SecureClear(line);
    }

    std::wcout << L"Batch processing finished: " << successCount << L"/"
               << recordCount << L" accounts created.\n";
    return firstError;
}
