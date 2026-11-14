#include "useradd_app.hpp"

#include "input_pipeline.hpp"
#include "string_utils.hpp"
#include "windows_user_manager.hpp"

namespace {

bool ReadPassword(std::wstring& password, std::wstring& error) {
    if (_isatty(_fileno(stdin))) {
        HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
        DWORD originalMode = 0;
        if (input == INVALID_HANDLE_VALUE ||
            !GetConsoleMode(input, &originalMode)) {
            error = L"Hidden console password input is unavailable; redirect "
                    L"password data through standard input instead.";
            return false;
        }

        const DWORD hiddenMode =
            (originalMode | ENABLE_LINE_INPUT) & ~ENABLE_ECHO_INPUT;
        if (!SetConsoleMode(input, hiddenMode)) {
            error = L"Unable to disable console password echo: " +
                    std::to_wstring(GetLastError());
            return false;
        }

        std::wcout << L"Password: " << std::flush;
        std::vector<wchar_t> buffer(static_cast<size_t>(PWLEN) + 2, L'\0');
        DWORD charactersRead = 0;
        const BOOL readSucceeded = ReadConsoleW(
            input, buffer.data(), static_cast<DWORD>(buffer.size()),
            &charactersRead, nullptr);
        const DWORD readError = readSucceeded ? ERROR_SUCCESS : GetLastError();
        const BOOL restored = SetConsoleMode(input, originalMode);
        std::wcout << L"\n";

        if (!readSucceeded) {
            SecureZeroMemory(buffer.data(), buffer.size() * sizeof(wchar_t));
            error = L"Unable to read the password: " +
                    std::to_wstring(readError);
            return false;
        }
        if (!restored) {
            SecureZeroMemory(buffer.data(), buffer.size() * sizeof(wchar_t));
            error = L"Unable to restore console input mode: " +
                    std::to_wstring(GetLastError());
            return false;
        }

        while (charactersRead > 0 &&
               (buffer[charactersRead - 1] == L'\r' ||
                buffer[charactersRead - 1] == L'\n')) {
            --charactersRead;
        }
        if (charactersRead > PWLEN) {
            SecureZeroMemory(buffer.data(), buffer.size() * sizeof(wchar_t));
            error = L"Password exceeds the supported length.";
            return false;
        }
        password.assign(buffer.data(), charactersRead);
        SecureZeroMemory(buffer.data(), buffer.size() * sizeof(wchar_t));
        return true;
    }

    if (_setmode(_fileno(stdin), _O_BINARY) == -1) {
        error = L"Unable to configure standard input for password data.";
        return false;
    }
    constexpr size_t maximumPasswordBytes =
        static_cast<size_t>(PWLEN) * 4;
    std::string bytes;
    bool tooLong = false;
    bool reachedNewline = false;
    char character = 0;
    while (std::cin.get(character)) {
        if (character == '\n') {
            reachedNewline = true;
            break;
        }
        if (bytes.size() < maximumPasswordBytes) {
            bytes.push_back(character);
        } else {
            tooLong = true;
        }
    }
    if (std::cin.bad()) {
        StringUtils::SecureClear(bytes);
        error = L"Unable to read password data from standard input.";
        return false;
    }
    if (!reachedNewline && bytes.empty() && !tooLong) {
        error = L"No password was provided on standard input.";
        return false;
    }
    if (tooLong) {
        StringUtils::SecureClear(bytes);
        error = L"Password exceeds the supported length.";
        return false;
    }
    if (!bytes.empty() && bytes.back() == '\r') {
        bytes.pop_back();
    }

    const bool converted =
        StringUtils::ToWideUtf8(bytes, password, error);
    StringUtils::SecureClear(bytes);
    if (converted && password.size() > PWLEN) {
        StringUtils::SecureClear(password);
        error = L"Password exceeds the supported length.";
        return false;
    }
    return converted;
}

}  // namespace

int Application::Run(int argc, wchar_t* argv[]) {
    UserAddOptions options;
    std::wstring error;
    if (!CommandLineParser::Parse(argc, argv, options, error)) {
        std::wcerr << L"useradd: " << error << L"\n";
        return 2;
    }
    if (options.helpRequested) {
        CommandLineParser::PrintHelp();
        return 0;
    }
    if (options.versionRequested) {
        CommandLineParser::PrintVersion();
        return 0;
    }

    if (options.pipeMode) {
        return InputPipeline::ProcessBatchPipe(options.account,
                                               options.verbose);
    }
    if (options.account.username.empty()) {
        if (InputPipeline::IsPipeActive()) {
            if (!options.account.homeDir.empty()) {
                std::wcerr << L"useradd: --home-dir cannot be used with "
                              L"automatic batch input.\n";
                return 2;
            }
            return InputPipeline::ProcessBatchPipe(options.account,
                                                   options.verbose);
        }
        CommandLineParser::PrintHelp();
        std::wcerr << L"useradd: a login name is required.\n";
        return 2;
    }

    if (options.stdinPassword &&
        !ReadPassword(options.account.password, error)) {
        std::wcerr << L"useradd: " << error << L"\n";
        return 2;
    }
    if (options.account.password.empty() &&
        !options.account.accountDisabled) {
        std::wcerr << L"useradd: a password is required for an enabled account; "
                      L"use --stdin-password.\n";
        return 2;
    }

    if (options.account.createHomeDir &&
        options.account.homeDir.empty()) {
        options.account.homeDir =
            L"C:\\Users\\" + options.account.username;
    }

    if (options.verbose) {
        std::wcout << L"Creating user: "
                   << StringUtils::SafeText(options.account.username) << L"\n"
                   << L"Home directory: "
                   << (options.account.createHomeDir
                           ? options.account.homeDir
                           : L"(none)")
                   << L"\n"
                   << L"Local group: "
                   << StringUtils::SafeText(options.account.primaryGroup)
                   << L"\n";
    }

    const int result =
        WindowsUserManager::CreateAccount(options.account, error);
    if (result != 0) {
        std::wcerr << L"useradd: " << error << L"\n";
        return result;
    }

    if (options.verbose) {
        std::wcout << L"useradd: User '"
                   << StringUtils::SafeText(options.account.username)
                   << L"' created successfully.\n";
    }
    return 0;
}
