#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

#include "install_engine.hpp"
#include "install_manual.hpp"
#include "install_options.hpp"

#include <iostream>
#include <utility>

int main(int argc, char* argv[]) {
    SetConsoleOutputCP(CP_UTF8);
    InstallOptions options;
    std::string error;
    if (!InstallOptionsParser::Parse(argc, argv, options, error)) {
        std::cerr << error << "\nTry 'install --help' for more information.\n";
        return 16;
    }
    if (options.showHelp) {
        PrintInstallManual();
        return 0;
    }
    if (options.showVersion) {
        InstallOptionsParser::PrintVersion();
        return 0;
    }
    return InstallEngine(std::move(options)).Execute();
}
