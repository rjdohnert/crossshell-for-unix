#include "id_app.hpp"

#include "id_identity.hpp"
#include "id_options.hpp"
#include "id_reporter.hpp"

#include <Windows.h>

#include <fcntl.h>
#include <io.h>
#include <iostream>

namespace {

bool ConfigureOutput() {
    const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    const bool isConsole = output && output != INVALID_HANDLE_VALUE &&
                           GetFileType(output) == FILE_TYPE_CHAR && GetConsoleMode(output, &mode);
    if (_setmode(_fileno(stdout), isConsole ? _O_U16TEXT : _O_U8TEXT) == -1 ||
        _setmode(_fileno(stderr), _O_U8TEXT) == -1) return false;
    return true;
}

}

int IdApp::Run(int argc, wchar_t* argv[]) {
    if (!ConfigureOutput()) {
        std::cerr << "id: failed to configure UTF-8 output\n";
        return 1;
    }
    IdOptions options;
    std::wstring error;
    if (!IdOptionsParser::Parse(argc, argv, options, error)) {
        std::wcerr << error << L'\n';
        return 2;
    }
    if (options.showHelp) {
        IdOptionsParser::PrintUsage();
        return 0;
    }
    if (options.showVersion) {
        IdOptionsParser::PrintVersion();
        return 0;
    }

    UserTokenData data;
    const bool resolved = options.targetUser.empty()
        ? IdIdentity::GetCurrentProcessData(data, error)
        : IdIdentity::GetUserDataByName(options.targetUser, data, error);
    if (!resolved) {
        std::wcerr << L"id: " << error << L'\n';
        return 1;
    }
    if (!IdReporter::Emit(options, data, error)) {
        std::wcerr << L"id: " << error << L'\n';
        return 1;
    }
    return 0;
}
