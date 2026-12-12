/*
 * CrossShell 3.0.0
 * Copyright (C) 2022 - 2026 Roberto J Dohnert and PC/OpenSystems LLC
 * All rights reserved.
 * BSD-3-Clause
 */

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <winreg.h>
#include <shellapi.h>
#include <aclapi.h>
#include <winioctl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <ctype.h>
#include <io.h>
#include <fcntl.h>
#include <errno.h>
#include <limits.h>
#include <sys/stat.h>
#include <stddef.h>
#include <conio.h>
#include <direct.h>
#include <math.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <shlwapi.h>
#include "xsh_parser.h"
#include "xsh_types.h"
#include "xsh_process.h"
#include "xsh_pipeline.h"
#include "xsh_terminal.h"
#include "xsh_expansion.h"
#include "xsh_internal.h"

#pragma comment(lib, "Advapi32.lib")
#pragma comment(lib, "Shell32.lib")
#pragma comment(lib, "Psapi.lib")
#pragma comment(lib, "Shlwapi.lib")
#pragma comment(lib, "User32.lib")
#pragma comment(linker, "/STACK:67108864,4194304")

ShellContext *g_ConsoleShell;

static bool getWindowsProductName(char *out, size_t outSize) {
    if (!out || outSize < 2 || outSize > UINT32_MAX) return false;

    HKEY key = NULL;
    LONG status = RegOpenKeyExA(
        HKEY_LOCAL_MACHINE,
        "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
        0,
        KEY_QUERY_VALUE | KEY_WOW64_64KEY,
        &key);
    if (status != ERROR_SUCCESS) return false;

    DWORD type = 0;
    DWORD size = (DWORD)outSize;
    status = RegQueryValueExA(key, "ProductName", NULL, &type,
                              (LPBYTE)out, &size);
    RegCloseKey(key);
    if (status != ERROR_SUCCESS ||
        (type != REG_SZ && type != REG_EXPAND_SZ) || size == 0) {
        out[0] = '\0';
        return false;
    }

    out[outSize - 1] = '\0';
    return out[0] != '\0';
}

static void printStartupHeader(void) {
    SYSTEMTIME now;
    char dayName[64] = "";
    char timeText[64] = "";
    GetLocalTime(&now);

    if (!GetDateFormatA(LOCALE_USER_DEFAULT, 0, &now, "dddd",
                        dayName, (int)sizeof(dayName))) {
        static const char *weekdays[] = {
            "Sunday", "Monday", "Tuesday", "Wednesday",
            "Thursday", "Friday", "Saturday"
        };
        snprintf(dayName, sizeof(dayName), "%s",
                 now.wDayOfWeek < 7 ? weekdays[now.wDayOfWeek] : "Unknown day");
    }
    if (!GetTimeFormatA(LOCALE_USER_DEFAULT, 0, &now, "h:mm tt",
                        timeText, (int)sizeof(timeText))) {
        unsigned hour = now.wHour % 12;
        if (hour == 0) hour = 12;
        snprintf(timeText, sizeof(timeText), "%u:%02u %s", hour,
                 (unsigned)now.wMinute, now.wHour < 12 ? "AM" : "PM");
    }

    printf("%s %s %02u/%02u/%02u\n", dayName, timeText,
           (unsigned)now.wMonth, (unsigned)now.wDay,
           (unsigned)(now.wYear % 100));

    DWORD major = 0, minor = 0, build = 0;
    char productName[256] = "";
    if (!windowsVersion(&major, &minor, &build)) {
        puts("Windows product/version information unavailable");
    } else if (!getWindowsProductName(productName, sizeof(productName))) {
        printf("Windows product name unavailable (OS version %lu.%lu.%lu)\n",
               major, minor, build);
    } else {
        if (major == 10 && build >= 22000 && build < 30000) {
            for (char *cursor = productName; *cursor; cursor++) {
                if (_strnicmp(cursor, "Windows 10", 10) == 0) {
                    cursor[9] = '1';
                    break;
                }
            }
        }
        printf("%s (OS version %lu.%lu.%lu)\n",
               productName, major, minor, build);
    }

    puts("");
    puts("Type 'help' for general help, type 'xsh --posix' for POSIX mode.");
    puts("");
}

static bool getCommandTailAfterArgument(int argumentIndex, char *out, size_t outSize) {
    if (out && outSize > 0) out[0] = '\0';
    if (argumentIndex < 0 || !out || outSize == 0) return false;

    const WCHAR *cursor = GetCommandLineW();
    for (int index = 0; ; index++) {
        while (*cursor == L' ' || *cursor == L'\t') cursor++;
        if (!*cursor) return false;

        bool quoted = false;
        while (*cursor) {
            size_t backslashes = 0;
            while (*cursor == L'\\') {
                backslashes++;
                cursor++;
            }
            if (*cursor == L'"') {
                if ((backslashes & 1u) == 0) quoted = !quoted;
                cursor++;
                continue;
            }
            if (!quoted && (*cursor == L' ' || *cursor == L'\t')) break;
            if (*cursor) cursor++;
        }

        if (index == argumentIndex) {
            while (*cursor == L' ' || *cursor == L'\t') cursor++;
            return xshWideToUtf8(cursor, out, (int)outSize);
        }
    }
}

static BOOL WINAPI ShellControlHandler(DWORD controlType) {
    if (!g_ConsoleShell) return FALSE;
    int signal = controlType == CTRL_C_EVENT ? 2 :
                 controlType == CTRL_BREAK_EVENT ? 3 :
                 controlType == CTRL_CLOSE_EVENT ? 15 : -1;
    if (signal >= 0 && g_ConsoleShell->trapCommands[signal][0]) {
        g_ConsoleShell->ExecuteLine(g_ConsoleShell, g_ConsoleShell->trapCommands[signal]);
        return TRUE;
    }
    if (controlType == CTRL_C_EVENT || controlType == CTRL_BREAK_EVENT) {
        if (g_ConsoleShell->foregroundProcess) {
            DWORD signalEvent = controlType == CTRL_C_EVENT
                ? CTRL_C_EVENT : CTRL_BREAK_EVENT;
            GenerateConsoleCtrlEvent(signalEvent,
                                     g_ConsoleShell->foregroundProcessGroup);
        }
        for (int i = 0; i < g_ConsoleShell->pipelineProcessCount; i++) {
            if (controlType == CTRL_C_EVENT || controlType == CTRL_BREAK_EVENT)
                GenerateConsoleCtrlEvent(controlType == CTRL_C_EVENT
                                             ? CTRL_C_EVENT : CTRL_BREAK_EVENT,
                                         g_ConsoleShell->pipelineProcessGroups[i]);
        }
        g_ConsoleShell->lastExitCode = 130;
        return TRUE;
    }
    return FALSE;
}

static void loadInheritedPosixFunctions(ShellContext *ctx) {
    LPCH environment = GetEnvironmentStringsA();
    if (!environment) return;
    for (LPCH item = environment; *item; item += strlen(item) + 1) {
        if (_strnicmp(item, "XSH_FUNCTION_", 13) != 0) continue;
        const char *nameStart = item + 13;
        const char *equals = strchr(nameStart, '=');
        if (!equals || equals == nameStart) continue;
        char name[128];
        size_t nameLen = (size_t)(equals - nameStart);
        if (nameLen >= sizeof(name)) continue;
        memcpy(name, nameStart, nameLen);
        name[nameLen] = '\0';
        if (!findFunction(ctx, name)) {
            installFunction(ctx, name, equals + 1, false);
        }
    }
    FreeEnvironmentStringsA(environment);
}

static void SetShellMode(ShellContext *ctx, ShellMode mode) {
    ctx->mode = mode;
    if (mode == SHELL_MODE_POSIX) {
        xshSeedPosixVarsFromEnvironment(ctx);
        setPosixVar(ctx, "SHELL", "xsh", 1);
        char homeValue[MAX_PATH] = "";
        if (!getEnvironmentValue("HOME", homeValue, sizeof(homeValue)) || !homeValue[0]) {
            snprintf(homeValue, sizeof(homeValue), "%s", ctx->homePath);
        }
        if (homeValue[0]) {
            char posixHome[MAX_PATH] = "";
            if (toPosixPath(ctx, homeValue, posixHome, sizeof(posixHome))) {
                setPosixVar(ctx, "HOME", posixHome, 1);
            } else {
                for (char *p = homeValue; *p; p++) {
                    if (*p == '\\') *p = '/';
                }
                setPosixVar(ctx, "HOME", homeValue, 1);
            }
        }
        char posixPwd[MAX_PATH] = "/";
        toPosixPath(ctx, ctx->currentDirectory, posixPwd, sizeof(posixPwd));
        setPosixVar(ctx, "PWD", posixPwd, 1);
        loadInheritedPosixFunctions(ctx);
    }
}

static void InitShellContext(ShellContext *ctx) {
    ZeroMemory(ctx, sizeof(*ctx));
    ctx->posixChildEnvironmentMode = POSIX_CHILD_ENV_PRESERVE;
    ctx->terminalMode = XSH_TERMINAL_AUTO;
    char inheritedMode[32] = "";
    if (GetEnvironmentVariableA("XSH_POSIX_CHILD_ENV", inheritedMode,
                                sizeof(inheritedMode)) > 0) {
        if (_stricmp(inheritedMode, "windows") == 0)
            ctx->posixChildEnvironmentMode = POSIX_CHILD_ENV_WINDOWS;
    }
    inheritedMode[0] = '\0';
    if (GetEnvironmentVariableA("XSH_TERMINAL_MODE", inheritedMode,
                                sizeof(inheritedMode)) > 0) {
        if (_stricmp(inheritedMode, "ansi") == 0)
            ctx->terminalMode = XSH_TERMINAL_ANSI;
        else if (_stricmp(inheritedMode, "windows") == 0)
            ctx->terminalMode = XSH_TERMINAL_WINDOWS;
    }
    ctx->windowsJob = CreateJobObjectA(NULL, NULL);
    if (ctx->windowsJob) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {0};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!SetInformationJobObject(ctx->windowsJob,
                                     JobObjectExtendedLimitInformation,
                                     &limits, sizeof(limits)))
            CloseHandle(ctx->windowsJob), ctx->windowsJob = NULL;
    }
    ctx->running = true;
    ctx->rootPid = GetCurrentProcessId();
    ctx->subshellDepth = 0;
    ctx->fdOpen[0] = true;
    ctx->fdOpen[1] = true;
    ctx->fdOpen[2] = true;
    ctx->echoCommands = true;
    ctx->extensions = true;
    ctx->verification = false;
    snprintf(ctx->promptFormat, sizeof(ctx->promptFormat), "$P$G");
    getEnvironmentValue("USERPROFILE", ctx->homePath, sizeof(ctx->homePath));
    if (!ctx->homePath[0]) {
        char homeDrive[16] = "";
        char homePath[MAX_PATH] = "";
        if (getEnvironmentValue("HOMEDRIVE", homeDrive, sizeof(homeDrive)) &&
            getEnvironmentValue("HOMEPATH", homePath, sizeof(homePath))) {
            snprintf(ctx->homePath, sizeof(ctx->homePath), "%s%s", homeDrive, homePath);
        }
    }
    if (!ctx->homePath[0]) getEnvironmentValue("HOME", ctx->homePath, sizeof(ctx->homePath));
    makeHomePath(ctx->configPath, sizeof(ctx->configPath), ctx->homePath, "xsh.ini");
    makeHomePath(ctx->historyPath, sizeof(ctx->historyPath), ctx->homePath, "xsh.history");
    ensureUserFile(ctx->configPath,
                   "[shell]\nmode = cmd\n\n[posix]\nstrict = false\n"
                   "shebang_auto_detect = true\nglobbing = true\n"
                   "arrays = true\nfloating_point_math = true\njob_control = true\n\n"
                   "[posix-mounts]\n\n"
                   "[cmd]\nextensions = true\ndelayed_expansion = false\n"
                   "exact_cmd_errors = true\ninherit_dos_extensions = true\n");
    ensureConfigSection(ctx->configPath, "[cmd]",
                        "extensions = true\ndelayed_expansion = false\n"
                        "exact_cmd_errors = true\ninherit_dos_extensions = true\n");
    ensureConfigSection(ctx->configPath, "[posix-mounts]",
                        "# /logical/path = C:\\Windows\\NativePath\n");
    ctx->cmdExtensions = configuredBoolean(ctx->configPath, "cmd", "extensions", true);
    ctx->delayedExpansion = configuredBoolean(ctx->configPath, "cmd",
                                              "delayed_expansion", false);
    ctx->exactCmdErrors = configuredBoolean(ctx->configPath, "cmd",
                                            "exact_cmd_errors", true);
    ctx->inheritDosExtensions = configuredBoolean(ctx->configPath, "cmd",
                                                   "inherit_dos_extensions", true);
    ensureUserFile(ctx->historyPath, "");
    char startupPath[MAX_PATH];
    makeHomePath(startupPath, sizeof(startupPath), ctx->homePath, ".xshrc");
    ensureUserFile(startupPath,
                   "# CrossShellXSH POSIX-mode startup file\n"
                   "# Commands placed here run for interactive POSIX-mode sessions.\n");
    makeHomePath(startupPath, sizeof(startupPath), ctx->homePath, ".profile");
    ensureUserFile(startupPath,
                   "# CrossShellXSH POSIX-mode profile\n"
                   "# Commands placed here run for interactive POSIX-mode sessions.\n");
    loadHistory(ctx);
    updateCurrentDirectory(ctx);
    loadPosixMounts(ctx);
    ctx->PrintPrompt = xshPrintPrompt;
    ctx->ExecuteLine = ExecuteLineImpl;
}

static int FinishShellContext(ShellContext *ctx, int result) {
    xshRestoreTerminal(ctx);
    SetConsoleCtrlHandler(ShellControlHandler, FALSE);
    g_ConsoleShell = NULL;
    xshClearCompletionCandidates(ctx);
    for (int i = 0; i < ctx->historyCount; i++) {
        free(ctx->history[i]);
        ctx->history[i] = NULL;
    }
    ctx->historyCount = 0;
    for (int i = 0; i < ctx->functionCount; i++) {
        free(ctx->functions[i].body);
        ctx->functions[i].body = NULL;
    }
    ctx->functionCount = 0;
    freePosixVars(ctx);
    if (ctx->batch) {
        releaseBatch(ctx->batch);
        ctx->batch = NULL;
    }
    if (ctx->windowsJob) {
        CloseHandle(ctx->windowsJob);
        ctx->windowsJob = NULL;
    }
    return result;
}

static int runXshMain(int argc, char **argv) {
    srand((unsigned)GetTickCount() ^ (unsigned)GetCurrentProcessId());
    ShellContext ctx;
    InitShellContext(&ctx);
    g_ConsoleShell = &ctx;
    SetConsoleCtrlHandler(ShellControlHandler, TRUE);
    if (argc == 2 && _stricmp(argv[1], "--self-test") == 0) {
        int testResult = xshRunSelfTest(&ctx);
        return FinishShellContext(&ctx, testResult);
    }
    if (argc == 2 && (_stricmp(argv[1], "--help") == 0 ||
                      _stricmp(argv[1], "-h") == 0 ||
                      strcmp(argv[1], "/?") == 0)) {
        printf("CrossShell %s - Dual CMD & POSIX command interpreter\n\n", CROSSSHELL_VERSION);
        printf("Usage:\n");
        printf("  xsh [--cmd | --posix] [options] [script [arguments ...]]\n");
        printf("  xsh [--cmd | --posix] [options] /C \"command\"\n");
        printf("  xsh [--cmd | --posix] [options] /K \"command\"\n");
        printf("  xsh --version | --help | --self-test\n\n");
        printf("Options:\n");
        printf("  --cmd                         Select CMD/batch mode\n");
        printf("  --posix                       Select POSIX/KSH mode\n");
        printf("  --posix-env=preserve|windows  Child PATH conversion mode\n");
        printf("  --terminal=auto|ansi|windows  Console VT processing mode\n");
        printf("  /Q                            Suppress startup banner\n");
        return FinishShellContext(&ctx, 0);
    }
    if (argc == 2 && (_stricmp(argv[1], "--version") == 0 ||
                      _stricmp(argv[1], "-version") == 0 ||
                      _stricmp(argv[1], "/version") == 0)) {
        printf("CrossShell %s\n", CROSSSHELL_VERSION);
        printf("Copyright (C) 2021 - 2026, Roberto J Dohnert and PC/OpenSystems LLC\n");
        printf("All Rights Reserved\n");
        printf("Licensed under the Terms of the BSD-3-Clause License\n");
        return FinishShellContext(&ctx, 0);
    }
    ShellMode requestedMode = loadConfiguredMode(ctx.configPath);
    bool modeOverridden = false;
    int firstArgument = 1;
    if (argc > 1 && (_stricmp(argv[1], "--posix") == 0 || _stricmp(argv[1], "-posix") == 0)) {
        requestedMode = SHELL_MODE_POSIX;
        modeOverridden = true;
        firstArgument++;
    } else if (argc > 1 && (_stricmp(argv[1], "--cmd") == 0 || _stricmp(argv[1], "-cmd") == 0)) {
        requestedMode = SHELL_MODE_CMD;
        modeOverridden = true;
        firstArgument++;
    }
    char resolvedScriptPath[MAX_PATH] = "";
    bool hasResolvedScriptPath = false;
    if (argc > firstArgument && _stricmp(argv[firstArgument], "/C") != 0 &&
        _stricmp(argv[firstArgument], "/K") != 0) {
        WCHAR wideArg[MAX_PATH * 2];
        WCHAR wideResolved[MAX_PATH * 2];
        if (xshUtf8ToWide(argv[firstArgument], wideArg,
                           (int)(sizeof(wideArg) / sizeof(wideArg[0]))) &&
            GetFileAttributesW(wideArg) != INVALID_FILE_ATTRIBUTES &&
            GetFullPathNameW(wideArg,
                             (DWORD)(sizeof(wideResolved) / sizeof(wideResolved[0])),
                             wideResolved, NULL) != 0) {
            hasResolvedScriptPath = xshWideToUtf8(wideResolved, resolvedScriptPath,
                                                  sizeof(resolvedScriptPath));
        }
    }
    SetShellMode(&ctx, requestedMode);
    bool quiet = false;
    bool remain = false;
    bool executeCommand = false;
    bool explicitTerminalMode = false;
    int commandIndex = argc;
    int commandOptionIndex = -1;
    for (int i = firstArgument; i < argc; i++) {
        if (_stricmp(argv[i], "/Q") == 0) quiet = true;
        else if (_strnicmp(argv[i], "--subshell-map=", 15) == 0) {
            unsigned long long rawHandle = _strtoui64(argv[i] + 15, NULL, 16);
            if (rawHandle != 0) {
                xshLoadSubshellSnapshot(&ctx, (HANDLE)(uintptr_t)rawHandle);
            }
        }
        else if (_strnicmp(argv[i], "--posix-env=", 12) == 0) {
            const char *selected = argv[i] + 12;
            if (_stricmp(selected, "preserve") == 0)
                ctx.posixChildEnvironmentMode = POSIX_CHILD_ENV_PRESERVE;
            else if (_stricmp(selected, "windows") == 0)
                ctx.posixChildEnvironmentMode = POSIX_CHILD_ENV_WINDOWS;
            else {
                fprintf(stderr, "xsh: --posix-env expects preserve or windows\n");
                return FinishShellContext(&ctx, 2);
            }
        } else if (_strnicmp(argv[i], "--terminal=", 11) == 0) {
            const char *selected = argv[i] + 11;
            if (_stricmp(selected, "auto") == 0)
                ctx.terminalMode = XSH_TERMINAL_AUTO;
            else if (_stricmp(selected, "ansi") == 0)
                ctx.terminalMode = XSH_TERMINAL_ANSI;
            else if (_stricmp(selected, "windows") == 0)
                ctx.terminalMode = XSH_TERMINAL_WINDOWS;
            else {
                fprintf(stderr, "xsh: --terminal expects auto, ansi, or windows\n");
                return FinishShellContext(&ctx, 2);
            }
            explicitTerminalMode = true;
        }
        else if (_stricmp(argv[i], "/D") == 0 || _stricmp(argv[i], "/F:ON") == 0 ||
                 _stricmp(argv[i], "/E:ON") == 0) continue;
        else if (_stricmp(argv[i], "/V:ON") == 0) ctx.delayedExpansion = true;
        else if (_stricmp(argv[i], "/V:OFF") == 0) ctx.delayedExpansion = false;
        else if (_stricmp(argv[i], "/E:OFF") == 0) ctx.extensions = false;
        else if (_stricmp(argv[i], "/C") == 0 || _stricmp(argv[i], "/K") == 0) {
            executeCommand = true;
            remain = _stricmp(argv[i], "/K") == 0;
            commandIndex = i + 1;
            commandOptionIndex = i;
            break;
        }
    }
    DWORD terminalError = ERROR_SUCCESS;
    if ((ctx.mode == SHELL_MODE_POSIX || explicitTerminalMode ||
         ctx.terminalMode != XSH_TERMINAL_AUTO) &&
        !xshConfigureTerminal(&ctx, ctx.terminalMode, &terminalError)) {
        fprintf(stderr, "xsh: cannot set %s terminal mode (Windows error %lu)\n",
                ctx.terminalMode == XSH_TERMINAL_ANSI ? "ANSI" : "Windows",
                terminalError);
        return FinishShellContext(&ctx, 1);
    }
    if (executeCommand) {
        char command[MAX_INPUT_BUFFER] = {0};
        if (commandIndex + 1 == argc) {
            snprintf(command, sizeof(command), "%s", argv[commandIndex]);
        } else if (getCommandTailAfterArgument(commandOptionIndex, command, sizeof(command))) {
            /* Command tail copied as UTF-8. */
        } else {
            for (int i = commandIndex; i < argc; i++) {
                if (i > commandIndex) appendText(command, sizeof(command), " ");
                appendText(command, sizeof(command), argv[i]);
            }
        }
        int result = ctx.ExecuteLine(&ctx, command);
        if (!remain) {
            if (ctx.trapCommands[0][0]) ctx.ExecuteLine(&ctx, ctx.trapCommands[0]);
            return FinishShellContext(&ctx, result);
        }
    }
    while (argc > firstArgument &&
           (_stricmp(argv[firstArgument], "/Q") == 0 ||
            _stricmp(argv[firstArgument], "/D") == 0 ||
            _stricmp(argv[firstArgument], "/F:ON") == 0 ||
            _stricmp(argv[firstArgument], "/V:ON") == 0 ||
            _stricmp(argv[firstArgument], "/V:OFF") == 0 ||
            _strnicmp(argv[firstArgument], "--posix-env=", 12) == 0 ||
            _strnicmp(argv[firstArgument], "--terminal=", 11) == 0 ||
            _strnicmp(argv[firstArgument], "--subshell-map=", 15) == 0 ||
            _stricmp(argv[firstArgument], "/E:ON") == 0 ||
            _stricmp(argv[firstArgument], "/E:OFF") == 0)) {
        firstArgument++;
    }
    char **batchArguments = argc > firstArgument ? argv + firstArgument : NULL;
    if (!executeCommand && argc > firstArgument) {
        const char *scriptPath = hasResolvedScriptPath ? resolvedScriptPath : argv[firstArgument];
        WCHAR wideScript[MAX_PATH * 2];
        DWORD attributes = xshUtf8ToWide(scriptPath, wideScript,
                                         (int)(sizeof(wideScript) / sizeof(wideScript[0])))
            ? GetFileAttributesW(wideScript)
            : INVALID_FILE_ATTRIBUTES;
        bool posixScript = ctx.mode == SHELL_MODE_POSIX;
        const char *extension = strrchr(scriptPath, '.');
        if (!modeOverridden && extension &&
            (_stricmp(extension, ".sh") == 0 || _stricmp(extension, ".ksh") == 0 ||
             _stricmp(extension, ".bash") == 0)) posixScript = true;
        if (!modeOverridden && !posixScript && fileExists(scriptPath)) {
            FILE *probe = NULL;
            if (openFileUtf8(&probe, scriptPath, "r") == 0 && probe) {
                char shebang[128] = "";
                if (fgets(shebang, sizeof(shebang), probe) &&
                    (strstr(shebang, "#!/bin/sh") || strstr(shebang, "#!/bin/bash") ||
                     strstr(shebang, "#!/bin/ksh"))) posixScript = true;
                fclose(probe);
            }
        }
        if (attributes != INVALID_FILE_ATTRIBUTES) {
            if (posixScript) {
                SetShellMode(&ctx, SHELL_MODE_POSIX);
                int result = ExecutePosixScript(&ctx, scriptPath, argc - firstArgument, batchArguments);
                if (ctx.trapCommands[0][0]) ctx.ExecuteLine(&ctx, ctx.trapCommands[0]);
                return FinishShellContext(&ctx, result);
            }
            int result = ExecuteBatch(&ctx, scriptPath, argc - firstArgument,
                                      batchArguments, false);
            return FinishShellContext(&ctx, result);
        }
        fprintf(stderr, "The system cannot find the path specified.\n");
        return FinishShellContext(&ctx, 1);
    }
    if (!quiet) {
        printStartupHeader();
    }
    if (ctx.mode == SHELL_MODE_POSIX && _isatty(_fileno(stdin))) {
        const char *startupNames[] = {".xshrc", ".kshrc", ".profile"};
        for (size_t i = 0; i < sizeof(startupNames) / sizeof(startupNames[0]); i++) {
            char startup[MAX_PATH];
            makeHomePath(startup, sizeof(startup), ctx.homePath, startupNames[i]);
            if (fileExists(startup)) ExecutePosixScript(&ctx, startup, 0, NULL);
        }
        char envScript[MAX_PATH] = "";
        if (getEnvironmentValue("ENV", envScript, sizeof(envScript)) && envScript[0]) {
            char expandedEnv[MAX_PATH] = "";
            char windowsEnv[MAX_PATH] = "";
            const char *candidate = envScript;
            if (xshExpandPosixLine(&ctx, envScript, expandedEnv, sizeof(expandedEnv)) &&
                expandedEnv[0]) {
                candidate = expandedEnv;
            }
            if (toWindowsPath(&ctx, candidate, windowsEnv, sizeof(windowsEnv)) &&
                fileExists(windowsEnv)) {
                ExecutePosixScript(&ctx, windowsEnv, 0, NULL);
            }
        }
    }
    char input[MAX_INPUT_BUFFER];
    while (ctx.running) {
        ctx.PrintPrompt(&ctx);
        if (!xshReadInteractiveLine(&ctx, input, sizeof(input))) break;
        input[strcspn(input, "\r\n")] = '\0';
        appendHistory(&ctx, input);
        ctx.ExecuteLine(&ctx, input);
    }
    while (ctx.localDepth) CmdEndlocal(&ctx, 0, NULL, NULL);
    if (ctx.trapCommands[0][0]) ctx.ExecuteLine(&ctx, ctx.trapCommands[0]);
    return FinishShellContext(&ctx, ctx.lastExitCode);
}

int wmain(int argc, wchar_t **wargv) {
    char **argv = calloc((size_t)(argc > 0 ? argc + 1 : 1), sizeof(char *));
    if (!argv) return 1;
    for (int i = 0; i < argc; i++) {
        int needed = WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, NULL, 0, NULL, NULL);
        if (needed <= 0) needed = 1;
        argv[i] = malloc((size_t)needed);
        if (!argv[i]) {
            for (int j = 0; j < i; j++) free(argv[j]);
            free(argv);
            return 1;
        }
        if (WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, argv[i], needed, NULL, NULL) <= 0) {
            argv[i][0] = '\0';
        }
    }
    int result = runXshMain(argc, argv);
    for (int i = 0; i < argc; i++) free(argv[i]);
    free(argv);
    return result;
}
