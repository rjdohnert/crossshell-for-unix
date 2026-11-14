#include "kgdb_app.hpp"

#include "kgdb_shell.hpp"
#include "kgdb_types.hpp"

#include <fcntl.h>
#include <io.h>

#include <iostream>
#include <string>

namespace {
void printUsageError(const std::string& message) {
    std::cerr << "kgdb: " << message << "\n";
    KgdbShell::PrintCliHelp();
}
}

int RunKgdb(int argc, char* argv[]) {
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
    if (_isatty(_fileno(stdout)) == 0) DisableColor();
    EnableVTMode();

    bool noColor = false;
    bool local = false;
    bool wsl = false;
    bool targetSelected = false;
    std::string remoteWin;
    std::string dumpFile;
    std::string azure;
    std::string bsd;
    std::string remote;
    std::string hyperv;
    std::string wslDistro;
    std::string execScript;

    auto takeValue = [&](int& index, const std::string& option, std::string& value) {
        if (index + 1 >= argc || argv[index + 1][0] == '\0') {
            printUsageError(option + " requires an argument.");
            return false;
        }
        value = argv[++index];
        return true;
    };

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            KgdbShell::PrintCliHelp();
            return 0;
        }
        if (arg == "-v" || arg == "--version" || arg == "-V") {
            std::cout << "kgdb v4.8.0\n";
            return 0;
        }
        if (arg == "--no-color") {
            noColor = true;
        } else if (arg == "--local") {
            if (targetSelected) {
                printUsageError("--local cannot be combined with another target.");
                return 1;
            }
            local = targetSelected = true;
        } else if (arg == "--remote-win") {
            if (targetSelected) {
                printUsageError("--remote-win cannot be combined with another target.");
                return 1;
            }
            if (!takeValue(i, arg, remoteWin)) return 1;
            targetSelected = true;
        } else if (arg == "--azure") {
            if (targetSelected) {
                printUsageError("--azure cannot be combined with another target.");
                return 1;
            }
            if (!takeValue(i, arg, azure)) return 1;
            targetSelected = true;
        } else if (arg == "--bsd") {
            if (targetSelected) {
                printUsageError("--bsd cannot be combined with another target.");
                return 1;
            }
            if (!takeValue(i, arg, bsd)) return 1;
            targetSelected = true;
        } else if (arg == "--wsl") {
            if (targetSelected) {
                printUsageError("--wsl cannot be combined with another target.");
                return 1;
            }
            targetSelected = wsl = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') wslDistro = argv[++i];
        } else if (arg == "--hyperv") {
            if (targetSelected) {
                printUsageError("--hyperv cannot be combined with another target.");
                return 1;
            }
            if (!takeValue(i, arg, hyperv)) return 1;
            targetSelected = true;
        } else if (arg == "--remote") {
            if (targetSelected) {
                printUsageError("--remote cannot be combined with another target.");
                return 1;
            }
            if (!takeValue(i, arg, remote)) return 1;
            targetSelected = true;
        } else if (arg == "-d" || arg == "--dump") {
            if (targetSelected) {
                printUsageError(arg + " cannot be combined with another target.");
                return 1;
            }
            if (!takeValue(i, arg, dumpFile)) return 1;
            targetSelected = true;
        } else if (arg == "-e" || arg == "--exec") {
            if (!takeValue(i, arg, execScript)) return 1;
        } else if (!arg.empty() && arg[0] == '-') {
            printUsageError("unknown option: " + arg);
            return 1;
        } else {
            if (targetSelected) {
                printUsageError("only one target or dump file may be specified.");
                return 1;
            }
            dumpFile = arg;
            targetSelected = true;
        }
    }

    if (noColor) DisableColor();
    WsaContext winsock;
    if (!winsock.IsReady()) {
        std::cerr << RED << "[-] Winsock initialization failed." << RESET << "\n";
        return 1;
    }

    KgdbShell shell;
    KgdbEngine& engine = shell.GetEngine();
    if ((local && !engine.AttachLocal()) ||
        (!remoteWin.empty() && !engine.AttachRemoteWin(remoteWin)) ||
        (!azure.empty() && !engine.AttachAzure(azure)) ||
        (!bsd.empty() && !engine.AttachBsd(bsd)) ||
        (wsl && !engine.AttachWsl(wslDistro)) ||
        (!hyperv.empty() && !engine.AttachHyperV(hyperv)) ||
        (!dumpFile.empty() && !engine.LoadDumpFile(dumpFile))) return 1;
    if (!remote.empty()) {
        std::string host;
        int port = 0;
        if (!ParseHostPort(remote, host, port, 0)) {
            std::cerr << RED << "[-] Invalid remote target. Use HOST:PORT." << RESET << "\n";
            return 1;
        }
        if (!engine.AttachRemoteTcp(host, port)) return 1;
    }

    if (!execScript.empty()) {
        return shell.ExecuteScript(execScript) ? 0 : 1;
    }
    shell.RunInteractive();
    return 0;
}
