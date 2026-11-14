#include "input_pipeline.hpp"

#include "string_utils.hpp"
#include "windows_account_modifier.hpp"

#include <array>
#include <cctype>
#include <utility>
#include <unordered_set>

namespace {

constexpr size_t maximumLineLength = 64 * 1024;

struct WipingString {
    std::string& value;
    ~WipingString() {
        if (!value.empty()) {
            SecureZeroMemory(value.data(), value.size());
        }
    }
};

struct WipingWideString {
    std::wstring& value;
    ~WipingWideString() {
        if (!value.empty()) {
            SecureZeroMemory(value.data(), value.size() * sizeof(wchar_t));
        }
    }
};

struct WipingWideBuffer {
    std::array<wchar_t, 256>& value;
    ~WipingWideBuffer() {
        SecureZeroMemory(value.data(), value.size() * sizeof(wchar_t));
    }
};

struct WipingOptionalString {
    std::optional<std::string>& value;
    ~WipingOptionalString() {
        if (value.has_value() && !value->empty()) {
            SecureZeroMemory(value->data(), value->size());
        }
    }
};

class ConsoleInputModeGuard {
public:
    ConsoleInputModeGuard(HANDLE input, DWORD originalMode)
        : input_(input), originalMode_(originalMode) {}

    ~ConsoleInputModeGuard() {
        if (active_) {
            SetConsoleMode(input_, originalMode_);
        }
    }

    BOOL Restore() {
        if (!active_) {
            return TRUE;
        }
        if (!SetConsoleMode(input_, originalMode_)) {
            return FALSE;
        }
        active_ = false;
        return TRUE;
    }

private:
    HANDLE input_;
    DWORD originalMode_;
    bool active_ = true;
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

bool ParseBoolean(std::string_view value, bool& result) {
    std::string normalized = StringUtils::Trim(value);
    std::transform(normalized.begin(), normalized.end(), normalized.begin(),
                   [](unsigned char character) {
                       return static_cast<char>(std::tolower(character));
                   });
    if (normalized == "true" || normalized == "1") {
        result = true;
        return true;
    }
    if (normalized == "false" || normalized == "0") {
        result = false;
        return true;
    }
    return false;
}

bool ParseRecord(std::string_view line, ModOptions& options,
                 std::string& error) {
    const size_t colon = line.find(':');
    if (colon == std::string_view::npos) {
        error = "record must use username:key=value syntax";
        return false;
    }
    options.username = StringUtils::Trim(line.substr(0, colon));
    if (options.username.empty()) {
        error = "record has an empty login name";
        return false;
    }

    const std::string_view payload = line.substr(colon + 1);
    if (payload.empty()) {
        error = "record contains no modification fields";
        return false;
    }

    std::unordered_set<std::string> seenKeys;
    size_t start = 0;
    while (start <= payload.size()) {
        const size_t comma = payload.find(',', start);
        const size_t length = comma == std::string_view::npos
                                  ? payload.size() - start
                                  : comma - start;
        const std::string_view item = payload.substr(start, length);
        const size_t equals = item.find('=');
        if (equals == std::string_view::npos) {
            error = "record field must use key=value syntax";
            return false;
        }

        std::string key = StringUtils::Trim(item.substr(0, equals));
        std::transform(key.begin(), key.end(), key.begin(),
                       [](unsigned char character) {
                           return static_cast<char>(std::tolower(character));
                       });
        if (key.empty() || !seenKeys.insert(key).second) {
            error = key.empty() ? "record contains an empty field name"
                                : "record contains a duplicate field: " + key;
            return false;
        }

        const std::string_view rawValue = item.substr(equals + 1);
        std::string value =
            key == "pass" ? std::string(rawValue)
                          : StringUtils::Trim(rawValue);
        WipingString valueWiper{value};
        if (key == "comment") {
            options.comment = value;
        } else if (key == "fullname") {
            options.fullName = value;
        } else if (key == "homedir") {
            options.homeDir = value;
        } else if (key == "pass") {
            if (value.empty()) {
                error = "password cannot be empty";
                return false;
            }
            options.password = value;
        } else if (key == "groups") {
            options.supplementaryGroupsSpecified = true;
            if (value.empty()) {
                options.supplementaryGroups.clear();
            } else {
                options.supplementaryGroups =
                    StringUtils::Split(value, ';');
                if (std::any_of(options.supplementaryGroups.begin(),
                                options.supplementaryGroups.end(),
                                [](const std::string& group) {
                                    return group.empty();
                                })) {
                    error = "group list contains an empty entry";
                    return false;
                }
            }
        } else if (key == "group") {
            if (value.empty()) {
                error = "primary group cannot be empty";
                return false;
            }
            options.primaryGroup = value;
        } else if (key == "lock") {
            bool enabled = false;
            if (!ParseBoolean(value, enabled)) {
                error = "lock must be true, false, 1, or 0";
                return false;
            }
            options.lockAccount = enabled;
        } else if (key == "login") {
            if (value.empty()) {
                error = "new login name cannot be empty";
                return false;
            }
            options.newLogin = value;
        } else if (key == "movehome") {
            if (!ParseBoolean(value, options.moveHome)) {
                error = "movehome must be true, false, 1, or 0";
                return false;
            }
        } else if (key == "mustchange") {
            bool enabled = false;
            if (!ParseBoolean(value, enabled)) {
                error = "mustchange must be true, false, 1, or 0";
                return false;
            }
            options.mustChangePassword = enabled;
        } else if (key == "neverexpires") {
            bool enabled = false;
            if (!ParseBoolean(value, enabled)) {
                error = "neverexpires must be true, false, 1, or 0";
                return false;
            }
            options.passwordNeverExpires = enabled;
        } else {
            error = "unsupported record field: " + key;
            return false;
        }

        if (comma == std::string_view::npos) {
            break;
        }
        start = comma + 1;
    }
    return true;
}

}  // namespace

bool InputPipeline::IsPipeActive() {
    return !_isatty(_fileno(stdin));
}

bool InputPipeline::ReadPassword(std::string& password, std::string& error) {
    password.clear();
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    DWORD originalMode = 0;
    if (input != INVALID_HANDLE_VALUE && GetConsoleMode(input, &originalMode)) {
        if (!SetConsoleMode(input, originalMode & ~ENABLE_ECHO_INPUT)) {
            error = "unable to disable console echo for password input";
            return false;
        }
        ConsoleInputModeGuard modeGuard(input, originalMode);

        std::wcout << L"Password: " << std::flush;
        std::wstring widePassword;
        WipingWideString passwordWiper{widePassword};
        bool tooLong = false;
        bool readFailed = false;
        std::array<wchar_t, 256> buffer{};
        WipingWideBuffer bufferWiper{buffer};
        bool finished = false;
        while (!finished) {
            DWORD charactersRead = 0;
            if (!ReadConsoleW(input, buffer.data(),
                              static_cast<DWORD>(buffer.size()),
                              &charactersRead, nullptr)) {
                error = "unable to read the password from the console";
                readFailed = true;
                break;
            }
            if (charactersRead == 0) {
                error = "no password was read";
                readFailed = true;
                break;
            }
            for (DWORD i = 0; i < charactersRead; ++i) {
                const wchar_t character = buffer[i];
                if (character == L'\r' || character == L'\n') {
                    finished = true;
                    break;
                }
                if (widePassword.size() < maximumLineLength) {
                    widePassword.push_back(character);
                } else {
                    tooLong = true;
                }
            }
        }
        const BOOL restored = modeGuard.Restore();
        std::wcout << L"\n" << std::flush;

        if (!restored) {
            error = "unable to restore console input mode";
            return false;
        }
        if (readFailed) {
            return false;
        }
        if (tooLong) {
            error = "password exceeds the 64 KiB input limit";
            return false;
        }
        if (widePassword.empty()) {
            error = "password cannot be empty";
            return false;
        }
        if (!StringUtils::ToUtf8(widePassword, password, error)) {
            return false;
        }
        return true;
    }

    if (_setmode(_fileno(stdin), _O_BINARY) == -1) {
        error = "unable to configure standard input for UTF-8";
        return false;
    }
    std::string line;
    WipingString lineWiper{line};
    bool tooLong = false;
    bool ioError = false;
    if (!ReadBoundedLine(line, tooLong, ioError)) {
        error = ioError ? "error reading standard input"
                        : "no password was read";
        return false;
    }
    if (tooLong) {
        error = "password exceeds the 64 KiB input limit";
        return false;
    }
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
    if (line.empty()) {
        error = "password cannot be empty";
        return false;
    }
    std::wstring validation;
    if (!StringUtils::ToWide(line, validation, error)) {
        return false;
    }
    WipingWideString validationWiper{validation};
    password = line;
    return true;
}

int InputPipeline::ProcessBatchPipe(const ModOptions& baseOpt) {
    if (_setmode(_fileno(stdin), _O_BINARY) == -1) {
        std::cerr << "usermod: unable to configure standard input.\n";
        return 4;
    }

    std::string line;
    WipingString lineWiper{line};
    size_t lineNumber = 0;
    size_t total = 0;
    size_t successful = 0;
    int firstError = 0;

    while (true) {
        bool tooLong = false;
        bool ioError = false;
        if (!ReadBoundedLine(line, tooLong, ioError)) {
            if (ioError) {
                std::cerr << "usermod: error reading standard input.\n";
                firstError = firstError == 0 ? 4 : firstError;
            }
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

        const size_t firstCharacter = line.find_first_not_of(" \t\r");
        if (line.empty() || firstCharacter == std::string::npos ||
            line[firstCharacter] == '#') {
            SecureZeroMemory(line.data(), line.size());
            line.clear();
            continue;
        }

        ++total;
        std::string error;
        bool invalidInput = tooLong;
        if (tooLong) {
            error = "record exceeds the 64 KiB line limit";
        } else {
            std::wstring decodedLine;
            WipingWideString decodedWiper{decodedLine};
            if (!StringUtils::ToWide(line, decodedLine, error)) {
                error = "invalid batch input: " + error;
                invalidInput = true;
            } else {
                ModOptions options = baseOpt;
                WipingOptionalString passwordWiper{options.password};
                invalidInput = !ParseRecord(line, options, error);
                if (!invalidInput && options.moveHome &&
                    !options.homeDir.has_value()) {
                    error = "movehome requires a homedir field";
                    invalidInput = true;
                }
                if (!invalidInput &&
                    options.mustChangePassword.value_or(false) &&
                    options.passwordNeverExpires.value_or(false)) {
                    error = "mustchange conflicts with neverexpires";
                    invalidInput = true;
                }
                if (!invalidInput) {
                    if (WindowsAccountModifier::ModifyAccount(options, error)) {
                        ++successful;
                        if (baseOpt.verbose) {
                            std::cout << "[SUCCESS] Modified account: "
                                      << options.username << "\n";
                        }
                        error.clear();
                    }
                }
            }
        }

        if (!error.empty()) {
            std::cerr << "[ERROR] line " << lineNumber << ": " << error << "\n";
            if (firstError == 0) {
                firstError = invalidInput ? 2 : 1;
            }
        }
        if (invalidInput && firstError == 0) {
            firstError = 2;
        }
        SecureZeroMemory(line.data(), line.size());
        line.clear();
    }

    std::cout << "Batch modification finished: " << successful << "/"
              << total << " accounts updated.\n";
    if (total == 0) {
        std::cerr << "usermod: no user modification records were provided.\n";
        return firstError == 0 ? 2 : firstError;
    }
    return firstError;
}
