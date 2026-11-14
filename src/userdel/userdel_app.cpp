#include "userdel_app.hpp"

#include "command_line_parser.hpp"
#include "input_pipeline.hpp"
#include "string_utils.hpp"
#include "windows_user_manager.hpp"

int Application::Run(int argc, wchar_t* argv[]) {
    DeleteOptions options;
    std::wstring error;
    bool helpRequested = false;
    bool versionRequested = false;
    if (!CommandLineParser::Parse(argc, argv, options, error,
                                  helpRequested, versionRequested)) {
        std::wcerr << L"userdel: " << error << L"\n";
        return 2;
    }
    if (helpRequested) {
        CommandLineParser::PrintHelp();
        return 0;
    }
    if (versionRequested) {
        CommandLineParser::PrintVersion();
        return 0;
    }

    if (options.pipeMode ||
        (options.username.empty() && InputPipeline::IsPipeActive())) {
        if (!InputPipeline::IsPipeActive()) {
            std::wcerr << L"userdel: --pipe requires redirected standard input.\n";
            return 2;
        }
        return InputPipeline::ProcessBatchPipe(options);
    }
    if (options.username.empty()) {
        CommandLineParser::PrintHelp();
        std::wcerr << L"userdel: a local login name is required.\n";
        return 2;
    }

    if (options.verbose) {
        std::wcout << L"Target user: "
                   << StringUtils::SafeText(options.username) << L"\n"
                   << L"Remove profile/home: "
                   << (options.removeHomeAndProfile ? L"Yes" : L"No")
                   << L"\n"
                   << L"Force logoff and process termination: "
                   << (options.force ? L"Yes" : L"No") << L"\n";
    }

    const int result =
        WindowsUserManager::DeleteAccount(options, error);
    if (result != 0) {
        std::wcerr << L"userdel: " << error << L"\n";
        return result;
    }

    if (options.verbose) {
        std::wcout << L"userdel: user '"
                   << StringUtils::SafeText(options.username)
                   << L"' deleted successfully.\n";
    }
    return 0;
}
