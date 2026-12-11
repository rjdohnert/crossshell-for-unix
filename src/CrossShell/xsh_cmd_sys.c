#include "xsh_internal.h"
#include "xsh_cmd.h"
#include "xsh_expansion.h"
#include "xsh_process.h"
#include <ctype.h>
#include <direct.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int CmdAssoc(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Displays or modifies file name extension associations.\n\nASSOC [.ext[=[fileType]]]\n\n"
               "  .ext      Specifies the file extension to associate the file type with.\n"
               "  fileType  Specifies the file type to associate with the file extension.\n\n"
               "Type ASSOC without parameters to display all associations.\n");
        return 0;
    }
    if (argc == 1) {
        for (DWORD index = 0;; index++) {
            char name[256], data[MAX_ENV_VALUE];
            LONG status = RegEnumKeyExA(HKEY_CLASSES_ROOT, index, name,
                                        &(DWORD){sizeof(name)}, NULL, NULL, NULL, NULL);
            if (status == ERROR_NO_MORE_ITEMS) break;
            if (status != ERROR_SUCCESS) continue;
            if (name[0] == '.') {
                DWORD dataLength = sizeof(data);
                if (RegGetValueA(HKEY_CLASSES_ROOT, name, NULL, RRF_RT_REG_SZ, NULL,
                                data, &dataLength) == ERROR_SUCCESS) printf("%s=%s\n", name, data);
            }
        }
        return 0;
    }
    char argument[MAX_INPUT_BUFFER];
    joinArguments(argv, 1, argument, sizeof(argument));
    char *equals = strchr(argument, '=');
    if (!equals) {
        char value[MAX_ENV_VALUE] = {0};
        DWORD valueSize = sizeof(value);
        LONG status = RegGetValueA(HKEY_CLASSES_ROOT, argument, NULL, RRF_RT_REG_SZ,
                                   NULL, value, &valueSize);
        if (status == ERROR_SUCCESS) printf("%s=%s\n", argument, value);
        else printf("File association not found for extension %s\n", argument);
        return status == ERROR_SUCCESS ? 0 : 1;
    }
    *equals++ = '\0';
    if (!*equals) {
        LONG status = RegDeleteKeyA(HKEY_CLASSES_ROOT, argument);
        return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND ? 0 : 1;
    }
    LONG status = RegSetKeyValueA(HKEY_CLASSES_ROOT, argument, NULL, REG_SZ, equals,
                                  (DWORD)strlen(equals) + 1);
    return status == ERROR_SUCCESS ? 0 : 1;
}

int CmdBreak(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Sets or clears extended CTRL+C checking.\n\nBREAK [ON | OFF]\n");
        return 0;
    }
    return 0;
}

int CmdCls(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Clears the screen.\n\nCLS\n");
        return 0;
    }
    clearConsole();
    return 0;
}

int CmdColor(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Sets the default console foreground and background colors.\n\nCOLOR [attr]\n");
        return 0;
    }
    int attribute = 7;
    if (argc > 1) {
        const char *digits = argv[1];
        if (strlen(digits) != 2) {
            printf("The parameter format is incorrect.\n");
            return 1;
        }
        int background, foreground;
        if (!parseHexDigit(digits[0], &background) || !parseHexDigit(digits[1], &foreground) ||
            background == foreground) {
            printf("The parameter format is incorrect.\n");
            return 1;
        }
        attribute = (background << 4) | foreground;
    }
    if (!SetConsoleTextAttribute(GetStdHandle(STD_OUTPUT_HANDLE), (WORD)attribute)) return 1;
    clearConsole();
    return 0;
}


int CmdEcho(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)argv;
    if (commandNeedsHelp(argc, argv)) {
        printf("Displays messages, or turns command-echoing on or off.\n\nECHO [ON | OFF]\nECHO [message]\n");
        return 0;
    }
    const char *message = raw;
    while (*message && !isspace((unsigned char)*message)) message++;
    while (*message == ' ' || *message == '\t') message++;
    if (raw[4] == '.' || raw[4] == '(' || raw[4] == '/') {
        if (raw[4] == '.' || raw[4] == '(') {
            printf("%s\n", raw + 5);
            return 0;
        }
    }
    if (argc == 1) {
        printf("ECHO is %s.\n", ctx->echoCommands ? "on" : "off");
        return 0;
    }
    if (_stricmp(message, "ON") == 0) {
        ctx->echoCommands = true;
        return 0;
    }
    if (_stricmp(message, "OFF") == 0) {
        ctx->echoCommands = false;
        return 0;
    }
    printf("%s\n", message);
    return 0;
}

int enumerateEnvironment(const char *prefix) {
    LPCH environment = GetEnvironmentStringsA();
    if (!environment) return 1;
    int count = 0;
    for (LPCH variable = environment; *variable; variable += strlen(variable) + 1) {
        if (variable[0] != '=' && (!prefix || _strnicmp(variable, prefix, strlen(prefix)) == 0)) {
            printf("%s\n", variable);
            count++;
        }
    }
    FreeEnvironmentStringsA(environment);
    if (!count && prefix) printf("Environment variable %s not defined\n", prefix);
    return count ? 0 : 1;
}

int CmdSet(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx;
    if (commandNeedsHelp(argc, argv)) {
        printf("Displays, sets, or removes environment variables.\n\nSET [variable=[string]]\n"
               "SET /A expression\nSET /P variable=[promptString]\nSET\n");
        return 0;
    }
    if (argc == 1) return enumerateEnvironment(NULL);
    if (_stricmp(argv[1], "/A") == 0) {
        const char *start = raw;
        while (*start && !isspace((unsigned char)*start)) start++;
        while (*start == ' ' || *start == '\t') start++;
        while (*start && *start != ' ' && *start != '\t') start++;
        while (*start == ' ' || *start == '\t') start++;
        char expression[MAX_INPUT_BUFFER];
        snprintf(expression, sizeof(expression), "%s", start);
        char *destination = NULL;
        char *equals = strchr(expression, '=');
        char compound = 0;
        if (equals) {
            if (equals > expression && strchr("+-*/%&|^", equals[-1])) {
                compound = equals[-1];
                equals[-1] = '\0';
            } else {
                *equals = '\0';
            }
            destination = trim(expression);
            equals++;
        }
        const char *mathExpression = destination ? trim(equals) : expression;
        bool valid = false;
        long long value = arithmeticValue(mathExpression, &valid);
        if (!valid) return printSyntaxError("SET");
        if (destination) {
            if (compound) {
                char oldValue[128] = {0};
                getEnvironmentValue(destination, oldValue, sizeof(oldValue));
                long long old = strtoll(oldValue, NULL, 0);
                switch (compound) {
                    case '+': value = old + value; break;
                    case '-': value = old - value; break;
                    case '*': value = old * value; break;
                    case '/': value = value ? old / value : 0; break;
                    case '%': value = value ? old % value : 0; break;
                    case '&': value = old & value; break;
                    case '|': value = old | value; break;
                    case '^': value = old ^ value; break;
                }
            }
            char result[64];
            snprintf(result, sizeof(result), "%lld", value);
            SetEnvironmentVariableA(destination, result);
        }
        printf("%lld\n", value);
        return (int)value != 0 ? 0 : 1;
    }
    if (_stricmp(argv[1], "/P") == 0) {
        const char *pair = argc > 2 ? argv[2] : "";
        char declaration[MAX_INPUT_BUFFER];
        joinArguments(argv, 2, declaration, sizeof(declaration));
        pair = declaration;
        char *equals = strchr(declaration, '=');
        if (!equals) return printSyntaxError("SET");
        *equals++ = '\0';
        if (equals[0]) printf("%s", equals);
        fflush(stdout);
        char answer[MAX_INPUT_BUFFER];
        if (!fgets(answer, sizeof(answer), stdin)) answer[0] = '\0';
        answer[strcspn(answer, "\r\n")] = '\0';
        SetEnvironmentVariableA(trim((char *)pair), answer);
        return 0;
    }
    char assignment[MAX_INPUT_BUFFER];
    const char *rawStart = raw;
    while (*rawStart && !isspace((unsigned char)*rawStart)) rawStart++;
    while (*rawStart == ' ' || *rawStart == '\t') rawStart++;
    snprintf(assignment, sizeof(assignment), "%s", rawStart);
    if (strlen(assignment) >= 2 && assignment[0] == '"' &&
        assignment[strlen(assignment) - 1] == '"') {
        assignment[strlen(assignment) - 1] = '\0';
        memmove(assignment, assignment + 1, strlen(assignment));
    }
    char *equals = strchr(assignment, '=');
    if (!equals) return enumerateEnvironment(assignment);
    *equals++ = '\0';
    char *name = stripQuotes(trim(assignment));
    if (!name[0]) return printSyntaxError("SET");
    if (!SetEnvironmentVariableA(name, equals[0] ? equals : NULL)) return 1;
    return 0;
}


int CmdPath(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Displays or sets a search path for executable files.\n\nPATH [[drive:]path[;...]]\nPATH ;\n");
        return 0;
    }
    if (argc == 1) {
        char value[MAX_ENV_VALUE] = {0};
        getEnvironmentValue("PATH", value, sizeof(value));
        printf("PATH=%s\n", value);
        return 0;
    }
    char value[MAX_INPUT_BUFFER];
    joinArguments(argv, 1, value, sizeof(value));
    if (value[0] == ';' && value[1] == '\0') value[0] = '\0';
    if (value[0] == '=') memmove(value, value + 1, strlen(value));
    SetEnvironmentVariableA("PATH", value[0] ? value : NULL);
    return 0;
}

int CmdPrompt(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)argv;
    if (commandNeedsHelp(argc, argv)) {
        printf("Changes the cmd.exe command prompt.\n\nPROMPT [text]\n");
        return 0;
    }
    const char *value = raw;
    while (*value && !isspace((unsigned char)*value)) value++;
    while (*value == ' ' || *value == '\t') value++;
    if (argc == 1) {
        SetEnvironmentVariableA("PROMPT", NULL);
        snprintf(ctx->promptFormat, sizeof(ctx->promptFormat), "%s", "$P$G");
    } else if (!SetEnvironmentVariableA("PROMPT", value)) {
        snprintf(ctx->promptFormat, sizeof(ctx->promptFormat), "%s", "$P$G");
    } else {
        snprintf(ctx->promptFormat, sizeof(ctx->promptFormat), "%s", value);
    }
    return 0;
}

int CmdPause(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Suspends processing of a batch program and displays a message.\n\nPAUSE\n");
        return 0;
    }
    printf("Press any key to continue . . . ");
    fflush(stdout);
    getchar();
    printf("\n");
    return 0;
}

int CmdPushd(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Stores the current directory for use by POPD, then changes to it.\n\nPUSHD [path | ..]\n");
        return 0;
    }
    if (argc != 2 || ctx->directoryCount >= MAX_DIRECTORY_STACK) return printSyntaxError("PUSHD");
    char previous[MAX_PATH];
    snprintf(previous, sizeof(previous), "%s", ctx->currentDirectory);
    if (!SetCurrentDirectoryA(argv[1])) return printWin32Error(NULL, argv[1], GetLastError());
    snprintf(ctx->directories[ctx->directoryCount++], MAX_PATH, "%s", previous);
    updateCurrentDirectory(ctx);
    return 0;
}

int CmdPopd(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Changes to the directory stored by PUSHD.\n\nPOPD\n");
        return 0;
    }
    if (ctx->directoryCount == 0) return 0;
    const char *target = ctx->directories[--ctx->directoryCount];
    if (!SetCurrentDirectoryA(target)) return printWin32Error(NULL, target, GetLastError());
    updateCurrentDirectory(ctx);
    return 0;
}

int CmdTitle(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)argv;
    if (commandNeedsHelp(argc, argv)) {
        printf("Sets the window title for the command prompt window.\n\nTITLE [string]\n");
        return 0;
    }
    const char *title = raw;
    while (*title && !isspace((unsigned char)*title)) title++;
    while (*title == ' ' || *title == '\t') title++;
    SetConsoleTitleA(title);
    return 0;
}

int CmdVer(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Displays the Windows version.\n\nVER\n");
        return 0;
    }
    DWORD major = 10, minor = 0, build = 0;
    windowsVersion(&major, &minor, &build);
    printf("\nMicrosoft Windows [Version %lu.%lu.%lu]\n", major, minor, build);
    return 0;
}

int CmdVerify(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Tells Windows whether to verify that your files are written correctly.\n\nVERIFY [ON | OFF]\n");
        return 0;
    }
    if (argc == 1) {
        printf("VERIFY is %s.\n", ctx->verification ? "on" : "off");
        return 0;
    }
    if (_stricmp(argv[1], "ON") == 0) ctx->verification = true;
    else if (_stricmp(argv[1], "OFF") == 0) ctx->verification = false;
    else return printSyntaxError("VERIFY");
    return 0;
}

int CmdVol(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Displays a disk volume label and serial number.\n\nVOL [drive:]\n");
        return 0;
    }
    const char *root = argc > 1 ? argv[1] : ctx->currentDirectory;
    char driveRoot[8] = {0};
    if (root[0] && root[1] == ':') snprintf(driveRoot, sizeof(driveRoot), "%.2s\\", root);
    else snprintf(driveRoot, sizeof(driveRoot), "%.2s\\", ctx->currentDirectory);
    char name[MAX_PATH] = {0};
    DWORD serial = 0;
    if (!GetVolumeInformationA(driveRoot, name, sizeof(name), &serial, NULL, NULL, NULL, 0))
        return printWin32Error(NULL, driveRoot, GetLastError());
    if (name[0]) printf(" Volume in drive %c is %s\n", (char)toupper(driveRoot[0]), name);
    else printf(" Volume in drive %c has no label.\n", (char)toupper(driveRoot[0]));
    printf(" Volume Serial Number is %04X-%04X\n", HIWORD(serial), LOWORD(serial));
    return 0;
}

int CmdDate(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Displays or sets the date.\n\nDATE [/T | date]\n");
        return 0;
    }
    SYSTEMTIME now;
    GetLocalTime(&now);
    bool displayOnly = argc == 1 || _stricmp(argv[1], "/T") == 0;
    if (!displayOnly) {
        SYSTEMTIME updated = now;
        unsigned int a, b, c;
        if (sscanf_s(argv[1], "%u-%u-%u", &a, &b, &c) == 3 ||
            sscanf_s(argv[1], "%u/%u/%u", &a, &b, &c) == 3) {
            updated.wMonth = (WORD)a;
            updated.wDay = (WORD)b;
            updated.wYear = (WORD)(c < 100 ? c + 2000 : c);
            if (!SetLocalTime(&updated)) return printWin32Error(NULL, "date", GetLastError());
            GetLocalTime(&now);
        } else return printSyntaxError("DATE");
    } else if (argc == 1) {
        printf("The current date is: %02u/%02u/%04u\n", now.wMonth, now.wDay, now.wYear);
        printf("Enter the new date: (mm-dd-yy) ");
        fflush(stdout);
        char value[128];
        if (fgets(value, sizeof(value), stdin) && value[0] != '\r' && value[0] != '\n') {
            unsigned int a, b, c;
            if (sscanf_s(value, "%u-%u-%u", &a, &b, &c) >= 3) {
                now.wMonth = (WORD)a; now.wDay = (WORD)b; now.wYear = (WORD)(c < 100 ? c + 2000 : c);
                if (!SetLocalTime(&now)) return 1;
            } else return printSyntaxError("DATE");
        }
        return 0;
    }
    printf("The current date is: %02u/%02u/%04u\n", now.wMonth, now.wDay, now.wYear);
    return 0;
}

int CmdTime(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Displays or sets the system time.\n\nTIME [/T | time]\n");
        return 0;
    }
    SYSTEMTIME now;
    GetLocalTime(&now);
    bool displayOnly = argc == 1 || _stricmp(argv[1], "/T") == 0;
    if (!displayOnly) {
        unsigned int hour, minute, second = 0;
        if (sscanf_s(argv[1], "%u:%u:%u", &hour, &minute, &second) < 2) return printSyntaxError("TIME");
        now.wHour = (WORD)hour; now.wMinute = (WORD)minute; now.wSecond = (WORD)second;
        if (!SetLocalTime(&now)) return printWin32Error(NULL, "time", GetLastError());
    } else if (argc == 1) {
        printf("The current time is: %2u:%02u:%02u.%02u\n", now.wHour, now.wMinute, now.wSecond, now.wMilliseconds / 10);
        printf("Enter the new time: ");
        fflush(stdout);
        char value[128];
        if (fgets(value, sizeof(value), stdin) && value[0] != '\r' && value[0] != '\n') {
            unsigned int hour, minute, second = 0;
            if (sscanf_s(value, "%u:%u:%u", &hour, &minute, &second) >= 2) {
                now.wHour = (WORD)hour; now.wMinute = (WORD)minute; now.wSecond = (WORD)second;
                if (!SetLocalTime(&now)) return 1;
            } else return printSyntaxError("TIME");
        }
        return 0;
    }
    printf("The current time is: %2u:%02u:%02u.%02u\n", now.wHour, now.wMinute, now.wSecond, now.wMilliseconds / 10);
    return 0;
}

int CmdSetlocal(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Begins localization of environment changes in a batch file.\n\n"
               "SETLOCAL [ENABLEEXTENSIONS | DISABLEEXTENSIONS] [ENABLEDELAYEDEXPANSION | DISABLEDELAYEDEXPANSION]\n");
        return 0;
    }
    if (ctx->localDepth >= MAX_LOCAL_STACK) return 1;
    LocalScope *scope = &ctx->localScopes[ctx->localDepth++];
    scope->environment = scopeEnvironmentCopy();
    snprintf(scope->directory, sizeof(scope->directory), "%s", ctx->currentDirectory);
    scope->delayedExpansion = ctx->delayedExpansion;
    scope->extensions = ctx->extensions;
    for (int i = 1; i < argc; i++) {
        if (_stricmp(argv[i], "ENABLEEXTENSIONS") == 0) ctx->extensions = true;
        else if (_stricmp(argv[i], "DISABLEEXTENSIONS") == 0) ctx->extensions = false;
        else if (_stricmp(argv[i], "ENABLEDELAYEDEXPANSION") == 0) ctx->delayedExpansion = true;
        else if (_stricmp(argv[i], "DISABLEDELAYEDEXPANSION") == 0) ctx->delayedExpansion = false;
    }
    return 0;
}

int CmdEndlocal(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Ends localization of environment changes in a batch file.\n\nENDLOCAL\n");
        return 0;
    }
    if (ctx->localDepth == 0) return 0;
    LocalScope *scope = &ctx->localScopes[--ctx->localDepth];
    restoreEnvironment(scope->environment);
    free(scope->environment);
    SetCurrentDirectoryA(scope->directory);
    updateCurrentDirectory(ctx);
    ctx->delayedExpansion = scope->delayedExpansion;
    ctx->extensions = scope->extensions;
    return 0;
}

int CmdShift(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Changes the position of replaceable parameters in a batch file.\n\nSHIFT [/n]\n");
        return 0;
    }
    if (!ctx->batch) return 0;
    int start = 1;
    if (argc > 1) {
        if (argv[1][0] != '/' || argv[1][1] < '0' || argv[1][1] > '8' ||
            argv[1][2]) return printSyntaxError("SHIFT");
        start = argv[1][1] - '0';
    }
    BatchContext *batch = ctx->batch;
    if (start < batch->argumentCount) {
        free(batch->arguments[start]);
        memmove(batch->arguments + start, batch->arguments + start + 1,
                (size_t)(batch->argumentCount - start - 1) * sizeof(char *));
        batch->argumentCount--;
    } else return 0;
    for (int i = 0; i < 10; i++) {
        free(batch->parameters[i]);
        batch->parameters[i] = i < batch->argumentCount ? _strdup(batch->arguments[i]) : NULL;
    }
    batch->shiftCount++;
    free(batch->allParameters);
    size_t length = 1;
    for (int i = 1; i < 10; i++)
        if (batch->parameters[i]) length += strlen(batch->parameters[i]) + 1;
    batch->allParameters = calloc(length, 1);
    for (int i = 1; i < 10; i++) {
        if (!batch->parameters[i]) continue;
        if (batch->allParameters[0]) strcat_s(batch->allParameters, length, " ");
        strcat_s(batch->allParameters, length, batch->parameters[i]);
    }
    return 0;
}

int CmdExit(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Quits CMD.EXE or the current batch script.\n\nEXIT [/B] [exitCode]\n");
        return 0;
    }
    if (argc > 1 && _stricmp(argv[1], "/B") == 0) {
        if (argc > 3) return printSyntaxError("EXIT");
        char *end = NULL;
        long parsed = argc > 2 ? strtol(argv[2], &end, 10) : ctx->lastExitCode;
        if (argc > 2 && (!end || *end)) return printSyntaxError("EXIT");
        int code = (int)parsed;
        if (ctx->batch) {
            ctx->batch->lineIndex = ctx->batch->lineCount;
            ctx->batch->jumped = true;
        }
        return code;
    }
    if (argc > 1) ctx->lastExitCode = atoi(argv[1]);
    ctx->running = false;
    return ctx->lastExitCode;
}

int CmdRem(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Records comments in a batch file or CONFIG.SYS.\n\nREM [comment]\n");
        return 0;
    }
    return 0;
}

int CmdFtype(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Displays or modifies file types used in file extension associations.\n\nFTYPE [fileType[=[openCommandString]]]\n");
        return 0;
    }
    if (argc == 1) {
        for (DWORD index = 0;; index++) {
            char name[256] = {0};
            DWORD length = sizeof(name);
            LONG status = RegEnumKeyA(HKEY_CLASSES_ROOT, index, name, length);
            if (status == ERROR_NO_MORE_ITEMS) break;
            char subkey[MAX_PATH];
            snprintf(subkey, sizeof(subkey), "%s\\shell\\open\\command", name);
            char command[MAX_INPUT_BUFFER] = {0};
            DWORD size = sizeof(command);
            if (RegGetValueA(HKEY_CLASSES_ROOT, subkey, NULL, RRF_RT_REG_SZ, NULL, command, &size) ==
                ERROR_SUCCESS && command[0]) printf("%s=%s\n", name, command);
        }
        return 0;
    }
    char declaration[MAX_INPUT_BUFFER];
    joinArguments(argv, 1, declaration, sizeof(declaration));
    char *equals = strchr(declaration, '=');
    if (!equals) {
        char key[MAX_PATH];
        snprintf(key, sizeof(key), "%s\\shell\\open\\command", declaration);
        char command[MAX_INPUT_BUFFER] = {0};
        DWORD size = sizeof(command);
        LONG status = RegGetValueA(HKEY_CLASSES_ROOT, key, NULL, RRF_RT_REG_SZ, NULL, command, &size);
        if (status == ERROR_SUCCESS) printf("%s=%s\n", declaration, command);
        else printf("File type '%s' not found or no open command associated with it.\n", declaration);
        return status == ERROR_SUCCESS ? 0 : 1;
    }
    *equals++ = '\0';
    char key[MAX_PATH];
    snprintf(key, sizeof(key), "%s\\shell\\open\\command", declaration);
    if (!equals[0]) RegDeleteTreeA(HKEY_CLASSES_ROOT, declaration);
    else {
        LONG status = RegSetKeyValueA(HKEY_CLASSES_ROOT, key, NULL, REG_SZ, equals,
                                      (DWORD)strlen(equals) + 1);
        if (status != ERROR_SUCCESS) return 1;
    }
    return 0;
}


int CmdCall(ShellContext *ctx, int argc, char **argv, const char *raw) {
    if (commandNeedsHelp(argc, argv)) {
        printf("Calls one batch program from another, or calls a command.\n\nCALL [drive:][path]filename [batch-parameters]\nCALL :label [arguments]\n");
        return 0;
    }
    if (argc < 2) return printSyntaxError("CALL");
    if (argv[1][0] == ':') {
        if (!ctx->batch) {
            fprintf(stderr, "The system cannot find the batch label specified - %s\n", argv[1] + 1);
            return 1;
        }
        int line = findBatchLabel(ctx->batch, argv[1]);
        if (line < 0) {
            fprintf(stderr, "The system cannot find the batch label specified - %s\n", argv[1] + 1);
            return 1;
        }
        if (ctx->batch->callDepth >= (int)(sizeof(ctx->batch->callReturns) /
                                           sizeof(ctx->batch->callReturns[0])))
            return 1;
        int depth = ctx->batch->callDepth++;
        ctx->batch->callReturns[depth] = ctx->batch->lineIndex;
        for (int i = 0; i < 10; i++)
            ctx->batch->callParameters[depth][i] =
                ctx->batch->parameters[i] ? _strdup(ctx->batch->parameters[i]) : NULL;
        ctx->batch->callAllParameters[depth] =
            ctx->batch->allParameters ? _strdup(ctx->batch->allParameters) : NULL;
        for (int i = 1; i < 10; i++) {
            free(ctx->batch->parameters[i]);
            ctx->batch->parameters[i] =
                i < argc - 1 ? _strdup(argv[i + 1]) : NULL;
        }
        free(ctx->batch->allParameters);
        ctx->batch->allParameters = calloc(MAX_INPUT_BUFFER, 1);
        joinArguments(argv, 2, ctx->batch->allParameters, MAX_INPUT_BUFFER);
        ctx->batch->lineIndex = line;
        return 0;
    }
    char resolved[MAX_PATH] = "";
    if (resolveCmdExecutable(argv[1], resolved, sizeof(resolved))) {
        const char *extension = strrchr(resolved, '.');
        if (extension && (_stricmp(extension, ".cmd") == 0 ||
                          _stricmp(extension, ".bat") == 0))
            return ExecuteBatch(ctx, resolved, argc - 1, argv + 1, true);
    }
    const char *command = raw;
    while (*command && !isspace((unsigned char)*command)) command++;
    while (*command == ' ' || *command == '\t') command++;
    char secondExpansion[MAX_INPUT_BUFFER];
    if (!xshExpandLine(ctx, command, secondExpansion, sizeof(secondExpansion)))
        return printSyntaxError("CALL");
    return ctx->ExecuteLine(ctx, secondExpansion);
}

int CmdGoto(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Directs command processing to a labeled line in a batch program.\n\n"
               "GOTO label\nGOTO :EOF\n");
        return 0;
    }
    if (!ctx->batch) return 0;
    if (argc > 1 && _stricmp(argv[1], ":EOF") == 0) {
        if (ctx->batch->callDepth) {
            int depth = --ctx->batch->callDepth;
            ctx->batch->lineIndex = ctx->batch->callReturns[depth];
            for (int i = 0; i < 10; i++) {
                free(ctx->batch->parameters[i]);
                ctx->batch->parameters[i] = ctx->batch->callParameters[depth][i];
                ctx->batch->callParameters[depth][i] = NULL;
            }
            free(ctx->batch->allParameters);
            ctx->batch->allParameters = ctx->batch->callAllParameters[depth];
            ctx->batch->callAllParameters[depth] = NULL;
        }
        else
            ctx->batch->lineIndex = ctx->batch->lineCount;
        ctx->batch->jumped = true;
        return 0;
    }
    if (argc < 2) return printSyntaxError("GOTO");
    int line = findBatchLabel(ctx->batch, argv[1]);
    if (line < 0) {
        fprintf(stderr, "The system cannot find the batch label specified - %s\n", argv[1]);
        return 1;
    }
    ctx->batch->lineIndex = line;
    ctx->batch->jumped = true;
    return 0;
}

static const char *skipRawArguments(const char *text, int count) {
    const char *cursor = text;
    for (int i = 0; i < count; i++) {
        while (*cursor == ' ' || *cursor == '\t') cursor++;
        bool quoted = false;
        while (*cursor) {
            if (*cursor == '^' && cursor[1]) {
                cursor += 2;
                continue;
            }
            if (*cursor == '"') quoted = !quoted;
            if (!quoted && (*cursor == ' ' || *cursor == '\t')) break;
            cursor++;
        }
        while (*cursor == ' ' || *cursor == '\t') cursor++;
    }
    return cursor;
}

int CmdIf(ShellContext *ctx, int argc, char **argv, const char *raw) {
    if (commandNeedsHelp(argc, argv)) {
        printf("Performs conditional processing in batch programs.\n\n"
               "IF [not] errorlevel number command [else expression]\n"
               "IF [not] string1==string2 command [else expression]\n"
               "IF [not] exist filename command [else expression]\n"
               "IF [/i] [not] string1 compare-op string2 command [else expression]\n"
               "IF [not] defined variable command [else expression]\n");
        return 0;
    }
    int index = 1;
    bool insensitive = false, negate = false, result = false;
    if (index < argc && _stricmp(argv[index], "/I") == 0) {
        insensitive = true;
        index++;
    }
    if (index < argc && _stricmp(argv[index], "NOT") == 0) {
        negate = true;
        index++;
    }
    if (index < argc && _stricmp(argv[index], "ERRORLEVEL") == 0 && index + 1 < argc) {
        result = ctx->lastExitCode >= atoi(argv[index + 1]);
        index += 2;
    } else if (index < argc && _stricmp(argv[index], "EXIST") == 0 && index + 1 < argc) {
        result = GetFileAttributesA(argv[index + 1]) != INVALID_FILE_ATTRIBUTES;
        index += 2;
    } else if (index < argc && _stricmp(argv[index], "DEFINED") == 0 && index + 1 < argc) {
        char value[MAX_ENV_VALUE];
        result = getEnvironmentValue(argv[index + 1], value, sizeof(value));
        index += 2;
    } else if (index < argc && _stricmp(argv[index], "CMDEXTVERSION") == 0 && index + 1 < argc) {
        result = 2 >= atoi(argv[index + 1]);
        index += 2;
    } else if (index < argc) {
        char *equals = strstr(argv[index], "==");
        if (equals) {
            *equals = '\0';
            const char *left = argv[index];
            const char *right = equals + 2;
            result = insensitive ? _stricmp(left, right) == 0 : strcmp(left, right) == 0;
            index++;
        } else if (index + 2 < argc) {
            long long left = strtoll(argv[index], NULL, 0);
            long long right = strtoll(argv[index + 2], NULL, 0);
            const char *comparison = argv[index + 1];
            if (_stricmp(comparison, "EQU") == 0) result = left == right;
            else if (_stricmp(comparison, "NEQ") == 0) result = left != right;
            else if (_stricmp(comparison, "LSS") == 0) result = left < right;
            else if (_stricmp(comparison, "LEQ") == 0) result = left <= right;
            else if (_stricmp(comparison, "GTR") == 0) result = left > right;
            else if (_stricmp(comparison, "GEQ") == 0) result = left >= right;
            else if (strcmp(comparison, "==") == 0)
                result = insensitive ? _stricmp(argv[index], argv[index + 2]) == 0
                                     : strcmp(argv[index], argv[index + 2]) == 0;
            else return printSyntaxError("IF");
            index += 3;
        } else return printSyntaxError("IF");
    }
    result = negate ? !result : result;
    int consumed = index;
    char trueCommand[MAX_INPUT_BUFFER] = "";
    char falseCommand[MAX_INPUT_BUFFER] = "";
    const char *tail = skipRawArguments(raw, consumed);
    while (*tail == ' ' || *tail == '\t') tail++;
    int parentheses = 0;
    const char *elseWord = NULL;
    bool quote = false;
    for (const char *cursor = tail; *cursor; cursor++) {
        if (*cursor == '^') {
            cursor++;
            continue;
        }
        if (*cursor == '"') quote = !quote;
        if (quote) continue;
        if (*cursor == '(') parentheses++;
        else if (*cursor == ')') parentheses--;
        if (parentheses == 0 && _strnicmp(cursor, " ELSE ", 6) == 0) {
            elseWord = cursor;
            break;
        }
    }
    if (elseWord) {
        size_t length = (size_t)(elseWord - tail);
        memcpy(trueCommand, tail, length);
        trueCommand[length] = '\0';
        snprintf(falseCommand, sizeof(falseCommand), "%s", elseWord + 6);
    } else snprintf(trueCommand, sizeof(trueCommand), "%s", tail);
    char *execute = result ? trueCommand : falseCommand;
    execute = trim(execute);
    if (*execute == '(') {
        char *close = strrchr(execute, ')');
        if (close) *close = '\0';
        execute = trim(execute + 1);
    }
    return *execute ? ctx->ExecuteLine(ctx, execute) : 0;
}

static int applyForModifiers(const char *item, const char *modifiers,
                             char *out, size_t outSize) {
    char full[MAX_PATH] = "";
    GetFullPathNameA(item, sizeof(full), full, NULL);
    char drive[MAX_PATH] = "", directory[MAX_PATH] = "";
    char name[MAX_PATH] = "", extension[MAX_PATH] = "";
    _splitpath_s(full, drive, sizeof(drive), directory, sizeof(directory),
                 name, sizeof(name), extension, sizeof(extension));
    out[0] = '\0';
    bool changed = false;
    for (const char *modifier = modifiers; *modifier; modifier++) {
        const char *value = NULL;
        switch (tolower((unsigned char)*modifier)) {
            case 'f': value = full; break;
            case 'd': value = drive; break;
            case 'p': value = directory; break;
            case 'n': value = name; break;
            case 'x': value = extension; break;
            case 's': value = item; break;
            case 'a': {
                WIN32_FILE_ATTRIBUTE_DATA data;
                if (GetFileAttributesExA(full, GetFileExInfoStandard, &data)) {
                    static char attributes[16];
                    snprintf(attributes, sizeof(attributes), "%s%s%s%s",
                             data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? "d" : "-",
                             data.dwFileAttributes & FILE_ATTRIBUTE_ARCHIVE ? "a" : "-",
                             data.dwFileAttributes & FILE_ATTRIBUTE_READONLY ? "r" : "-",
                             data.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN ? "h" : "-");
                    value = attributes;
                } else value = "";
                break;
            }
            case 't': {
                WIN32_FILE_ATTRIBUTE_DATA data;
                static char modified[32];
                modified[0] = '\0';
                if (GetFileAttributesExA(full, GetFileExInfoStandard, &data)) {
                    FILETIME local;
                    SYSTEMTIME time;
                    FileTimeToLocalFileTime(&data.ftLastWriteTime, &local);
                    FileTimeToSystemTime(&local, &time);
                    snprintf(modified, sizeof(modified), "%02u/%02u/%04u %02u:%02u %s",
                             time.wMonth, time.wDay, time.wYear,
                             time.wHour % 12 ? time.wHour % 12 : 12, time.wMinute,
                             time.wHour >= 12 ? "PM" : "AM");
                }
                value = modified;
                break;
            }
            case 'z': {
                WIN32_FILE_ATTRIBUTE_DATA data;
                static char size[32];
                size[0] = '\0';
                if (GetFileAttributesExA(full, GetFileExInfoStandard, &data)) {
                    ULONGLONG bytes = ((ULONGLONG)data.nFileSizeHigh << 32) |
                                      data.nFileSizeLow;
                    snprintf(size, sizeof(size), "%llu", (unsigned long long)bytes);
                }
                value = size;
                break;
            }
            default: continue;
        }

        appendText(out, outSize, value);
        changed = true;
    }
    if (!changed) snprintf(out, outSize, "%s", item);
    return 0;
}

static void executeForItem(ShellContext *ctx, char variable, const char *item, const char *command);

static int forDirectoryRecursiveDepth(ShellContext *ctx, const char *root,
                                      const char *pattern, char variable,
                                      const char *command, bool foldersOnly,
                                      int depth) {
    if (depth > MAX_RECURSION_DEPTH) return 1;
    char search[MAX_PATH];
    makePath(search, sizeof(search), root, pattern);
    WIN32_FIND_DATAA found;
    HANDLE handle = FindFirstFileA(search, &found);
    if (handle != INVALID_HANDLE_VALUE) {
        do {
            if (isDotEntry(found.cFileName)) continue;
            if (foldersOnly && !(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            char full[MAX_PATH];
            makePath(full, sizeof(full), root, found.cFileName);
            executeForItem(ctx, variable, full, command);
        } while (FindNextFileA(handle, &found));
        FindClose(handle);
    }
    makePath(search, sizeof(search), root, "*");
    handle = FindFirstFileA(search, &found);
    if (handle != INVALID_HANDLE_VALUE) {
        do {
            if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
                (found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
                isDotEntry(found.cFileName)) continue;
            char child[MAX_PATH];
            makePath(child, sizeof(child), root, found.cFileName);
            forDirectoryRecursiveDepth(ctx, child, pattern, variable, command,
                                       foldersOnly, depth + 1);
        } while (FindNextFileA(handle, &found));
        FindClose(handle);
    }
    return 0;
}

static int forDirectoryRecursive(ShellContext *ctx, const char *root,
                                 const char *pattern, char variable,
                                 const char *command, bool foldersOnly) {
    return forDirectoryRecursiveDepth(ctx, root, pattern, variable, command,
                                      foldersOnly, 0);
}

static void executeForItem(ShellContext *ctx, char variable, const char *item, const char *command) {
    char expanded[MAX_INPUT_BUFFER] = {0};
    for (const char *p = command; *p; p++) {
        if (p[0] == '%' && ((p[1] == variable) ||
                            (p[1] == '%' && p[2] == variable) ||
                            p[1] == '~')) {
            const char *cursor = p + 1;
            if (*cursor == '%') cursor++;
            if (*cursor == '~') cursor++;
            char modifiers[32] = "";
            while (*cursor && isalpha((unsigned char)*cursor) && *cursor != variable)
                strncat_s(modifiers, sizeof(modifiers), cursor++, 1);
            if (*cursor != variable) {
                char one[2] = {*p, '\0'};
                appendText(expanded, sizeof(expanded), one);
                continue;
            }
            cursor++;
            char replacement[MAX_PATH] = "";
            applyForModifiers(item, modifiers, replacement, sizeof(replacement));
            appendText(expanded, sizeof(expanded), replacement);
            p = cursor - 1;
        } else {
            char one[2] = {*p, '\0'};
            appendText(expanded, sizeof(expanded), one);
        }
    }
    ctx->ExecuteLine(ctx, expanded);
}

static void executeForTokens(ShellContext *ctx, char variable, char **tokens,
                             int tokenCount, const char *command) {
    char expanded[MAX_INPUT_BUFFER] = "";
    for (const char *p = command; *p; p++) {
        if (p[0] == '%' &&
            ((p[1] == '%' && isalpha((unsigned char)p[2])) ||
             isalpha((unsigned char)p[1]))) {
            const char *cursor = p + 1;
            if (*cursor == '%') cursor++;
            int index = *cursor - variable;
            if (index >= 0 && index < tokenCount) {
                appendText(expanded, sizeof(expanded), tokens[index]);
                p = cursor;
                continue;
            }
        }
        char one[2] = {*p, '\0'};
        appendText(expanded, sizeof(expanded), one);
    }
    ctx->ExecuteLine(ctx, expanded);
}

static int parseForTokenSelection(const char *spec, char **tokens, int available,
                                  const char *line, const char *delimiters,
                                  char **selected) {
    char copy[128];
    snprintf(copy, sizeof(copy), "%s", spec);
    char fields[MAX_INPUT_BUFFER];
    snprintf(fields, sizeof(fields), "%s", line);
    char *context = NULL;
    int count = 0;
    for (char *token = strtok_s(fields, delimiters, &context);
         token && count < available; token = strtok_s(NULL, delimiters, &context))
        tokens[count++] = _strdup(token);
    int output = 0;
    char *partContext = NULL;
    for (char *part = strtok_s(copy, ",", &partContext); part && output < available;
         part = strtok_s(NULL, ",", &partContext)) {
        if (*part == '*' && count) {
            const char *start = line;
            int skip = 0;
            bool quoted = false;
            for (const char *cursor = line; *cursor && skip + 1 < count; cursor++) {
                if (*cursor == '"') quoted = !quoted;
                if (!quoted && strchr(delimiters, *cursor) && (cursor == line ||
                    !strchr(delimiters, cursor[-1]))) skip++;
                start = cursor + 1;
            }
            selected[output++] = _strdup(start);
            break;
        }
        char *dash = strchr(part, '-');
        int first = atoi(part);
        int last = dash ? atoi(dash + 1) : first;
        for (int index = first; index <= last && output < available; index++)
            selected[output++] = _strdup(index > 0 && index <= count
                                         ? tokens[index - 1] : "");
    }
    for (int i = 0; i < count; i++) free(tokens[i]);
    return output;
}

static const char *findMatchingParenthesis(const char *open) {
    bool quoted = false;
    int depth = 0;
    for (const char *cursor = open; *cursor; cursor++) {
        if (*cursor == '^' && cursor[1]) {
            cursor++;
            continue;
        }
        if (*cursor == '"') quoted = !quoted;
        if (quoted) continue;
        if (*cursor == '(') depth++;
        else if (*cursor == ')' && --depth == 0) return cursor;
    }
    return NULL;
}

int CmdFor(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)argv; (void)argc;
    if (commandNeedsHelp(argc, argv)) {
        printf("Runs a specified command for each file in a set of files.\n\n"
               "FOR %%variable IN (set) DO command\nFOR /D %%variable IN (set) DO command\n"
               "FOR /R [[drive:]path] %%variable IN (set) DO command\n"
               "FOR /L %%variable IN (start,step,end) DO command\n"
               "FOR /F [\"options\"] %%variable IN (file-set) DO command\n");
        return 0;
    }
    const char *syntax = raw;
    while (*syntax && !isspace((unsigned char)*syntax)) syntax++;
    while (*syntax == ' ' || *syntax == '\t') syntax++;
    bool folders = false, recursive = false, literalNumbers = false, fileParsing = false;
    char recursiveRoot[MAX_PATH] = ".";
    char forOptions[MAX_INPUT_BUFFER] = "tokens=1 delims= \t eol= skip=0";
    const char *variablePosition = syntax;
    while (*variablePosition == '/') {
        char option = (char)toupper((unsigned char)variablePosition[1]);
        if (option == 'D') folders = true;
        else if (option == 'R') {
            recursive = true;
            const char *rootEnd = variablePosition + 2;
            while (*rootEnd == ' ' || *rootEnd == '\t') rootEnd++;
            if (*rootEnd && *rootEnd != '%') {
                bool quoted = *rootEnd == '"';
                if (quoted) rootEnd++;
                const char *rootFinish = rootEnd;
                while (*rootFinish && (quoted ? *rootFinish != '"' :
                       !isspace((unsigned char)*rootFinish))) rootFinish++;
                size_t rootLength = (size_t)(rootFinish - rootEnd);
                if (rootLength < sizeof(recursiveRoot)) {
                    memcpy(recursiveRoot, rootEnd, rootLength);
                    recursiveRoot[rootLength] = '\0';
                }
                variablePosition = rootFinish + (quoted && *rootFinish == '"' ? 1 : 0);
                while (*variablePosition == ' ' || *variablePosition == '\t') variablePosition++;
                continue;
            }
        }
        else if (option == 'L') literalNumbers = true;
        else if (option == 'F') fileParsing = true;
        if (fileParsing) {
            const char *optionStart = variablePosition + 2;
            while (*optionStart == ' ' || *optionStart == '\t') optionStart++;
            if (*optionStart != '"') goto advance_option;
            const char *optionEnd = strchr(optionStart + 1, '"');
            if (optionEnd) {
                size_t optionLength = (size_t)(optionEnd - (optionStart + 1));
                if (optionLength < sizeof(forOptions)) {
                    memcpy(forOptions, optionStart + 1, optionLength);
                    forOptions[optionLength] = '\0';
                }
                variablePosition = optionEnd + 1;
                while (*variablePosition == ' ' || *variablePosition == '\t') variablePosition++;
                continue;
            }
        }
advance_option:
        variablePosition += 2;
        while (*variablePosition == ' ' || *variablePosition == '\t') variablePosition++;
    }
    variablePosition = strchr(variablePosition, '%');
    if (!variablePosition || !variablePosition[1]) return printSyntaxError("FOR");
    char variable = variablePosition[1];
    const char *open = strchr(variablePosition + 2, '(');
    const char *close = open ? findMatchingParenthesis(open) : NULL;
    const char *doWord = close ? close + 1 : NULL;
    if (!open || !close || !doWord) return printSyntaxError("FOR");
    while (*doWord && isspace((unsigned char)*doWord)) doWord++;
    if (_strnicmp(doWord, "DO", 2) != 0) return printSyntaxError("FOR");
    doWord += 2;
    while (*doWord == ' ' || *doWord == '\t') doWord++;
    char set[MAX_INPUT_BUFFER];
    size_t setLength = (size_t)(close - open - 1);
    memcpy(set, open + 1, setLength);
    set[setLength] = '\0';
    if (literalNumbers) {
        int start = 0, step = 0, end = 0;
        if (sscanf_s(set, " %d , %d , %d", &start, &step, &end) != 3 || step == 0)
            return printSyntaxError("FOR");
        for (int value = start; step > 0 ? value <= end : value >= end; value += step) {
            char item[64];
            snprintf(item, sizeof(item), "%d", value);
            executeForItem(ctx, variable, item, doWord);
            if (ctx->batch && ctx->batch->jumped) break;
        }
        return 0;
    }
    if (fileParsing) {
        char *source = trim(set);
        bool useBackq = StrStrIA(forOptions, "usebackq") != NULL;
        int skip = 0;
        char delimiters[128] = " \t";
        char eol = ';';
        char *tokensOption = StrStrIA(forOptions, "tokens=");
        char *delimsOption = StrStrIA(forOptions, "delims=");
        char *eolOption = StrStrIA(forOptions, "eol=");
        char *skipOption = StrStrIA(forOptions, "skip=");
        char tokenRange[64] = "1";
        if (tokensOption) sscanf_s(tokensOption + 7, "%63[^ ]", tokenRange, (unsigned)sizeof(tokenRange));
        if (delimsOption) sscanf_s(delimsOption + 7, "%127[^ ]", delimiters, (unsigned)sizeof(delimiters));
        if (eolOption) eol = eolOption[4];
        if (skipOption) skip = atoi(skipOption + 5);
        FILE *file = stdin;
        bool quotedInput = source[0] == '"' && source[strlen(source) - 1] == '"';
        bool quotedLiteral = quotedInput && !useBackq;
        bool backquotedCommand = useBackq && source[0] == '`' &&
                                  source[strlen(source) - 1] == '`';
        char captured[MAX_PATH] = "";
        if (backquotedCommand) {
            char directory[MAX_PATH];
            GetTempPathA(sizeof(directory), directory);
            GetTempFileNameA(directory, "xff", 0, captured);
            source[strlen(source) - 1] = '\0';
            source++;
            char redirected[MAX_INPUT_BUFFER];
            snprintf(redirected, sizeof(redirected), "%s >\"%s\"", source, captured);
            ctx->ExecuteLine(ctx, redirected);
            if (fopen_s(&file, captured, "r") != 0) return 1;
        }
        bool opened = !backquotedCommand && _stricmp(source, "\"\"") != 0 &&
                      !quotedLiteral;
        if (opened && fopen_s(&file, useBackq ? stripQuotes(source) : source, "r") != 0)
            return 1;
        bool commandString = useBackq && !quotedInput &&
                             source[0] == '`' && source[strlen(source) - 1] == '`';
        if (commandString && !backquotedCommand) {
            fprintf(stderr, "The syntax of the command is incorrect.\n");
            return 1;
        }
        if (quotedLiteral) {
            source[strlen(source) - 1] = '\0';
            source++;
            char line[MAX_INPUT_BUFFER];
            snprintf(line, sizeof(line), "%s", source);
            char *context = NULL;
            (void)context;
            char *tokens[MAX_ARGS] = {0}, *selected[MAX_ARGS] = {0};
            int selectedCount = parseForTokenSelection(tokenRange, tokens, MAX_ARGS,
                                                        line, delimiters, selected);
            executeForTokens(ctx, variable, selected, selectedCount, doWord);
            for (int i = 0; i < selectedCount; i++) free(selected[i]);
            return 0;
        }
        char line[MAX_INPUT_BUFFER];
        int lineNumber = 0;
        while (fgets(line, sizeof(line), file)) {
            line[strcspn(line, "\r\n")] = '\0';
            if (lineNumber++ < skip || line[0] == eol) continue;
            char *tokens[MAX_ARGS] = {0}, *selected[MAX_ARGS] = {0};
            int selectedCount = parseForTokenSelection(tokenRange, tokens, MAX_ARGS,
                                                        line, delimiters, selected);
            if (selectedCount) executeForTokens(ctx, variable, selected,
                                                selectedCount, doWord);
            for (int i = 0; i < selectedCount; i++) free(selected[i]);
            if (ctx->batch && ctx->batch->jumped) break;
        }
        if (file != stdin) fclose(file);
        if (captured[0]) DeleteFileA(captured);
        return 0;
    }
    char *token = _strdup(trim(set));
    char *context = NULL;
    for (char *item = strtok_s(token, " ,\t", &context); item;
         item = strtok_s(NULL, " ,\t", &context)) {
        if (folders && !strchr(item, '*') && !strchr(item, '?') &&
            GetFileAttributesA(item) == INVALID_FILE_ATTRIBUTES) {
            executeForItem(ctx, variable, item, doWord);
        } else if (strchr(item, '*') || strchr(item, '?') || folders || recursive) {
            if (recursive) {
                forDirectoryRecursive(ctx, recursiveRoot, item, variable, doWord, folders);
                continue;
            }
            const char *roots[] = {recursiveRoot};
            for (size_t rootIndex = 0; rootIndex < 1; rootIndex++) {
                char pattern[MAX_PATH];
                makePath(pattern, sizeof(pattern), roots[rootIndex], item);
                WIN32_FIND_DATAA found;
                HANDLE search = FindFirstFileA(pattern, &found);
                if (search != INVALID_HANDLE_VALUE) {
                    do {
                        if (isDotEntry(found.cFileName)) continue;
                        if (folders && !(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
                        if (!folders &&
                            (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                            continue;
                        char full[MAX_PATH];
                        makePath(full, sizeof(full), roots[rootIndex], found.cFileName);
                        executeForItem(ctx, variable, full, doWord);
                        if (ctx->batch && ctx->batch->jumped) break;
                    } while (FindNextFileA(search, &found));
                    FindClose(search);
                }
            }
        } else executeForItem(ctx, variable, item, doWord);
        if (ctx->batch && ctx->batch->jumped) break;
    }
    free(token);
    return 0;
}

int CmdStart(ShellContext *ctx, int argc, char **argv, const char *raw) {
    if (commandNeedsHelp(argc, argv)) {
        printf("Starts a separate window to run a specified program or command.\n\n"
               "START [\"title\"] [/D path] [/I] [/MIN] [/MAX] [/SEPARATE | /SHARED]\n"
               "      [/LOW | /NORMAL | /HIGH | /REALTIME | /ABOVENORMAL | /BELOWNORMAL]\n"
               "      [/NODE] [/AFFINITY n] [/WAIT] [/B] [command/program] [parameters]\n");
        return 0;
    }
    const char *directory = NULL;
    const char *command = NULL;
    int commandStart = -1;
    DWORD flags = CREATE_UNICODE_ENVIRONMENT;
    WORD show = SW_SHOWNORMAL;
    bool wait = false;
    DWORD_PTR affinity = 0;
    const char *rawAfterCommand = raw;
    while (*rawAfterCommand && !isspace((unsigned char)*rawAfterCommand)) rawAfterCommand++;
    while (*rawAfterCommand == ' ' || *rawAfterCommand == '\t') rawAfterCommand++;
    bool firstIsTitle = *rawAfterCommand == '"';
    for (int i = 1; i < argc; i++) {
        if (i == 1 && firstIsTitle) continue;
        if (_stricmp(argv[i], "/WAIT") == 0) wait = true;
        else if (_stricmp(argv[i], "/MIN") == 0) show = SW_SHOWMINIMIZED;
        else if (_stricmp(argv[i], "/MAX") == 0) show = SW_SHOWMAXIMIZED;
        else if (_stricmp(argv[i], "/B") == 0) flags |= CREATE_NO_WINDOW;
        else if (_stricmp(argv[i], "/SEPARATE") == 0) flags |= CREATE_NEW_CONSOLE;
        else if (_stricmp(argv[i], "/D") == 0 && i + 1 < argc) directory = argv[++i];
        else if (_stricmp(argv[i], "/LOW") == 0) flags |= IDLE_PRIORITY_CLASS;
        else if (_stricmp(argv[i], "/NORMAL") == 0) flags |= NORMAL_PRIORITY_CLASS;
        else if (_stricmp(argv[i], "/HIGH") == 0) flags |= HIGH_PRIORITY_CLASS;
        else if (_stricmp(argv[i], "/REALTIME") == 0) flags |= REALTIME_PRIORITY_CLASS;
        else if (_stricmp(argv[i], "/ABOVENORMAL") == 0) flags |= ABOVE_NORMAL_PRIORITY_CLASS;
        else if (_stricmp(argv[i], "/BELOWNORMAL") == 0) flags |= BELOW_NORMAL_PRIORITY_CLASS;
        else if (_stricmp(argv[i], "/AFFINITY") == 0 && i + 1 < argc)
            affinity = (DWORD_PTR)strtoull(argv[++i], NULL, 16);
        else if (_stricmp(argv[i], "/I") == 0 || _stricmp(argv[i], "/NODE") == 0 ||
                 _stricmp(argv[i], "/SHARED") == 0) continue;
        else if (!command) {
            command = argv[i];
            commandStart = i;
        }
    }
    if (!command) return printSyntaxError("START");
    char commandLine[MAX_INPUT_BUFFER];
    bool internal = false;
    for (Command *entry = g_Commands; entry->name; entry++)
        if (_stricmp(command, entry->name) == 0) internal = true;
    const char *extension = strrchr(command, '.');
    bool script = extension &&
                  (_stricmp(extension, ".cmd") == 0 || _stricmp(extension, ".bat") == 0);
    char application[MAX_PATH] = "";
    if (internal || script) {
        if (!GetModuleFileNameA(NULL, application, sizeof(application))) return 1;
        char nestedCommand[MAX_INPUT_BUFFER] = "";
        if (!xshBuildWindowsCommandLine(argc, argv, commandStart, nestedCommand,
                                     sizeof(nestedCommand))) return 1;
        char *shellArguments[] = {
            application, (char *)"--cmd", (char *)"/C", nestedCommand, NULL
        };
        if (!xshBuildWindowsCommandLine(4, shellArguments, 0, commandLine,
                                     sizeof(commandLine))) return 1;
    } else {
        if (!resolveCmdExecutable(command, application, sizeof(application)))
            return printWin32Error(NULL, command, ERROR_FILE_NOT_FOUND);
        if (!xshBuildWindowsCommandLine(argc, argv, commandStart, commandLine,
                                     sizeof(commandLine))) return 1;
    }
    STARTUPINFOA startup = {0};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = show;
    PROCESS_INFORMATION process;
    if (!CreateProcessA(application, commandLine, NULL, NULL, FALSE, flags,
                        NULL, directory, &startup, &process))
        return printWin32Error(NULL, command, GetLastError());
    if (affinity) SetProcessAffinityMask(process.hProcess, affinity);
    DWORD exitCode = 0;
    if (wait) {
        WaitForSingleObject(process.hProcess, INFINITE);
        GetExitCodeProcess(process.hProcess, &exitCode);
        ctx->lastExitCode = (int)exitCode;
    }
    CloseHandle(process.hProcess);
    CloseHandle(process.hThread);
    return wait ? (int)exitCode : 0;
}

static bool splitRegistryPath(const char *path, HKEY *root, char *subkey, size_t subkeySize,
                              const char **displayRoot) {
    const char *slash = strchr(path, '\\');
    size_t rootLength = slash ? (size_t)(slash - path) : strlen(path);
    char rootName[32] = {0};
    if (rootLength >= sizeof(rootName)) return false;
    memcpy(rootName, path, rootLength);
    if (_stricmp(rootName, "HKLM") == 0 || _stricmp(rootName, "HKEY_LOCAL_MACHINE") == 0) {
        *root = HKEY_LOCAL_MACHINE; *displayRoot = "HKEY_LOCAL_MACHINE";
    } else if (_stricmp(rootName, "HKCU") == 0 || _stricmp(rootName, "HKEY_CURRENT_USER") == 0) {
        *root = HKEY_CURRENT_USER; *displayRoot = "HKEY_CURRENT_USER";
    } else if (_stricmp(rootName, "HKCR") == 0 || _stricmp(rootName, "HKEY_CLASSES_ROOT") == 0) {
        *root = HKEY_CLASSES_ROOT; *displayRoot = "HKEY_CLASSES_ROOT";
    } else if (_stricmp(rootName, "HKU") == 0 || _stricmp(rootName, "HKEY_USERS") == 0) {
        *root = HKEY_USERS; *displayRoot = "HKEY_USERS";
    } else return false;
    snprintf(subkey, subkeySize, "%s", slash ? slash + 1 : "");
    return true;
}

static void printRegistryData(DWORD type, const BYTE *data, DWORD size) {
    switch (type) {
        case REG_SZ:
        case REG_EXPAND_SZ:
            printf("REG_SZ    %.*s", (int)size, (const char *)data);
            break;
        case REG_DWORD:
            printf("REG_DWORD    0x%08lx",
                   size >= sizeof(DWORD) ? *(const DWORD *)data : 0UL);
            break;
        case REG_QWORD:
            printf("REG_QWORD    0x%llx",
                   size >= sizeof(ULONGLONG)
                       ? (unsigned long long)*(const ULONGLONG *)data : 0ULL);
            break;
        default:
            printf("REG_BINARY    ");
            for (DWORD i = 0; i < size; i++) printf("%02X", (unsigned)data[i]);
            break;
    }
}

static int regQuery(const char *path, const char *valueName) {
    HKEY root, key;
    char subkey[MAX_PATH];
    const char *displayRoot;
    if (!splitRegistryPath(path, &root, subkey, sizeof(subkey), &displayRoot)) return 1;
    LONG status = RegOpenKeyExA(root, subkey, 0, KEY_READ, &key);
    if (status != ERROR_SUCCESS) {
        fprintf(stderr, "ERROR: The system was unable to find the specified registry key or value.\n");
        return 1;
    }
    printf("\n%s\\%s\n", displayRoot, subkey);
    int result = 0;
    if (valueName) {
        BYTE data[MAX_INPUT_BUFFER];
        DWORD type = 0, size = sizeof(data);
        status = RegQueryValueExA(key, valueName, NULL, &type, data, &size);
        if (status == ERROR_SUCCESS) {
            printf("    %s    ", valueName[0] ? valueName : "(Default)");
            printRegistryData(type, data, size);
            printf("\n");
        } else result = 1;
    } else {
        for (DWORD index = 0;; index++) {
            char name[512] = {0};
            DWORD nameLength = sizeof(name), type = 0, size = 0;
            status = RegEnumValueA(key, index, name, &nameLength, NULL, &type, NULL, &size);
            if (status == ERROR_NO_MORE_ITEMS) break;
            BYTE *data = calloc(size ? size : 1, 1);
            nameLength = sizeof(name);
            status = RegEnumValueA(key, index, name, &nameLength, NULL, &type, data, &size);
            if (status == ERROR_SUCCESS) {
                printf("    %s    ", name[0] ? name : "(Default)");
                printRegistryData(type, data, size);
                printf("\n");
            }
            free(data);
        }
    }
    RegCloseKey(key);
    return result;
}

int CmdReg(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv) || argc < 2) {
        printf("REG QUERY KeyName [/v ValueName | /ve] [/s]\n"
               "REG ADD KeyName [/v ValueName | /ve] [/t Type] [/d Data] [/f]\n"
               "REG DELETE KeyName [/v ValueName | /ve | /va] [/f]\n");
        return argc < 2 ? 1 : 0;
    }
    HKEY root;
    char subkey[MAX_PATH];
    const char *displayRoot;
    if (argc < 3 || !splitRegistryPath(argv[2], &root, subkey, sizeof(subkey), &displayRoot)) {
        fprintf(stderr, "ERROR: Invalid key name.\n");
        return 1;
    }
    if (_stricmp(argv[1], "QUERY") == 0) {
        const char *valueName = NULL;
        bool defaultValue = false;
        for (int i = 3; i < argc; i++) {
            if (_stricmp(argv[i], "/v") == 0 && i + 1 < argc) valueName = argv[++i];
            else if (_stricmp(argv[i], "/ve") == 0) defaultValue = true;
        }
        return regQuery(argv[2], defaultValue ? "" : valueName);
    }
    HKEY key;
    LONG status;
    if (_stricmp(argv[1], "ADD") == 0) {
        const char *valueName = "";
        const char *text = "";
        DWORD type = REG_SZ;
        bool force = false;
        for (int i = 3; i < argc; i++) {
            if (_stricmp(argv[i], "/v") == 0 && i + 1 < argc) valueName = argv[++i];
            else if (_stricmp(argv[i], "/ve") == 0) valueName = "";
            else if (_stricmp(argv[i], "/d") == 0 && i + 1 < argc) text = argv[++i];
            else if (_stricmp(argv[i], "/f") == 0) force = true;
            else if (_stricmp(argv[i], "/t") == 0 && i + 1 < argc) {
                const char *typeName = argv[++i];
                if (_stricmp(typeName, "REG_DWORD") == 0) type = REG_DWORD;
                else if (_stricmp(typeName, "REG_QWORD") == 0) type = REG_QWORD;
                else if (_stricmp(typeName, "REG_EXPAND_SZ") == 0) type = REG_EXPAND_SZ;
                else if (_stricmp(typeName, "REG_MULTI_SZ") == 0) type = REG_MULTI_SZ;
                else if (_stricmp(typeName, "REG_BINARY") == 0) type = REG_BINARY;
            }
        }
        status = RegCreateKeyExA(root, subkey, 0, NULL, REG_OPTION_NON_VOLATILE,
                                 KEY_SET_VALUE, NULL, &key, NULL);
        if (status != ERROR_SUCCESS) return 1;
        if (type == REG_DWORD || type == REG_QWORD) {
            char *end = NULL;
            unsigned long long number = strtoull(text, &end, 0);
            if (type == REG_DWORD) {
                DWORD value = (DWORD)number;
                status = RegSetValueExA(key, valueName, 0, type, (const BYTE *)&value, sizeof(value));
            } else {
                status = RegSetValueExA(key, valueName, 0, type,
                                        (const BYTE *)&number, sizeof(number));
            }
        } else status = RegSetValueExA(key, valueName, 0, type,
                                       (const BYTE *)text, (DWORD)strlen(text) + 1);
        RegCloseKey(key);
        (void)force;
        return status == ERROR_SUCCESS ? 0 : 1;
    }
    if (_stricmp(argv[1], "DELETE") == 0) {
        const char *valueName = NULL;
        bool allValues = false, force = false;
        for (int i = 3; i < argc; i++) {
            if (_stricmp(argv[i], "/v") == 0 && i + 1 < argc) valueName = argv[++i];
            else if (_stricmp(argv[i], "/ve") == 0) valueName = "";
            else if (_stricmp(argv[i], "/va") == 0) allValues = true;
            else if (_stricmp(argv[i], "/f") == 0) force = true;
        }
        if (valueName) {
            status = RegOpenKeyExA(root, subkey, 0, KEY_SET_VALUE, &key);
            if (status == ERROR_SUCCESS) {
                status = RegDeleteValueA(key, valueName);
                RegCloseKey(key);
            }
        } else if (allValues) {
            status = RegDeleteTreeA(root, subkey);
        } else status = RegDeleteTreeA(root, subkey);
        (void)force;
        return status == ERROR_SUCCESS ? 0 : 1;
    }
    return printSyntaxError("REG");
}

int CmdDoskey(ShellContext *ctx, int argc, char **argv, const char *raw) {
    if (commandNeedsHelp(argc, argv)) {
        printf("Edits command lines, recalls Windows commands, and creates macros.\n\n"
               "DOSKEY [/REINSTALL] [/HISTORY] [/MACROS] [macroname=[text]]\n");
        return 0;
    }
    if (argc == 1 || (argc == 2 && (_stricmp(argv[1], "/MACROS") == 0 ||
                                    _stricmp(argv[1], "/M") == 0))) {
        LPCH env = GetEnvironmentStringsA();
        if (env) {
            for (LPCH item = env; *item; item += strlen(item) + 1) {
                if (_strnicmp(item, "XSH_DOSKEY_", 11) == 0) {
                    printf("%s\n", item + 11);
                }
            }
            FreeEnvironmentStringsA(env);
        }
        return 0;
    }
    for (int i = 1; i < argc; i++) {
        if (_stricmp(argv[i], "/REINSTALL") == 0) {
            LPCH env = GetEnvironmentStringsA();
            if (env) {
                char keys[MAX_ARGS][256];
                int keyCount = 0;
                for (LPCH item = env; *item && keyCount < MAX_ARGS; item += strlen(item) + 1) {
                    if (_strnicmp(item, "XSH_DOSKEY_", 11) == 0) {
                        char *eq = strchr(item, '=');
                        if (eq) {
                            size_t len = (size_t)(eq - item);
                            if (len < sizeof(keys[0])) {
                                memcpy(keys[keyCount], item, len);
                                keys[keyCount][len] = '\0';
                                keyCount++;
                            }
                        }
                    }
                }
                FreeEnvironmentStringsA(env);
                for (int k = 0; k < keyCount; k++) SetEnvironmentVariableA(keys[k], NULL);
            }
            return 0;
        }
        if (_stricmp(argv[i], "/HISTORY") == 0) {
            for (int h = 0; h < ctx->historyCount; h++) printf("%s\n", ctx->history[h]);
            return 0;
        }
    }
    const char *def = raw;
    while (*def && !isspace((unsigned char)*def)) def++;
    while (*def == ' ' || *def == '\t') def++;
    const char *eq = strchr(def, '=');
    if (!eq || eq == def) return printSyntaxError("DOSKEY");
    char name[256];
    size_t nameLen = (size_t)(eq - def);
    if (nameLen >= sizeof(name)) nameLen = sizeof(name) - 1;
    memcpy(name, def, nameLen);
    name[nameLen] = '\0';
    char *trimmedName = trim(name);
    char envKey[300];
    snprintf(envKey, sizeof(envKey), "XSH_DOSKEY_%s", trimmedName);
    const char *val = eq + 1;
    while (*val == ' ' || *val == '\t') val++;
    SetEnvironmentVariableA(envKey, *val ? val : NULL);
    return 0;
}

extern Command g_Commands[];
extern Command g_PosixCommands[];


Command g_Commands[] = {
    {"assoc", "Displays or modifies file extension associations", "ASSOC [.ext[=[fileType]]]", CmdAssoc},
    {"attrib", "Displays or changes file attributes", "ATTRIB [+R|-R] [+A|-A] ... [path] [/S] [/D]", CmdAttrib},
    {"break", "No operation for compatibility", "BREAK", CmdBreak},
    {"call", "Calls a batch program or subroutine", "CALL [path] [arguments]", CmdCall},
    {"cd", "Displays or changes the current directory", "CD [/D] [path]", CmdCd},
    {"chdir", "Displays or changes the current directory", "CHDIR [/D] [path]", CmdCd},
    {"choice", "Prompts for a choice", "CHOICE [/C choices] [/N] [/CS] [/T n /D c] [/M text]", CmdChoice},
    {"cls", "Clears the screen", "CLS", CmdCls},
    {"color", "Sets console colors", "COLOR [attr]", CmdColor},
    {"copy", "Copies files", "COPY [/D] [/V] [/N] [/Y|-Y] [/Z] [/A|/B] source destination", CmdCopy},
    {"comp", "Compares files", "COMP file1 file2 [/A] [/C] [/D] [/L] [/N=n]", CmdComp},
    {"date", "Displays or sets the date", "DATE [/T | date]", CmdDate},
    {"del", "Deletes files", "DEL [/P] [/F] [/S] [/Q] [/A] names", CmdDelete},
    {"dir", "Displays directory contents", "DIR [path] [qualifiers]", CmdDir},
    {"doskey", "Creates and manages command macros", "DOSKEY [/REINSTALL] [/HISTORY] [/MACROS] [macroname=[text]]", CmdDoskey},
    {"echo", "Displays messages or toggles echo", "ECHO [ON|OFF|message]", CmdEcho},
    {"endlocal", "Ends environment localization", "ENDLOCAL", CmdEndlocal},
    {"erase", "Deletes files", "ERASE [/P] [/F] [/S] [/Q] [/A] names", CmdDelete},
    {"exit", "Terminates the shell or batch file", "EXIT [/B] [code]", CmdExit},
    {"fc", "Compares files", "FC [/B] [/C] [/N] file1 file2", CmdFc},
    {"find", "Searches for text in files", "FIND [/V] [/C] [/N] [/I] \"string\" [files ...]", CmdFind},
    {"findstr", "Searches for strings in files", "FINDSTR [options] strings [files ...]", CmdFindstr},
    {"for", "Runs a command for each item", "FOR %variable IN (set) DO command", CmdFor},
    {"ftype", "Displays or modifies file types", "FTYPE [type=[command]]", CmdFtype},
    {"goto", "Directs batch execution to a label", "GOTO label", CmdGoto},
    {"help", "Displays command help", "HELP [command]", CmdHelp},
    {"if", "Performs conditional processing", "IF [not] condition command [ELSE command]", CmdIf},
    {"label", "Creates, changes, or deletes a volume label", "LABEL [drive:][label]", CmdLabel},
    {"md", "Creates a directory", "MD [drive:]path", CmdMkdir},
    {"mkdir", "Creates a directory", "MKDIR [drive:]path", CmdMkdir},
    {"mklink", "Creates a symbolic link", "MKLINK [[/D]|[/H]|[/J]] link target", CmdMklink},
    {"move", "Moves files and directories", "MOVE [/Y|-Y] source destination", CmdMove},
    {"more", "Displays output one screen at a time", "MORE [/C] [/P] [/S] [/Tn] [files ...]", CmdMore},
    {"path", "Displays or sets executable search path", "PATH [[drive:]path[;...]]", CmdPath},
    {"pause", "Pauses batch processing", "PAUSE", CmdPause},
    {"popd", "Restores the previous directory", "POPD", CmdPopd},
    {"prompt", "Changes the command prompt", "PROMPT [text]", CmdPrompt},
    {"pushd", "Stores a directory and changes to a path", "PUSHD [path|..]", CmdPushd},
    {"rd", "Removes a directory", "RD [/S] [/Q] path", CmdRmdir},
    {"reg", "CrossShell registry extension", "REG QUERY|ADD|DELETE ...", CmdReg},
    {"rem", "Records a comment", "REM comment", CmdRem},
    {"ren", "Renames a file or directory", "REN source target", CmdRename},
    {"rename", "Renames a file or directory", "RENAME source target", CmdRename},
    {"rmdir", "Removes a directory", "RMDIR [/S] [/Q] path", CmdRmdir},
    {"set", "Displays or modifies environment variables", "SET [name=[string]]", CmdSet},
    {"setlocal", "Localizes environment changes", "SETLOCAL [options]", CmdSetlocal},
    {"shift", "Shifts batch parameters", "SHIFT [/n]", CmdShift},
    {"sort", "Sorts input", "SORT [/R] [/+n] [filename]", CmdSort},
    {"start", "Starts a program or command", "START [options] command", CmdStart},
    {"subst", "Associates a path with a drive letter", "SUBST [drive: [path] | drive: /D]", CmdSubst},
    {"taskkill", "Terminates running processes", "TASKKILL /PID pid | /IM image [/F] [/T] [/FI filter]", CmdTaskkill},
    {"tasklist", "Displays running processes", "TASKLIST [/SVC | /M | /V] [/FI filter] [/FO format] [/NH]", CmdTasklist},
    {"time", "Displays or sets the time", "TIME [/T | time]", CmdTime},
    {"title", "Sets the console title", "TITLE [string]", CmdTitle},
    {"type", "Displays text files", "TYPE filename", CmdType},
    {"tree", "Displays a directory tree", "TREE [drive:][path] [/F] [/A]", CmdTree},
    {"xcopy", "Copies files and directory trees", "XCOPY source [destination] [qualifiers]", CmdXcopy},
    {"robocopy", "Copies directory trees robustly", "ROBOCOPY source destination [files] [qualifiers]", CmdRobocopy},
    {"ver", "Displays the version", "VER", CmdVer},
    {"verify", "Enables or disables write verification", "VERIFY [ON|OFF]", CmdVerify},
    {"vol", "Displays a volume label and serial number", "VOL [drive:]", CmdVol},
    {"where", "Locates files matching a pattern", "WHERE [/R dir] [/Q] [/F] [/T] pattern ...", CmdWhere},
    {NULL, NULL, NULL, NULL}
};


int CmdHelp(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Provides Help information for CrossShell commands.\n\nHELP [command]\n");
        return 0;
    }
    if (argc > 1) {
        for (Command *command = g_Commands; command->name; command++) {
            if (_stricmp(command->name, argv[1]) == 0) {
                char probe[MAX_INPUT_BUFFER];
                char helpArg[] = "/?";
                char *args[] = {(char *)command->name, helpArg, NULL};
                snprintf(probe, sizeof(probe), "%s /?", command->name);
                return command->execute(ctx, 2, args, probe);
            }
        }
        printf("This command is not supported by the help utility.\n");
        return 1;
    }
    printf("CrossShell %s native command interpreter. These commands are implemented directly.\n\n",
           CROSSSHELL_VERSION);
    for (Command *command = g_Commands; command->name; command++) {
        char uppercase[32];
        snprintf(uppercase, sizeof(uppercase), "%s", command->name);
        _strupr_s(uppercase, sizeof(uppercase));
        printf("%-10s %s\n", uppercase, command->description);
    }
    printf("\nFor more information on a specific command, type HELP command-name or command-name /?.\n");
    return 0;
}

