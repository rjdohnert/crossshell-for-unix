#include "xsh_internal.h"
#include "xsh_posix.h"
#include "xsh_expansion.h"
#include "xsh_process.h"
#include <conio.h>
#include <ctype.h>
#include <direct.h>
#include <fcntl.h>
#include <io.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

int PosixTrue(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)argc; (void)argv; (void)raw;
    return 0;
}

int PosixFalse(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)argc; (void)argv; (void)raw;
    return 1;
}

int PosixColon(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)argc; (void)argv; (void)raw;
    return 0;
}

int PosixExit(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    int code = argc > 1 ? atoi(argv[1]) : ctx->lastExitCode;
    ctx->running = false;
    return code & 255;
}

int PosixPwd(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    bool physical = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-P") == 0) physical = true;
        else if (strcmp(argv[i], "-L") != 0) return 2;
    }
    char path[MAX_PATH];
    if (physical) {
        GetCurrentDirectoryA(sizeof(path), path);
        toPosixPath(ctx, path, path, sizeof(path));
    } else toPosixPath(ctx, ctx->currentDirectory, path, sizeof(path));
    printf("%s\n", path);
    return 0;
}

int PosixCd(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    bool printPath = false;
    const char *argument = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-L") == 0 || strcmp(argv[i], "-P") == 0 || strcmp(argv[i], "-e") == 0)
            continue;
        if (strcmp(argv[i], "--") == 0 && i + 1 < argc) argument = argv[++i];
        else if (argv[i][0] == '-') return 2;
        else argument = argv[i];
    }
    char old[MAX_PATH];
    toPosixPath(ctx, ctx->currentDirectory, old, sizeof(old));
    char target[MAX_PATH];
    if (!argument) {
        char home[MAX_PATH] = "";
        if (!getEnvironmentValue("HOME", home, sizeof(home)) || !home[0])
            snprintf(home, sizeof(home), "%s", ctx->homePath);
        toWindowsPath(ctx, "/", target, sizeof(target));
        if (!_stricmp(home, ctx->homePath) && argument == NULL) argument = "/";
    } else if (strcmp(argument, "-") == 0) {
        char previous[MAX_PATH] = "";
        getEnvironmentValue("OLDPWD", previous, sizeof(previous));
        argument = previous[0] ? previous : "/";
        printPath = true;
    }
    if (argument) toWindowsPath(ctx, argument, target, sizeof(target));
    else snprintf(target, sizeof(target), "%s", ctx->currentDirectory);
    if (!SetCurrentDirectoryA(target)) {
        fprintf(stderr, "cd: %s: No such file or directory\n", argument ? argument : target);
        return 1;
    }
    setPosixVar(ctx, "OLDPWD", old, 1);
    updateCurrentDirectory(ctx);
    char posix[MAX_PATH];
    toPosixPath(ctx, ctx->currentDirectory, posix, sizeof(posix));
    setPosixVar(ctx, "PWD", posix, 1);
    if (printPath) printf("%s\n", posix);
    return 0;
}

int PosixEcho(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    bool newline = true;
    bool escapes = false;
    int start = 1;
    for (; start < argc && argv[start][0] == '-'; start++) {
        bool recognized = true;
        for (char *p = argv[start] + 1; *p; p++) {
            if (*p == 'n') newline = false;
            else if (*p == 'e') escapes = true;
            else if (*p != 'E') recognized = false;
        }
        if (!recognized) break;
    }
    for (int i = start; i < argc; i++) {
        if (i > start) putchar(' ');
        for (const char *p = argv[i]; *p; p++) {
            if (escapes && *p == '\\' && p[1]) {
                p++;
                switch (*p) {
                    case 'a': putchar('\a'); break;
                    case 'b': putchar('\b'); break;
                    case 'c': return 0;
                    case 'f': putchar('\f'); break;
                    case 'n': putchar('\n'); break;
                    case 'r': putchar('\r'); break;
                    case 't': putchar('\t'); break;
                    case 'v': putchar('\v'); break;
                    case '\\': putchar('\\'); break;
                    default: putchar('\\'); putchar(*p); break;
                }
            } else putchar(*p);
        }
    }
    if (newline) putchar('\n');
    return 0;
}

static void writePrintfString(const char *text);

int PosixPrint(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    int start = 1;
    bool newline = true, rawString = false, suppress = false;
    int fd = -1;
    const char *variable = NULL;
    const char *format = NULL;
    for (; start < argc && argv[start][0] == '-'; start++) {
        if (strcmp(argv[start], "-n") == 0) newline = false;
        else if (strcmp(argv[start], "-f") == 0 && start + 1 < argc) format = argv[++start];
        else if (strcmp(argv[start], "-r") == 0) rawString = true;
        else if (strcmp(argv[start], "-R") == 0) rawString = true;
        else if (strcmp(argv[start], "-s") == 0) suppress = true;
        else if (strcmp(argv[start], "-v") == 0 && start + 1 < argc) variable = argv[++start];
        else if (strcmp(argv[start], "-p") == 0) fd = 1;
        else if (strncmp(argv[start], "-u", 2) == 0) {
            fd = atoi(argv[start] + 2);
            if (fd == 0 && argv[start][2]) return 2;
        } else if (strcmp(argv[start], "--") == 0) {
            start++;
            break;
        } else return 2;
    }
    if (format) {
        char *printfArguments[MAX_ARGS];
        printfArguments[0] = (char *)"printf";
        printfArguments[1] = (char *)format;
        int argumentCount = 2;
        for (int i = start; i < argc; i++) printfArguments[argumentCount++] = argv[i];
        printfArguments[argumentCount] = NULL;
        return PosixPrintf(ctx, argumentCount, printfArguments, raw);
    }
    int saved = -1;
    FILE *captureFile = NULL;
    if (variable) {
        if (tmpfile_s(&captureFile) != 0) return 1;
        fflush(stdout);
        saved = _dup(_fileno(stdout));
        _dup2(_fileno(captureFile), _fileno(stdout));
    }
    else if (fd > 1) {
        fflush(stdout);
        saved = _dup(_fileno(stdout));
        _dup2(fd, _fileno(stdout));
    }
    for (int i = start; i < argc; i++) {
        if (i > start) putchar(' ');
        if (!rawString) writePrintfString(argv[i]);
        else fputs(argv[i], stdout);
    }
    if (newline) putchar('\n');
    if (variable) {
        char captured[MAX_INPUT_BUFFER] = "";
        fflush(stdout);
        _dup2(saved, _fileno(stdout));
        _close(saved);
        saved = -1;
        rewind(captureFile);
        size_t length = fread(captured, 1, sizeof(captured) - 1, captureFile);
        captured[length] = '\0';
        if (newline && length && captured[length - 1] == '\n') captured[length - 1] = '\0';
        fclose(captureFile);
        SetEnvironmentVariableA(variable, captured);
    }
    if (suppress) appendHistory(ctx, "");
    if (saved >= 0) {
        fflush(stdout);
        _dup2(saved, _fileno(stdout));
        _close(saved);
    }
    return 0;
}

static void writePrintfString(const char *text) {
    for (const char *p = text; *p; p++) {
        if (*p == '\\' && p[1]) {
            p++;
            switch (*p) {
                case 'a': putchar('\a'); break;
                case 'b': putchar('\b'); break;
                case 'c': return;
                case 'f': putchar('\f'); break;
                case 'n': putchar('\n'); break;
                case 'r': putchar('\r'); break;
                case 't': putchar('\t'); break;
                case 'v': putchar('\v'); break;
                case '\\': putchar('\\'); break;
                case '0': putchar((char)strtol(p, (char **)&p, 8)); break;
                default: putchar(*p); break;
            }
        } else putchar(*p);
    }
}

static void abortPrintfCapture(FILE *destination, int savedOutput) {
    fflush(stdout);
    if (savedOutput >= 0) {
        _dup2(savedOutput, _fileno(stdout));
        _close(savedOutput);
    }
    if (destination) fclose(destination);
}

int PosixPrintf(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    bool assignVariable = false;
    const char *variable = NULL;
    int start = 1;
    if (start < argc && strcmp(argv[start], "-v") == 0 && start + 1 < argc) {
        assignVariable = true;
        variable = argv[++start];
        start++;
    }
    if (argc <= start) return 2;
    FILE *destination = NULL;
    int savedOutput = -1;
    if (assignVariable) {
        if (tmpfile_s(&destination) != 0 || !destination) return 1;
        fflush(stdout);
        savedOutput = _dup(_fileno(stdout));
        _dup2(_fileno(destination), _fileno(stdout));
    }
    const char *format = argv[start++];
    int argumentIndex = start;
    do {
        for (const char *p = format; *p; p++) {
            if (*p != '%') {
                if (*p == '\\' && p[1]) {
                    char escape[3] = {'\\', p[1], '\0'};
                    writePrintfString(escape);
                    p++;
                } else putchar(*p);
                continue;
            }
            if (p[1] == '%') {
                putchar('%');
                p++;
                continue;
            }
            char specifier[64];
            size_t length = 1;
            specifier[0] = '%';
            while (p[length] && strchr("0123456789-+ #.'hlL", p[length])) {
                if (length + 2 >= sizeof(specifier)) {
                    fprintf(stderr, "printf: format specifier too long\n");
                    abortPrintfCapture(destination, savedOutput);
                    return 1;
                }
                specifier[length] = p[length];
                length++;
            }
            char conversion = p[length];
            if (!conversion || !strchr("scdiuoxXfeEgGbq%", conversion)) {
                fprintf(stderr, "printf: invalid format character\n");
                abortPrintfCapture(destination, savedOutput);
                return 1;
            }
            specifier[length++] = conversion;
            specifier[length] = '\0';
            bool lengthModifier = false;
            for (size_t modifier = 1; modifier + 1 < length; modifier++)
                if (strchr("hlL", specifier[modifier])) lengthModifier = true;
            if (lengthModifier && (conversion == 's' || conversion == 'c')) {
                fprintf(stderr, "printf: incompatible length modifier\n");
                abortPrintfCapture(destination, savedOutput);
                return 1;
            }
            char normalized[64] = "";
            size_t normalizedLength = 0;
            normalized[normalizedLength++] = '%';
            for (size_t modifier = 1; modifier + 1 < length; modifier++) {
                if (!strchr("hlL", specifier[modifier]))
                    normalized[normalizedLength++] = specifier[modifier];
            }
            if (strchr("diuoxX", conversion)) {
                normalized[normalizedLength++] = 'l';
                normalized[normalizedLength++] = 'l';
            }
            normalized[normalizedLength++] = conversion;
            normalized[normalizedLength] = '\0';
            const char *argument = argumentIndex < argc ? argv[argumentIndex++] : "";
            if (conversion == 's') printf(normalized, argument);
            else if (conversion == 'c') printf(normalized,
                                               argument[0] ? argument[0] : '\0');
            else if (conversion == 'd' && argument[0] == '\'')
                printf(normalized, argument[1]
                       ? (long long)(unsigned char)argument[1] : 0LL);
            else if (conversion == 'q') {
                putchar('\'');
                for (const char *q = argument; *q; q++) {
                    if (*q == '\'') printf("'\\''");
                    else putchar(*q);
                }
                putchar('\'');
            }
            else if (conversion == 'd' || conversion == 'i')
                printf(normalized, strtoll(argument, NULL, 0));
            else if (conversion == 'u')
                printf(normalized, strtoull(argument, NULL, 0));
            else if (conversion == 'o' || conversion == 'x' || conversion == 'X')
                printf(normalized, strtoull(argument, NULL, 0));
            else if (conversion == 'f' || conversion == 'e' || conversion == 'E' ||
                     conversion == 'g' || conversion == 'G')
                printf(normalized, strtod(argument, NULL));
            else if (conversion == 'b') writePrintfString(argument);
            p += length - 1;
        }
    } while (argumentIndex < argc);
    if (destination) {
        fflush(stdout);
        _dup2(savedOutput, _fileno(stdout));
        _close(savedOutput);
        rewind(destination);
        char captured[MAX_ENV_VALUE] = "";
        size_t length = fread(captured, 1, sizeof(captured) - 1, destination);
        captured[length] = '\0';
        fclose(destination);
        SetEnvironmentVariableA(variable, captured);
    }
    return 0;
}


static bool checkNtfsAccess(const char *path, DWORD desiredAccess) {
    DWORD needed = 0;
    GetFileSecurityA(path,
                     OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION |
                     DACL_SECURITY_INFORMATION,
                     NULL, 0, &needed);
    if (needed == 0 || GetLastError() != ERROR_INSUFFICIENT_BUFFER) return true;
    PSECURITY_DESCRIPTOR sd = malloc(needed);
    if (!sd) return true;
    bool allowed = true;
    if (GetFileSecurityA(path,
                         OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION |
                         DACL_SECURITY_INFORMATION,
                         sd, needed, &needed)) {
        HANDLE procToken = NULL;
        HANDLE impToken = NULL;
        if (OpenProcessToken(GetCurrentProcess(),
                             TOKEN_IMPERSONATE | TOKEN_QUERY | TOKEN_DUPLICATE |
                             STANDARD_RIGHTS_READ,
                             &procToken)) {
            if (DuplicateToken(procToken, SecurityImpersonation, &impToken)) {
                GENERIC_MAPPING mapping = {
                    FILE_GENERIC_READ, FILE_GENERIC_WRITE,
                    FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS
                };
                PRIVILEGE_SET privSet = {0};
                DWORD privLen = sizeof(privSet);
                DWORD grantedAccess = 0;
                BOOL accessStatus = FALSE;
                MapGenericMask(&desiredAccess, &mapping);
                if (AccessCheck(sd, impToken, desiredAccess, &mapping,
                                &privSet, &privLen, &grantedAccess,
                                &accessStatus)) {
                    allowed = accessStatus != FALSE;
                }
                CloseHandle(impToken);
            }
            CloseHandle(procToken);
        }
    }
    free(sd);
    return allowed;
}

static int evalTestAtom(ShellContext *ctx, int argc, char **argv) {
    if (argc <= 0) return 1;
    if (argc >= 1 && (strcmp(argv[0], "-v") == 0 || strcmp(argv[0], "-R") == 0)) {
        if (argc < 2) return 2;
        char value[MAX_ENV_VALUE] = "";
        return getEnvironmentValue(argv[1], value, sizeof(value)) ? 0 : 1;
    }
    if (argc == 1) return argv[0][0] ? 0 : 1;
    const char *left = NULL, *operator = NULL, *right = NULL;
    if (argc == 3) {
        left = argv[0]; operator = argv[1]; right = argv[2];
    } else if (argc == 2) {
        operator = argv[0]; right = argv[1];
    } else {
        return 2;
    }
    bool result = false;
    if (left && strcmp(operator, "=") == 0) result = strcmp(left, right) == 0;
    else if (left && strcmp(operator, "==") == 0) result = strcmp(left, right) == 0;
    else if (left && strcmp(operator, "!=") == 0) result = strcmp(left, right) != 0;
    else if (left && strcmp(operator, "-eq") == 0) result = strtoll(left, NULL, 0) == strtoll(right, NULL, 0);
    else if (left && strcmp(operator, "-ne") == 0) result = strtoll(left, NULL, 0) != strtoll(right, NULL, 0);
    else if (left && strcmp(operator, "-lt") == 0) result = strtoll(left, NULL, 0) < strtoll(right, NULL, 0);
    else if (left && strcmp(operator, "-le") == 0) result = strtoll(left, NULL, 0) <= strtoll(right, NULL, 0);
    else if (left && strcmp(operator, "-gt") == 0) result = strtoll(left, NULL, 0) > strtoll(right, NULL, 0);
    else if (left && strcmp(operator, "-ge") == 0) result = strtoll(left, NULL, 0) >= strtoll(right, NULL, 0);
    else if (!left && right) {
        char path[MAX_PATH];
        toWindowsPath(ctx, right, path, sizeof(path));
        DWORD attributes = GetFileAttributesA(path);
        if (strcmp(operator, "-e") == 0 || strcmp(operator, "-a") == 0)
            result = attributes != INVALID_FILE_ATTRIBUTES;
        else if (strcmp(operator, "-d") == 0)
            result = attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
        else if (strcmp(operator, "-f") == 0)
            result = attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
        else if (strcmp(operator, "-r") == 0) {
            if (attributes == INVALID_FILE_ATTRIBUTES) result = false;
            else if (!checkNtfsAccess(path, FILE_GENERIC_READ)) result = false;
            else {
                HANDLE h = CreateFileA(path, GENERIC_READ,
                                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                       NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
                if (h != INVALID_HANDLE_VALUE) {
                    CloseHandle(h);
                    result = true;
                } else {
                    result = GetLastError() != ERROR_ACCESS_DENIED;
                }
            }
        } else if (strcmp(operator, "-w") == 0) {
            if (attributes == INVALID_FILE_ATTRIBUTES) result = false;
            else if (attributes & FILE_ATTRIBUTE_READONLY) result = false;
            else if (!checkNtfsAccess(path, FILE_GENERIC_WRITE)) result = false;
            else if (attributes & FILE_ATTRIBUTE_DIRECTORY) result = _access(path, 2) == 0;
            else {
                HANDLE h = CreateFileA(path, GENERIC_WRITE,
                                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                       NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
                if (h != INVALID_HANDLE_VALUE) {
                    CloseHandle(h);
                    result = true;
                } else {
                    result = GetLastError() != ERROR_ACCESS_DENIED;
                }
            }
        } else if (strcmp(operator, "-x") == 0) {
            if (attributes == INVALID_FILE_ATTRIBUTES) result = false;
            else if (!checkNtfsAccess(path, FILE_GENERIC_EXECUTE)) result = false;
            else if (attributes & FILE_ATTRIBUTE_DIRECTORY) result = true;
            else {
                const char *ext = strrchr(path, '.');
                if (ext && (_stricmp(ext, ".exe") == 0 || _stricmp(ext, ".cmd") == 0 ||
                            _stricmp(ext, ".bat") == 0 || _stricmp(ext, ".com") == 0 ||
                            _stricmp(ext, ".ps1") == 0 || _stricmp(ext, ".sh") == 0)) {
                    result = true;
                } else {
                    FILE *probe = NULL;
                    if (fopen_s(&probe, path, "rb") == 0 && probe) {
                        unsigned char magic[2] = {0, 0};
                        size_t n = fread(magic, 1, 2, probe);
                        fclose(probe);
                        result = n == 2 &&
                                 ((magic[0] == '#' && magic[1] == '!') ||
                                  (magic[0] == 'M' && magic[1] == 'Z'));
                    }
                }
            }
        }
        else if (strcmp(operator, "-L") == 0 || strcmp(operator, "-h") == 0)
            result = attributes != INVALID_FILE_ATTRIBUTES &&
                     (attributes & FILE_ATTRIBUTE_REPARSE_POINT);
        else if (strcmp(operator, "-b") == 0 || strcmp(operator, "-c") == 0 ||
                 strcmp(operator, "-p") == 0 || strcmp(operator, "-S") == 0)
            result = false;
        else if (strcmp(operator, "-O") == 0 || strcmp(operator, "-G") == 0)
            result = attributes != INVALID_FILE_ATTRIBUTES;
        else if (strcmp(operator, "-s") == 0) {
            WIN32_FILE_ATTRIBUTE_DATA data;
            result = GetFileAttributesExA(path, GetFileExInfoStandard, &data) &&
                     (data.nFileSizeLow || data.nFileSizeHigh);
        } else if (strcmp(operator, "-z") == 0) result = !right[0];
        else if (strcmp(operator, "-n") == 0) result = right[0];
    }
    if (left && (strcmp(operator, "<") == 0 || strcmp(operator, ">") == 0)) {
        int comparison = strcmp(left, right);
        result = strcmp(operator, "<") == 0 ? comparison < 0 : comparison > 0;
    } else if (left && (strcmp(operator, "-nt") == 0 ||
                       strcmp(operator, "-ot") == 0 ||
                       strcmp(operator, "-ef") == 0)) {
        char leftPath[MAX_PATH], rightPath[MAX_PATH];
        toWindowsPath(ctx, left, leftPath, sizeof(leftPath));
        toWindowsPath(ctx, right, rightPath, sizeof(rightPath));
        WIN32_FILE_ATTRIBUTE_DATA leftData = {0}, rightData = {0};
        bool leftExists = GetFileAttributesExA(leftPath, GetFileExInfoStandard, &leftData);
        bool rightExists = GetFileAttributesExA(rightPath, GetFileExInfoStandard, &rightData);
        if (!leftExists || !rightExists) result = false;
        else if (strcmp(operator, "-ef") == 0) {
            char leftFull[MAX_PATH], rightFull[MAX_PATH];
            GetFullPathNameA(leftPath, sizeof(leftFull), leftFull, NULL);
            GetFullPathNameA(rightPath, sizeof(rightFull), rightFull, NULL);
            result = _stricmp(leftFull, rightFull) == 0;
        } else {
            int comparison = CompareFileTime(&leftData.ftLastWriteTime,
                                             &rightData.ftLastWriteTime);
            result = strcmp(operator, "-nt") == 0 ? comparison > 0 : comparison < 0;
        }
    }
    return result ? 0 : 1;
}

static int evalTestOr(ShellContext *ctx, char **argv, int start, int end);

static int evalTestPrimary(ShellContext *ctx, char **argv, int start, int end) {
    if (start >= end) return 1;
    if (strcmp(argv[start], "!") == 0) {
        int inner = evalTestPrimary(ctx, argv, start + 1, end);
        return inner == 2 ? 2 : (inner == 0 ? 1 : 0);
    }
    if (strcmp(argv[start], "(") == 0 && end - 1 > start && strcmp(argv[end - 1], ")") == 0) {
        return evalTestOr(ctx, argv, start + 1, end - 1);
    }
    return evalTestAtom(ctx, end - start, argv + start);
}

static int evalTestAnd(ShellContext *ctx, char **argv, int start, int end) {
    int depth = 0;
    for (int i = start; i < end; i++) {
        if (strcmp(argv[i], "(") == 0) depth++;
        else if (strcmp(argv[i], ")") == 0) depth--;
        else if (depth == 0 && i > start && i + 1 < end && strcmp(argv[i], "-a") == 0) {
            int left = evalTestPrimary(ctx, argv, start, i);
            if (left != 0) return left;
            return evalTestAnd(ctx, argv, i + 1, end);
        }
    }
    return evalTestPrimary(ctx, argv, start, end);
}

static int evalTestOr(ShellContext *ctx, char **argv, int start, int end) {
    int depth = 0;
    for (int i = start; i < end; i++) {
        if (strcmp(argv[i], "(") == 0) depth++;
        else if (strcmp(argv[i], ")") == 0) depth--;
        else if (depth == 0 && i > start && i + 1 < end && strcmp(argv[i], "-o") == 0) {
            int left = evalTestAnd(ctx, argv, start, i);
            if (left == 0) return 0;
            return evalTestOr(ctx, argv, i + 1, end);
        }
    }
    return evalTestAnd(ctx, argv, start, end);
}

int PosixTest(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (argc <= 1) return 1;
    return evalTestOr(ctx, argv, 1, argc);
}

int PosixRead(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    bool silent = false, rawInput = false, timed = false;
    char delimiter = '\n';
    char prompt[MAX_PATH] = "";
    int count = -1;
    int descriptor = -1;
    double timeoutSeconds = 0.0;
    const char *arrayName = NULL;
    int start = 1;
    for (; start < argc && argv[start][0] == '-'; start++) {
        if (strcmp(argv[start], "-r") == 0) rawInput = true;
        else if (strcmp(argv[start], "-s") == 0) silent = true;
        else if (strcmp(argv[start], "-p") == 0 && start + 1 < argc) {
            snprintf(prompt, sizeof(prompt), "%s", argv[++start]);
        } else if (strcmp(argv[start], "-n") == 0 && start + 1 < argc)
            count = atoi(argv[++start]);
        else if (strcmp(argv[start], "-N") == 0 && start + 1 < argc)
            count = atoi(argv[++start]);
        else if (strcmp(argv[start], "-d") == 0 && start + 1 < argc)
            delimiter = argv[++start][0];
        else if (strcmp(argv[start], "-a") == 0 && start + 1 < argc)
            arrayName = argv[++start];
        else if (strcmp(argv[start], "-t") == 0 && start + 1 < argc) {
            timed = true;
            timeoutSeconds = strtod(argv[++start], NULL);
        } else if (strcmp(argv[start], "-u") == 0 && start + 1 < argc) {
            descriptor = atoi(argv[++start]);
        } else if (strcmp(argv[start], "-A") == 0 && start + 1 < argc)
            arrayName = argv[++start];
        else if (strcmp(argv[start], "-i") == 0 && start + 1 < argc)
            start++;
        else if (strcmp(argv[start], "--") == 0) {
            start++;
            break;
        }
    }
    if (prompt[0]) {
        fputs(prompt, stdout);
        fflush(stdout);
    }
    char line[MAX_INPUT_BUFFER] = "";
    int read = 0;
    DWORD started = GetTickCount();
    while (read + 1 < (int)sizeof(line) && (count < 0 || read < count)) {
        if (timed && _kbhit() == 0 &&
            GetTickCount() - started >= (DWORD)(timeoutSeconds * 1000.0)) return 142;
        int character;
        if (descriptor >= 0) {
            char inputByte;
            character = _read(descriptor, &inputByte, 1) == 1
                ? (unsigned char)inputByte : EOF;
        } else character = silent ? _getch() : getchar();
        if (character == EOF || character == delimiter) break;
        if (!rawInput && character == '\\') {
            character = silent ? _getch() : getchar();
            if (character == EOF) break;
            if (character == '\r' || character == '\n') continue;
        }
        if (character != '\r') line[read++] = (char)character;
    }
    line[read] = '\0';
    if (silent) putchar('\n');
    char ifs[MAX_ENV_VALUE] = " \t\n";
    getEnvironmentValue("IFS", ifs, sizeof(ifs));
    char copy[MAX_INPUT_BUFFER];
    snprintf(copy, sizeof(copy), "%s", line);
    char *fields[MAX_ARGS] = {0};
    int fieldCount = 0;
    char *cursor = copy;
    while (*cursor && fieldCount < MAX_ARGS - 1) {
        while (*cursor && strchr(ifs, *cursor)) cursor++;
        if (!*cursor) break;
        fields[fieldCount++] = cursor;
        while (*cursor && !strchr(ifs, *cursor)) cursor++;
        if (*cursor) *cursor++ = '\0';
    }
    if (start >= argc) setPosixScalar("REPLY", line);
    else if (arrayName) {
        unsetArray(arrayName);
        for (int i = 0; i < fieldCount; i++) {
            char index[32];
            snprintf(index, sizeof(index), "%d", i);
            setArrayValue(arrayName, index, fields[i]);
        }
    }
    else {
        for (int i = start; i < argc; i++) {
            int field = i - start;
            if (i == argc - 1 && field < fieldCount) {
                char joined[MAX_INPUT_BUFFER] = "";
                char separator[2] = " ";
                if (ifs[0] && !isspace((unsigned char)ifs[0])) separator[0] = ifs[0];
                for (int remaining = field; remaining < fieldCount; remaining++) {
                    if (joined[0]) appendText(joined, sizeof(joined), separator);
                    appendText(joined, sizeof(joined), fields[remaining]);
                }
                setPosixScalar(argv[i], joined);
            } else {
                setPosixScalar(argv[i],
                               field < fieldCount ? fields[field] : "");
            }
        }
    }
    return 0;
}

int PosixAlias(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (argc == 1 || (argc == 2 && strcmp(argv[1], "-p") == 0)) {
        enumerateEnvironment("XSH_ALIAS_");
        return 0;
    }
    for (int i = 1; i < argc; i++) {
        char variable[256];
        char *equals = strchr(argv[i], '=');
        if (equals) {
            *equals = '\0';
            snprintf(variable, sizeof(variable), "XSH_ALIAS_%s", argv[i]);
            SetEnvironmentVariableA(variable, equals + 1);
        } else {
            snprintf(variable, sizeof(variable), "XSH_ALIAS_%s", argv[i]);
            char value[MAX_ENV_VALUE] = "";
            if (getEnvironmentValue(variable, value, sizeof(value)))
                printf("alias %s='%s'\n", argv[i], value);
        }
    }
    return 0;
}

int PosixUnalias(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-a") == 0) {
            LPCH environment = GetEnvironmentStringsA();
            if (environment) {
                for (LPCH item = environment; *item; item += strlen(item) + 1) {
                    if (_strnicmp(item, "XSH_ALIAS_", 10) == 0) {
                        char *copy = _strdup(item);
                        char *equals = strchr(copy, '=');
                        if (equals) {
                            *equals = '\0';
                            SetEnvironmentVariableA(copy, NULL);
                        }
                        free(copy);
                    }
                }
                FreeEnvironmentStringsA(environment);
            }
            continue;
        }
        char variable[256];
        snprintf(variable, sizeof(variable), "XSH_ALIAS_%s", argv[i]);
        SetEnvironmentVariableA(variable, NULL);
    }
    return 0;
}

int PosixType(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    bool pathOnly = false;
    bool all = false;
    int start = 1;
    for (; start < argc && argv[start][0] == '-'; start++) {
        if (strcmp(argv[start], "-p") == 0 || strcmp(argv[start], "-P") == 0) pathOnly = true;
        else if (strcmp(argv[start], "-a") == 0) all = true;
        else if (strcmp(argv[start], "-t") == 0) pathOnly = true;
    }
    for (int i = start; i < argc; i++) {
        bool builtin = false;
        for (Command *command = g_Commands; command->name; command++) {
            if (_stricmp(command->name, argv[i]) == 0) {
                builtin = true;
                break;
            }
        }
        for (Command *command = g_PosixCommands; command->name; command++) {
            if (strcmp(command->name, argv[i]) == 0) {
                builtin = true;
                break;
            }
        }
        if (builtin) {
            if (pathOnly) printf("builtin\n");
            else printf("%s is a shell builtin\n", argv[i]);
        } else {
            char resolved[MAX_PATH];
            DWORD found = SearchPathA(NULL, argv[i], ".exe", sizeof(resolved), resolved, NULL);
            if (found) {
                if (pathOnly) printf("%s\n", resolved);
                else printf("%s is %s\n", argv[i], resolved);
                if (!all) continue;
            } else printf("type: %s: not found\n", argv[i]);
        }
    }
    return 0;
}

int PosixTimes(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)argc; (void)argv; (void)raw;
    FILETIME creation, exitTime, kernel, user;
    GetProcessTimes(GetCurrentProcess(), &creation, &exitTime, &kernel, &user);
    ULARGE_INTEGER k = {.LowPart = kernel.dwLowDateTime, .HighPart = kernel.dwHighDateTime};
    ULARGE_INTEGER u = {.LowPart = user.dwLowDateTime, .HighPart = user.dwHighDateTime};
    printf("%llum%llus %llum%llus\n", (unsigned long long)(u.QuadPart / 600000000ULL),
           (unsigned long long)(u.QuadPart / 10000000ULL) % 60,
           (unsigned long long)(k.QuadPart / 600000000ULL),
           (unsigned long long)(k.QuadPart / 10000000ULL) % 60);
    return 0;
}

int PosixHistory(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    int start = 0;
    bool appendFile = false, writeFile = false, readFile = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-c") == 0) {
            for (int j = 0; j < ctx->historyCount; j++) free(ctx->history[j]);
            ctx->historyCount = 0;
        } else if (strcmp(argv[i], "-a") == 0) appendFile = true;
        else if (strcmp(argv[i], "-w") == 0) writeFile = true;
        else if (strcmp(argv[i], "-r") == 0) readFile = true;
        else if (strcmp(argv[i], "-s") == 0) {
            char command[MAX_INPUT_BUFFER] = "";
            joinArguments(argv, i + 1, command, sizeof(command));
            appendHistory(ctx, command);
            return 0;
        } else if (strcmp(argv[i], "-d") == 0 && i + 1 < argc) {
            int number = atoi(argv[++i]);
            if (number > 0 && number <= ctx->historyCount) {
                free(ctx->history[number - 1]);
                memmove(ctx->history + number - 1, ctx->history + number,
                        (ctx->historyCount - number) * sizeof(ctx->history[0]));
                ctx->historyCount--;
            }
        } else if (argv[i][0] != '-') start = atoi(argv[i]);
    }
    if (readFile) {
        for (int j = 0; j < ctx->historyCount; j++) free(ctx->history[j]);
        ctx->historyCount = 0;
        loadHistory(ctx);
    }
    if (writeFile || appendFile) {
        FILE *file = NULL;
        if (fopen_s(&file, ctx->historyPath, appendFile ? "a" : "w") == 0) {
            if (appendFile) fprintf(file, "%s\n", ctx->historyCount ? ctx->history[ctx->historyCount - 1] : "");
            else for (int i = 0; i < ctx->historyCount; i++) fprintf(file, "%s\n", ctx->history[i]);
            fclose(file);
        }
    }
    if (argc == 1 || (!writeFile && !appendFile && !readFile && start >= 0)) {
        int first = start > 0 ? (start > ctx->historyCount ? 0 : ctx->historyCount - start) : 0;
        for (int i = first; i < ctx->historyCount; i++) printf("%5d  %s\n", i + 1, ctx->history[i]);
    }
    return 0;
}

int PosixR(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (ctx->historyCount == 0) return 1;
    int index = ctx->historyCount - 1;
    if (argc > 1) {
        if (isdigit((unsigned char)argv[1][0])) index = atoi(argv[1]) - 1;
        else for (int i = ctx->historyCount - 1; i >= 0; i--)
            if (_strnicmp(ctx->history[i], argv[1], strlen(argv[1])) == 0) {
                index = i;
                break;
            }
    }
    if (index < 0 || index >= ctx->historyCount) return 1;
    printf("%s\n", ctx->history[index]);
    return ctx->ExecuteLine(ctx, ctx->history[index]);
}

int PosixShopt(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    bool enable = true, query = false, quiet = false;
    int start = 1;
    for (; start < argc; start++) {
        if (strcmp(argv[start], "-s") == 0) enable = true;
        else if (strcmp(argv[start], "-u") == 0) enable = false;
        else if (strcmp(argv[start], "-q") == 0) quiet = true;
        else if (strcmp(argv[start], "-o") == 0) query = true;
        else if (strcmp(argv[start], "--") == 0) {
            start++;
            break;
        } else break;
    }
    bool globOption = false;
    if (start == argc) query = true;
    for (int i = start; i < argc; i++) {
        if (strcmp(argv[i], "nullglob") == 0 || strcmp(argv[i], "failglob") == 0 ||
            strcmp(argv[i], "dotglob") == 0 || strcmp(argv[i], "nocaseglob") == 0 ||
            strcmp(argv[i], "globstar") == 0 || strcmp(argv[i], "extglob") == 0 ||
            strcmp(argv[i], "noglob") == 0) {
            globOption = true;
            char marker[128];
            snprintf(marker, sizeof(marker), "XSH_SHOPT_%s", argv[i]);
            SetEnvironmentVariableA(marker, enable ? "1" : NULL);
            if (strcmp(argv[i], "noglob") == 0) {
                ctx->posixNoGlob = enable;
            }
        }
        if (!quiet) printf("%s%s\n", argv[i], query ? (enable ? " on" : " off") : "");
    }
    return globOption || query ? 0 : 1;
}

static const char *jobStateName(JobState state) {
    return state == JOB_RUNNING ? "Running" :
           state == JOB_STOPPED ? "Stopped" : "Done";
}

int PosixJobs(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    bool longFormat = false, processOnly = false, runningOnly = false, stoppedOnly = false;
    bool latestOnly = false;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] != '-') continue;
        for (const char *option = argv[i] + (argv[i][0] == '-' ? 1 : 0); *option; option++) {
            if (*option == 'l') longFormat = true;
            else if (*option == 'p') processOnly = true;
            else if (*option == 'n') latestOnly = true;
            else if (*option == 'r') runningOnly = true;
            else if (*option == 's') stoppedOnly = true;
            else if (*option == 'x') {
                bool commandStarted = false;
                for (int argument = i + 1; argument < argc; argument++) {
                    ShellJob *job = resolveJob(ctx, argv[argument]);
                    if (job) {
                        refreshJob(job);
                        commandStarted = true;
                    } else if (commandStarted) {
                        char command[MAX_INPUT_BUFFER] = "";
                        joinArguments(argv, argument, command, sizeof(command));
                        return ctx->ExecuteLine(ctx, command);
                    }
                }
                return 0;
            }
            else if (*option != '-' ) return 2;
        }
    }
    refreshJobs(ctx);
    for (int i = 0; i < ctx->jobCount; i++) {
        ShellJob *job = &ctx->jobs[i];
        bool selectedBySpec = false;
        bool hasSpec = false;
        for (int argument = 1; argument < argc; argument++) {
            if (argv[argument][0] != '-') {
                hasSpec = true;
                if (resolveJob(ctx, argv[argument]) == job) selectedBySpec = true;
            }
        }
        if (hasSpec && !selectedBySpec) continue;
        if ((runningOnly && job->state != JOB_RUNNING) ||
            (stoppedOnly && job->state != JOB_STOPPED) ||
            (latestOnly && job->notified)) continue;
        if (processOnly) printf("%lu\n", job->processId);
        else {
            char marker = job->id == ctx->currentJob ? '+' :
                          job->id == ctx->previousJob ? '-' : ' ';
            printf("[%d]%c  %s", job->id, marker, longFormat ? "" : " ");
            if (longFormat) printf("%lu  ", job->processId);
            printf("%-8s %s\n", jobStateName(job->state), job->command);
        }
        job->notified = true;
    }
    return 0;
}

int PosixBg(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    int result = 0;
    for (int i = argc > 1 ? 1 : 0; i < argc || argc == 1; i++) {
        const char *specification = argc == 1 ? NULL : argv[i];
        ShellJob *job = resolveJob(ctx, specification);
        if (!job) {
            fprintf(stderr, "bg: %s: no such job\n", specification ? specification : "%%");
            result = 1;
            continue;
        }
        refreshJob(job);
        if (job->state == JOB_DONE) {
            fprintf(stderr, "bg: job has terminated\n");
            result = 1;
            continue;
        }
        if (job->state == JOB_STOPPED && !resumeJob(job)) result = 1;
        printf("[%d]%s  %s &\n", job->id, job->id == ctx->currentJob ? "+" : "",
               job->command);
        if (argc == 1) break;
    }
    return result;
}

int PosixFg(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    ShellJob *job = resolveJob(ctx, argc > 1 ? argv[1] : NULL);
    if (!job) {
        fprintf(stderr, "fg: %s: no such job\n", argc > 1 ? argv[1] : "%%");
        return 1;
    }
    printf("%s\n", job->command);
    if (job->state == JOB_STOPPED && !resumeJob(job)) return 1;
    waitForJobCompletion(job);
    refreshJob(job);
    int result = job->exitCode;
    ctx->lastExitCode = result;
    removeJob(ctx, job);
    return result;
}

int PosixWait(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    int result = 0;
    bool next = false;
    const char *pidVariable = NULL;
    int start = 1;
    for (; start < argc && argv[start][0] == '-'; start++) {
        if (strcmp(argv[start], "-n") == 0) next = true;
        else if (strcmp(argv[start], "-f") == 0) continue;
        else if (strcmp(argv[start], "-p") == 0 && start + 1 < argc)
            pidVariable = argv[++start];
        else if (strcmp(argv[start], "--") == 0) {
            start++;
            break;
        } else return 2;
    }
    if (next && ctx->jobCount) {
        for (;;) {
            refreshJobs(ctx);
            for (int i = 0; i < ctx->jobCount; i++) {
                if (ctx->jobs[i].state == JOB_DONE) {
                    ShellJob *job = &ctx->jobs[i];
                    if (pidVariable) {
                        char pid[32];
                        snprintf(pid, sizeof(pid), "%lu", job->processId);
                        SetEnvironmentVariableA(pidVariable, pid);
                    }
                    result = job->exitCode;
                    removeJob(ctx, job);
                    return result;
                }
            }
            Sleep(10);
        }
    }
    if (next) return 127;
    if (start == argc) {
        for (int i = 0; i < ctx->jobCount;) {
            ShellJob *job = &ctx->jobs[i];
            if (job->state == JOB_STOPPED) resumeJob(job);
            waitForJobCompletion(job);
            refreshJob(job);
            ctx->lastExitCode = job->exitCode;
            removeJob(ctx, job);
        }
        return ctx->lastExitCode;
    }
    for (int i = 1; i < argc; i++) {
        ShellJob *job = resolveJob(ctx, argv[i]);
        if (!job) {
            result = 127;
            continue;
        }
        if (job->state == JOB_STOPPED) resumeJob(job);
        waitForJobCompletion(job);
        refreshJob(job);
        if (pidVariable) {
            char pid[32];
            snprintf(pid, sizeof(pid), "%lu", job->processId);
            SetEnvironmentVariableA(pidVariable, pid);
        }
        result = job->exitCode;
        removeJob(ctx, job);
    }
    ctx->lastExitCode = result;
    return result;
}

int PosixDisown(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    bool all = false, running = false, stopped = false, noHup = false;
    for (int i = 1; i < argc && argv[i][0] == '-'; i++) {
        if (strcmp(argv[i], "-a") == 0) all = true;
        else if (strcmp(argv[i], "-r") == 0) running = true;
        else if (strcmp(argv[i], "-s") == 0) stopped = true;
        else if (strcmp(argv[i], "-h") == 0) noHup = true;
        else return 2;
    }
    (void)noHup;
    refreshJobs(ctx);
    for (int i = 0; i < ctx->jobCount;) {
        ShellJob *job = &ctx->jobs[i];
        bool selected = all ||
            (running && job->state == JOB_RUNNING) ||
            (stopped && job->state == JOB_STOPPED);
        if (!selected && argc > 1) selected = resolveJob(ctx, argv[argc - 1]) == job;
        if (!all && !running && !stopped && argc == 1) selected = job == currentJob(ctx);
        if (selected) removeJob(ctx, job);
        else i++;
    }
    return 0;
}

int PosixKill(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    int signal = 15;
    int start = 1;
    if (argc > 1 && argv[1][0] == '-') {
        if (strcmp(argv[1], "-l") == 0 || strcmp(argv[1], "-L") == 0) {
            printf(" 1 HUP\n 2 INT\n 3 QUIT\n 9 KILL\n15 TERM\n18 CONT\n19 STOP\n");
            return 0;
        }
        if (_stricmp(argv[1], "-s") == 0 && argc > 2) {
            if (_stricmp(argv[2], "STOP") == 0) signal = 19;
            else if (_stricmp(argv[2], "CONT") == 0) signal = 18;
            else if (_stricmp(argv[2], "HUP") == 0) signal = 1;
            else if (_stricmp(argv[2], "INT") == 0) signal = 2;
            else if (_stricmp(argv[2], "QUIT") == 0) signal = 3;
            else if (_stricmp(argv[2], "KILL") == 0) signal = 9;
            else if (_stricmp(argv[2], "TERM") == 0) signal = 15;
            else signal = atoi(argv[2]);
            start = 3;
        } else {
            const char *name = argv[1] + 1;
            if (_stricmp(name, "STOP") == 0) signal = 19;
            else if (_stricmp(name, "CONT") == 0) signal = 18;
            else if (_stricmp(name, "HUP") == 0) signal = 1;
            else if (_stricmp(name, "INT") == 0) signal = 2;
            else if (_stricmp(name, "QUIT") == 0) signal = 3;
            else if (_stricmp(name, "KILL") == 0) signal = 9;
            else if (_stricmp(name, "TERM") == 0) signal = 15;
            else signal = atoi(name);
            start = 2;
        }
    }
    int result = 0;
    for (int i = start; i < argc; i++) {
        ShellJob *job = resolveJob(ctx, argv[i]);
        if (job) {
            if (signal == 19) {
                if (!suspendJob(job)) result = 1;
            } else if (signal == 18) {
                if (!resumeJob(job)) result = 1;
            } else {
                if (signal == 2) {
                    if (!GenerateConsoleCtrlEvent(CTRL_C_EVENT, job->processGroupId))
                        result = 1;
                } else if (signal == 3) {
                    if (!GenerateConsoleCtrlEvent(CTRL_BREAK_EVENT, job->processGroupId))
                        result = 1;
                } else if (!terminateJobProcesses(job, (UINT)signal)) {
                    result = 1;
                }
                refreshJob(job);
            }
        } else {
            DWORD pid = (DWORD)strtoul(argv[i], NULL, 10);
            HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
            if (!process) result = 1;
            else {
                TerminateProcess(process, (UINT)signal);
                CloseHandle(process);
            }
        }
    }
    return result;
}

int PosixSource(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (argc < 2) {
        fprintf(stderr, "%s: filename argument required\n", argv[0]);
        return 2;
    }
    char path[MAX_PATH];
    toWindowsPath(ctx, argv[1], path, sizeof(path));
    return ExecutePosixScript(ctx, path, argc - 1, argv + 1);
}

int PosixEval(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)argc; (void)raw;
    char command[MAX_INPUT_BUFFER] = "";
    joinArguments(argv, 1, command, sizeof(command));
    return ctx->ExecuteLine(ctx, command);
}

int PosixCommand(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    bool print = false;
    int start = 1;
    for (; start < argc && argv[start][0] == '-'; start++) {
        if (strcmp(argv[start], "-v") == 0 || strcmp(argv[start], "-V") == 0) print = true;
        else if (strcmp(argv[start], "-p") == 0) {
            char path[MAX_ENV_VALUE];
            getEnvironmentValue("PATH", path, sizeof(path));
            SetEnvironmentVariableA("PATH", path);
        } else if (strcmp(argv[start], "--") == 0) {
            start++;
            break;
        }
    }
    if (print) return PosixType(ctx, argc - start + 1, argv + start - 1, "");
    if (start >= argc) return 0;
    for (Command *entry = g_PosixCommands; entry->name; entry++) {
        if (strcmp(argv[start], entry->name) == 0) {
            char rawCommand[MAX_INPUT_BUFFER] = "";
            if (!xshBuildPosixCommandLine(argc, argv, start, rawCommand,
                                          sizeof(rawCommand))) return 2;
            return entry->execute(ctx, argc - start, argv + start, rawCommand);
        }
    }
    char resolved[MAX_PATH] = "";
    if (!resolvePosixExecutable(ctx, argv[start], resolved, sizeof(resolved))) {
        fprintf(stderr, "command: %s: command not found\n", argv[start]);
        return 127;
    }
    const char *extension = strrchr(resolved, '.');
    if (extension && (_stricmp(extension, ".cmd") == 0 ||
                      _stricmp(extension, ".bat") == 0))
        return ExecuteBatch(ctx, resolved, argc - start, argv + start, false);
    return xshSpawnProcessArguments(resolved, argc, argv, start,
                                    g_ConsoleShell, printWin32Error);
}

int PosixBuiltin(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (argc < 2) return 0;
    for (Command *entry = g_PosixCommands; entry->name; entry++) {
        if (strcmp(argv[1], entry->name) == 0) {
            char rawCommand[MAX_INPUT_BUFFER] = "";
            if (!xshBuildPosixCommandLine(argc, argv, 1, rawCommand,
                                          sizeof(rawCommand))) return 2;
            return entry->execute(ctx, argc - 1, argv + 1, rawCommand);
        }
    }
    fprintf(stderr, "builtin: %s: not a shell builtin\n", argv[1]);
    return 1;
}

int PosixBreak(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    int count = argc > 1 ? atoi(argv[1]) : 1;
    if (count < 1) return 2;
    ctx->loop.breaks = count;
    return 0;
}

int PosixContinue(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    int count = argc > 1 ? atoi(argv[1]) : 1;
    if (count < 1) return 2;
    ctx->loop.continues = count;
    return 0;
}

int PosixReturn(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (!ctx->functionDepth) {
        fprintf(stderr, "return: can only `return' from a function or sourced script\n");
        return 1;
    }
    int result = argc > 1 ? atoi(argv[1]) : ctx->lastExitCode;
    ctx->returnRequested = true;
    ctx->returnStatus = result;
    return result;
}

int PosixExec(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    bool clearEnvironment = false;
    bool login = false;
    int start = 1;
    for (; start < argc && argv[start][0] == '-'; start++) {
        if (strcmp(argv[start], "-c") == 0) clearEnvironment = true;
        else if (strcmp(argv[start], "-l") == 0) login = true;
        else if (strcmp(argv[start], "-a") == 0 && start + 1 < argc) start++;
        else if (strcmp(argv[start], "--") == 0) {
            start++;
            break;
        } else return 2;
    }
    (void)clearEnvironment; (void)login;
    if (start >= argc) return 0;
    for (int i = start; i < argc; i++) {
        char *redirect = argv[i];
        char *arrow = strpbrk(redirect, "<>");
        if (!arrow) break;
        int source = arrow > redirect ? atoi(redirect) : (*arrow == '<' ? 0 : 1);
        if (*arrow == '>' && arrow[1] == '&') {
            const char *target = arrow + 2;
            if (*target == '-') {
                if (source >= 0 && source <= 9 && (source <= 2 || ctx->fdOpen[source])) {
                    _close(source);
                    ctx->fdOpen[source] = false;
                }
            } else {
                int targetFd = atoi(target);
                if (source >= 0 && source <= 9 && targetFd >= 0 && targetFd <= 9 &&
                    (targetFd <= 2 || ctx->fdOpen[targetFd])) {
                    _dup2(targetFd, source);
                    ctx->fdOpen[source] = true;
                }
            }
            start = i + 1;
        } else if (*arrow == '>') {
            bool append = arrow[1] == '>';
            const char *file = arrow + (append ? 2 : 1);
            int flags = _O_WRONLY | _O_CREAT | (append ? _O_APPEND : _O_TRUNC);
            int fd = -1;
            if (_sopen_s(&fd, file, flags | _O_BINARY, _SH_DENYNO,
                         _S_IREAD | _S_IWRITE) != 0) return 1;
            if (source != fd) {
                _dup2(fd, source);
                _close(fd);
            }
            if (source >= 0 && source <= 9) ctx->fdOpen[source] = true;
            start = i + 1;
        } else if (*arrow == '<' && arrow[1] == '&') {
            const char *target = arrow + 2;
            if (*target == '-') {
                if (source >= 0 && source <= 9 && (source <= 2 || ctx->fdOpen[source])) {
                    _close(source);
                    ctx->fdOpen[source] = false;
                }
            } else {
                int targetFd = atoi(target);
                if (source >= 0 && source <= 9 && targetFd >= 0 && targetFd <= 9 &&
                    (targetFd <= 2 || ctx->fdOpen[targetFd])) {
                    _dup2(targetFd, source);
                    ctx->fdOpen[source] = true;
                }
            }
            start = i + 1;
        } else if (*arrow == '<') {
            const char *file = arrow + 1;
            int fd = -1;
            if (_sopen_s(&fd, file, _O_RDONLY | _O_BINARY, _SH_DENYNO,
                         _S_IREAD) != 0) return 1;
            if (source != fd) {
                _dup2(fd, source);
                _close(fd);
            }
            if (source >= 0 && source <= 9) ctx->fdOpen[source] = true;
            start = i + 1;
        }
    }
    if (start >= argc) return 0;
    char resolved[MAX_PATH] = "";
    if (!resolvePosixExecutable(ctx, argv[start], resolved, sizeof(resolved))) {
        fprintf(stderr, "exec: %s: not found\n", argv[start]);
        return 127;
    }
    int result = xshSpawnProcessArguments(resolved, argc, argv, start,
                                          g_ConsoleShell, printWin32Error);
    ctx->running = false;
    return result;
}

int PosixAutoload(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    bool display = false, remove = false;
    int start = 1;
    for (; start < argc && argv[start][0] == '-'; start++) {
        if (strcmp(argv[start], "+X") == 0) display = false;
        else if (strcmp(argv[start], "-X") == 0) display = true;
        else if (strcmp(argv[start], "-u") == 0) remove = true;
    }
    for (int i = start; i < argc; i++) {
        if (remove) {
            ShellFunction *function = findFunction(ctx, argv[i]);
            if (function) {
                free(function->body);
                memmove(function, function + 1,
                        (ctx->functionCount - (int)(function - ctx->functions) - 1) *
                        sizeof(ShellFunction));
                ctx->functionCount--;
            }
        } else installFunction(ctx, argv[i], NULL, true);
        if (display) printf("function %s\n", argv[i]);
    }
    return 0;
}

int PosixFunctions(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)argc; (void)argv; (void)raw;
    for (int i = 0; i < ctx->functionCount; i++)
        printf("%s()\n{\n%s\n}\n", ctx->functions[i].name, ctx->functions[i].body);
    return 0;
}


int PosixSleep(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (argc < 2) return 2;
    char *end = NULL;
    double seconds = strtod(argv[1], &end);
    if (end == argv[1] || seconds < 0) return 2;
    double multiplier = 1.0;
    if (*end == 'm') multiplier = 60.0;
    else if (*end == 'h') multiplier = 3600.0;
    else if (*end == 'd') multiplier = 86400.0;
    DWORD milliseconds = (DWORD)(seconds * multiplier * 1000.0);
    Sleep(milliseconds);
    return 0;
}

int PosixTime(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    FILETIME beforeKernel, beforeUser, ignored1, ignored2;
    GetProcessTimes(GetCurrentProcess(), &ignored1, &ignored2, &beforeKernel, &beforeUser);
    bool portable = argc > 1 && strcmp(argv[1], "-p") == 0;
    int start = portable ? 2 : 1;
    char command[MAX_INPUT_BUFFER] = "";
    if (!xshBuildPosixCommandLine(argc, argv, start, command, sizeof(command))) return 2;
    int result = command[0] ? ctx->ExecuteLine(ctx, command) : 0;
    FILETIME afterKernel, afterUser;
    GetProcessTimes(GetCurrentProcess(), &ignored1, &ignored2, &afterKernel, &afterUser);
    ULARGE_INTEGER kb = {.LowPart = beforeKernel.dwLowDateTime, .HighPart = beforeKernel.dwHighDateTime};
    ULARGE_INTEGER ub = {.LowPart = beforeUser.dwLowDateTime, .HighPart = beforeUser.dwHighDateTime};
    ULARGE_INTEGER ka = {.LowPart = afterKernel.dwLowDateTime, .HighPart = afterKernel.dwHighDateTime};
    ULARGE_INTEGER ua = {.LowPart = afterUser.dwLowDateTime, .HighPart = afterUser.dwHighDateTime};
    double user = (double)(ua.QuadPart - ub.QuadPart) / 10000000.0;
    double kernel = (double)(ka.QuadPart - kb.QuadPart) / 10000000.0;
    if (portable) fprintf(stderr, "real %.3f\nuser %.3f\nsys %.3f\n", user + kernel, user, kernel);
    else fprintf(stderr, "\nreal\t%.3fs\nuser\t%.3fs\nsys\t%.3fs\n", user + kernel, user, kernel);
    return result;
}

int PosixCompgen(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    const char *action = NULL;
    const char *prefix = "";
    const char *word = NULL;
    bool filterPrefix = false;
    for (int i = 1; i < argc; i++) {
        if (strncmp(argv[i], "-A", 2) == 0 && i + 1 < argc) action = argv[++i];
        else if (strcmp(argv[i], "-a") == 0) action = "alias";
        else if (strcmp(argv[i], "-b") == 0) action = "builtin";
        else if (strcmp(argv[i], "-c") == 0) action = "command";
        else if (strcmp(argv[i], "-d") == 0) action = "directory";
        else if (strcmp(argv[i], "-e") == 0) action = "export";
        else if (strcmp(argv[i], "-f") == 0) action = "file";
        else if (strcmp(argv[i], "-j") == 0) action = "job";
        else if (strcmp(argv[i], "-k") == 0) action = "keyword";
        else if (strcmp(argv[i], "-u") == 0) action = "user";
        else if (strcmp(argv[i], "-v") == 0) action = "variable";
        else if (strcmp(argv[i], "-P") == 0 && i + 1 < argc) prefix = argv[++i];
        else if (strcmp(argv[i], "-W") == 0 && i + 1 < argc) word = argv[++i];
        else if (!filterPrefix) {
            prefix = argv[i];
            filterPrefix = true;
        }

    }
    if (word) {
        char words[MAX_INPUT_BUFFER];
        snprintf(words, sizeof(words), "%s", word);
        char *items[MAX_ARGS];
        int count = parseArguments(words, items);
        for (int i = 0; i < count; i++) printf("%s\n", items[i]);
        return 0;
    }

    if (action && strcmp(action, "builtin") == 0) {
        for (Command *command = g_PosixCommands; command->name; command++)
            if (_strnicmp(command->name, prefix, strlen(prefix)) == 0)
                printf("%s\n", command->name);
        return 0;
    }
    if (action && strcmp(action, "alias") == 0) {
        LPCH environment = GetEnvironmentStringsA();
        if (!environment) return 1;
        for (LPCH item = environment; *item; item += strlen(item) + 1)
            if (_strnicmp(item, "XSH_ALIAS_", 10) == 0)
                printf("%s\n", item + 10);
        FreeEnvironmentStringsA(environment);
        return 0;
    }
    if (action && (strcmp(action, "file") == 0 || strcmp(action, "directory") == 0)) {
        char pattern[MAX_PATH];
        snprintf(pattern, sizeof(pattern), "%s*", prefix);
        WIN32_FIND_DATAA data;
        HANDLE find = FindFirstFileA(pattern, &data);
        if (find != INVALID_HANDLE_VALUE) {
            do {
                if (isDotEntry(data.cFileName)) continue;
                bool directory = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                if (strcmp(action, "directory") == 0 && !directory) continue;
                printf("%s\n", data.cFileName);
            } while (FindNextFileA(find, &data));
            FindClose(find);
        }
        return 0;
    }
    if (action && strcmp(action, "job") == 0) {
        refreshJobs(ctx);
        for (int i = 0; i < ctx->jobCount; i++) printf("%%%d\n", ctx->jobs[i].id);
        return 0;
    }
    if (action && strcmp(action, "variable") == 0) {
        LPCH environment = GetEnvironmentStringsA();
        if (!environment) return 1;
        for (LPCH item = environment; *item; item += strlen(item) + 1) {
            char *equals = strchr(item, '=');
            if (!equals || _strnicmp(item, prefix, strlen(prefix)) != 0) continue;
            printf("%.*s\n", (int)(equals - item), item);
        }
        FreeEnvironmentStringsA(environment);
        return 0;
    }
    for (Command *command = g_PosixCommands; command->name; command++)
        if (_strnicmp(command->name, prefix, strlen(prefix)) == 0) printf("%s\n", command->name);
    return 0;
}

int PosixDiscipline(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (argc < 3) return 2;
    char marker[512];
    snprintf(marker, sizeof(marker), "XSH_DISCIPLINE_%s_%s", argv[1], argv[2]);
    if (argc > 3) SetEnvironmentVariableA(marker, argv[3]);
    else {
        char value[MAX_ENV_VALUE] = "";
        if (!getEnvironmentValue(marker, value, sizeof(value))) return 1;
        printf("%s\n", value);
    }
    return 0;
}

int PosixDeprecate(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (argc == 1) return enumerateEnvironment("XSH_DEPRECATED_");
    for (int i = 1; i < argc; i++) {
        char marker[256];
        snprintf(marker, sizeof(marker), "XSH_DEPRECATED_%s", argv[i]);
        SetEnvironmentVariableA(marker, "1");
    }
    return 0;
}

int PosixComplete(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    bool print = false, remove = false, defaultCompletion = false;
    const char *options = NULL, *completionKind = NULL, *commands[MAX_ARGS] = {0};
    int commandCount = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-p") == 0) print = true;
        else if (strcmp(argv[i], "-r") == 0) remove = true;
        else if (strcmp(argv[i], "-D") == 0) defaultCompletion = true;
        else if ((strcmp(argv[i], "-A") == 0 || strcmp(argv[i], "-C") == 0 ||
                  strcmp(argv[i], "-F") == 0 || strcmp(argv[i], "-G") == 0 ||
                  strcmp(argv[i], "-W") == 0 || strcmp(argv[i], "-X") == 0) &&
                 i + 1 < argc) {
            completionKind = argv[i] + 1;
            options = argv[++i];
        }
        else if (argv[i][0] != '-') commands[commandCount++] = argv[i];
    }
    if (remove) {
        for (int i = 0; i < commandCount; i++) {
            char name[256];
            snprintf(name, sizeof(name), "XSH_COMPLETE_%s", commands[i]);
            SetEnvironmentVariableA(name, NULL);
        }
        return 0;
    }
    if (print) {
        for (int i = 0; i < commandCount || (!commandCount && i == 0); i++) {
            const char *name = defaultCompletion ? "DEFAULT" : commandCount ? commands[i] : "";
            char variable[256], value[MAX_ENV_VALUE] = "";
            snprintf(variable, sizeof(variable), "XSH_COMPLETE_%s", name);
            if (getEnvironmentValue(variable, value, sizeof(value)))
                printf("complete -o %s %s\n", value, name);
        }
        return 0;
    }
    for (int i = 0; i < commandCount || (!commandCount && defaultCompletion); i++) {
        char name[256];
        snprintf(name, sizeof(name), "XSH_COMPLETE_%s",
                 defaultCompletion ? "DEFAULT" : commands[i]);
        char specification[MAX_ENV_VALUE] = "";
        snprintf(specification, sizeof(specification), "%s:%s",
                 completionKind ? completionKind : "A", options ? options : "command");
        SetEnvironmentVariableA(name, specification);
    }
    return 0;
}

int PosixCompopt(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "+o") == 0 || strcmp(argv[i], "-o") == 0) {
            bool enable = strcmp(argv[i], "-o") == 0;
            if (i + 1 < argc) {
                char name[256];
                snprintf(name, sizeof(name), "XSH_COMPOPT_%s", argv[++i]);
                SetEnvironmentVariableA(name, enable ? "1" : NULL);
            }
        }
    }
    return 0;
}

int PosixBind(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (argc == 1 || (argc == 2 && strcmp(argv[1], "-p") == 0)) {
        printf("\"\\\\C-p\": previous-history\n\"\\\\C-n\": next-history\n");
        return 0;
    }

    bool list = false, remove = false, query = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-l") == 0) list = true;
        else if (strcmp(argv[i], "-u") == 0 && i + 1 < argc) {
            remove = true;
            char variable[256];
            snprintf(variable, sizeof(variable), "XSH_BIND_%s", argv[++i]);
            SetEnvironmentVariableA(variable, NULL);
        } else if (strcmp(argv[i], "-q") == 0) query = true;
        else if (strcmp(argv[i], "-x") == 0 && i + 1 < argc) i++;
        else if (strchr(argv[i], ':')) {
            char binding[MAX_INPUT_BUFFER];
            snprintf(binding, sizeof(binding), "%s", argv[i]);
            char *colon = strchr(binding, ':');
            *colon++ = '\0';
            char variable[256];
            snprintf(variable, sizeof(variable), "XSH_BIND_%s", stripQuotes(binding));
            SetEnvironmentVariableA(variable, stripQuotes(colon));
        }
    }
    (void)list; (void)query; (void)remove;
    return 0;
}

int PosixEnum(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (argc < 3) return 2;
    char declaration[MAX_INPUT_BUFFER] = "";
    joinArguments(argv, 1, declaration, sizeof(declaration));
    char *equals = strchr(declaration, '=');
    if (!equals) return 2;
    *equals++ = '\0';
    char *name = trim(declaration);
    char values[MAX_INPUT_BUFFER];
    snprintf(values, sizeof(values), "%s", equals);
    if (values[0] == '(') memmove(values, values + 1, strlen(values));
    char *rightParen = strrchr(values, ')');
    if (rightParen) *rightParen = '\0';
    char *items[MAX_ARGS];
    int count = parseArguments(values, items);
    for (int i = 0; i < count; i++) {
        char variable[256], index[32];
        snprintf(variable, sizeof(variable), "XSH_ENUM_%s_%s", name, items[i]);
        snprintf(index, sizeof(index), "%d", i);
        SetEnvironmentVariableA(variable, index);
    }
    return 0;
}

int PosixNamespace(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (argc < 2) return enumerateEnvironment("XSH_NAMESPACE_");
    if (strcmp(argv[1], "-d") == 0) {
        for (int i = 2; i < argc; i++) {
            char marker[256];
            snprintf(marker, sizeof(marker), "XSH_NAMESPACE_%s", argv[i]);
            SetEnvironmentVariableA(marker, NULL);
        }
        return 0;
    }
    char marker[256];
    snprintf(marker, sizeof(marker), "XSH_NAMESPACE_%s", argv[1]);
    SetEnvironmentVariableA(marker, "1");
    return 0;
}

int PosixCoproc(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (argc < 2) return 2;
    int start = 1;
    char name[128] = "COPROC";
    if (strcmp(argv[1], "-n") == 0 && argc > 3) {
        snprintf(name, sizeof(name), "%s", argv[2]);
        start = 3;
    }
    char command[MAX_INPUT_BUFFER] = "";
    joinArguments(argv, start, command, sizeof(command));
    SECURITY_ATTRIBUTES security = {sizeof(security), NULL, TRUE};
    HANDLE parentWrite = NULL, childRead = NULL;
    HANDLE childWrite = NULL, parentRead = NULL;
    if (!CreatePipe(&childRead, &parentWrite, &security, 0) ||
        !CreatePipe(&parentRead, &childWrite, &security, 0)) return 1;
    ShellJob *job = spawnBackgroundJobHandles(ctx, command, childRead, childWrite,
                                              parentWrite, parentRead, true, name);
    CloseHandle(childRead);
    CloseHandle(childWrite);
    if (!job) return 1;
    char pid[32];
    snprintf(pid, sizeof(pid), "%lu", job->processId);
    SetEnvironmentVariableA(name, pid);
    char fdValue[32];
    snprintf(fdValue, sizeof(fdValue), "%d", job->inputFd);
    setArrayValue(name, "0", fdValue);
    snprintf(fdValue, sizeof(fdValue), "%d", job->outputFd);
    setArrayValue(name, "1", fdValue);
    char marker[256];
    snprintf(marker, sizeof(marker), "XSH_COPROC_%s_INPUT", name);
    snprintf(fdValue, sizeof(fdValue), "%d", job->inputFd);
    SetEnvironmentVariableA(marker, fdValue);
    snprintf(marker, sizeof(marker), "XSH_COPROC_%s_OUTPUT", name);
    snprintf(fdValue, sizeof(fdValue), "%d", job->outputFd);
    SetEnvironmentVariableA(marker, fdValue);
    return 0;
}

static bool regexTokenMatches(char token, const char *pattern, size_t *patternLength,
                              char value) {
    if (token == '.') {
        *patternLength = 1;
        return true;
    }
    if (token == '[') {
        const char *end = strchr(pattern + 1, ']');
        if (!end) return false;
        bool negate = pattern[1] == '^';
        bool matched = false;
        for (const char *p = pattern + 1 + (negate ? 1 : 0); p < end; p++) {
            if (p[1] == '-' && p + 2 < end) {
                if (value >= *p && value <= p[2]) matched = true;
                p += 2;
            } else if (value == *p) matched = true;
        }
        *patternLength = (size_t)(end - pattern + 1);
        return negate ? !matched : matched;
    }
    *patternLength = 1;
    if (token == '\\') {
        *patternLength = pattern[1] ? 2 : 1;
        token = pattern[1] ? pattern[1] : token;
    }
    return value == token;
}

static bool regexMatchAt(const char *pattern, const char *text,
                         size_t *captures, int *captureCount,
                         int *budget, int depth) {
    if (--*budget <= 0 || depth > 256) return false;
    if (!*pattern) {
        if (*captureCount < 32) captures[2 * *captureCount] = 0;
        return true;
    }
    if (*pattern == '$') return !*text;
    bool group = *pattern == '(';
    const char *token = pattern + (group ? 1 : 0);
    const char *groupEnd = group ? strchr(token, ')') : NULL;
    if (group && !groupEnd) return false;
    size_t tokenLength = 0;
    if (group) tokenLength = (size_t)(groupEnd - token);
    char quantifier = 0;
    const char *after = group ? groupEnd + 1 : NULL;
    if (!group) {
        regexTokenMatches(*token, token, &tokenLength, '\0');
        after = token + tokenLength;
    }
    if (*after == '*' || *after == '+' || *after == '?') quantifier = *after++;
    size_t available = strlen(text);
    size_t minimum = quantifier == '+' ? 1 : 0;
    if (!quantifier) {
        if (!*text) return false;
        if (group) {
            if (*captureCount < 32) {
                captures[2 * *captureCount] = (size_t)(text - text);
                captures[2 * *captureCount + 1] = 0;
            }
            for (size_t length = 1; length <= available; length++) {
                char sub[MAX_PATH], groupPattern[MAX_PATH];
                snprintf(sub, sizeof(sub), "%.*s", (int)length, text);
                snprintf(groupPattern, sizeof(groupPattern), "%.*s", (int)tokenLength, token);
                size_t ignored = 0;
                int ignoredCount = 0;
                int groupBudget = *budget;
                if (regexMatchAt(groupPattern, sub, &ignored, &ignoredCount,
                                 &groupBudget, depth + 1) &&
                    regexMatchAt(after, text + length, captures, captureCount,
                                 budget, depth + 1)) {
                    *budget = groupBudget;
                    if (*captureCount < 32) {
                        captures[2 * *captureCount + 1] = length;
                        (*captureCount)++;
                    }
                    return true;
                }
            }
            return false;
        }
        if (!regexTokenMatches(*token, token, &tokenLength, *text)) return false;
        return regexMatchAt(after, text + 1, captures, captureCount,
                            budget, depth + 1);
    }
    for (size_t length = available + 1; length-- > minimum;) {
        bool matched = true;
        for (size_t i = 0; i < length; i++) {
            if (!*text || (!group &&
                           !regexTokenMatches(*token, token, &tokenLength, text[i]))) {
                matched = false;
                break;
            }
        }
        if (quantifier == '?' && length > 1) matched = false;
        if (matched && regexMatchAt(after, text + length, captures, captureCount,
                                    budget, depth + 1)) {
            if (group && *captureCount < 32) {
                captures[2 * *captureCount] = 0;
                captures[2 * *captureCount + 1] = length;
                (*captureCount)++;
            }
            return true;
        }
    }
    return false;
}

bool regexSearchMatch(const char *pattern, const char *text,
                             char matches[][MAX_PATH], int *matchCount) {
    if (strlen(pattern) >= MAX_PATH || strlen(text) >= MAX_PATH) return false;
    const char *start = pattern;
    bool anchored = *pattern == '^';
    if (anchored) pattern++;
    for (const char *candidate = text;; candidate++) {
        size_t captures[64] = {0};
        int count = 0;
        int budget = 100000;
        if (regexMatchAt(pattern, candidate, captures, &count, &budget, 0)) {
            *matchCount = 1;
            snprintf(matches[0], MAX_PATH, "%s", candidate);
            for (int i = 0; i < count && i + 1 < 32; i++)
                snprintf(matches[i + 1], MAX_PATH, "%.*s",
                         (int)captures[2 * i + 1], candidate);
            *matchCount += count;
            return true;
        }
        if (anchored || !*candidate) break;
    }
    return start != pattern && false;
}

static int evalDoubleBracketAtom(ShellContext *ctx, char **argv, int start, int end) {
    if (start >= end) return 1;
    bool result = false;
    if (start + 2 < end) {
        const char *left = argv[start], *operator = argv[start + 1], *right = argv[start + 2];
        if (strcmp(operator, "==") == 0 || strcmp(operator, "=") == 0)
            result = PathMatchSpecA(left, right);
        else if (strcmp(operator, "!=") == 0) result = !PathMatchSpecA(left, right);
        else if (strcmp(operator, "=~") == 0) {
            char matches[32][MAX_PATH];
            int matchCount = 0;
            result = regexSearchMatch(right, left, matches, &matchCount);
            unsetArray("BASH_REMATCH");
            if (result) {
                const char *group = right;
                const char *text = left;
                int capture = 1;
                while ((group = strchr(group, '(')) != NULL) {
                    const char *close = strchr(group + 1, ')');
                    if (!close) break;
                    char groupPattern[MAX_PATH] = "";
                    size_t groupLength = (size_t)(close - group - 1);
                    if (groupLength >= sizeof(groupPattern)) break;
                    memcpy(groupPattern, group + 1, groupLength);
                    groupPattern[groupLength] = '\0';
                    const char *found = NULL;
                    size_t foundLength = 0;
                    if (groupPattern[0] == '[') {
                        const char *endBracket = strchr(groupPattern, ']');
                        bool digit = strstr(groupPattern, "0-9") != NULL;
                        bool plus = groupPattern[0] && groupPattern[groupLength - 1] == '+';
                        for (const char *cursor = text; *cursor; cursor++) {
                            bool valid = digit ? isdigit((unsigned char)*cursor) :
                                endBracket ? strchr(groupPattern, *cursor) != NULL :
                                      false;
                            if (!valid) continue;
                            found = cursor;
                            while (valid && *cursor) {
                                cursor++;
                                valid = digit ? isdigit((unsigned char)*cursor) :
                                    endBracket ? strchr(groupPattern, *cursor) != NULL : false;
                                foundLength++;
                            }
                            if (plus) break;
                        }
                    } else {
                        found = strstr(text, groupPattern);
                        foundLength = found ? strlen(groupPattern) : 0;
                    }
                    if (found) {
                        char value[MAX_PATH] = "";
                        snprintf(value, sizeof(value), "%.*s", (int)foundLength, found);
                        char index[16];
                        snprintf(index, sizeof(index), "%d", capture);
                        setArrayValue("BASH_REMATCH", index, value);
                        capture++;
                        text = found + foundLength;
                    }
                    group = close + 1;
                }
                for (int matchIndex = 0; matchIndex < matchCount; matchIndex++) {
                    char index[16];
                    snprintf(index, sizeof(index), "%d", matchIndex);
                    if (matchIndex == 0 || !getArrayValue("BASH_REMATCH", index, matches[matchIndex],
                                                          sizeof(matches[matchIndex])))
                        setArrayValue("BASH_REMATCH", index, matches[matchIndex]);
                }
            }
        }
        else if (strcmp(operator, "-eq") == 0) result = strtold(left, NULL) == strtold(right, NULL);
        else if (strcmp(operator, "-ne") == 0) result = strtold(left, NULL) != strtold(right, NULL);
        else if (strcmp(operator, "-lt") == 0) result = strtold(left, NULL) < strtold(right, NULL);
        else if (strcmp(operator, "-le") == 0) result = strtold(left, NULL) <= strtold(right, NULL);
        else if (strcmp(operator, "-gt") == 0) result = strtold(left, NULL) > strtold(right, NULL);
        else if (strcmp(operator, "-ge") == 0) result = strtold(left, NULL) >= strtold(right, NULL);
        else return evalTestAtom(ctx, end - start, argv + start);
    } else if (start + 1 < end) {
        return evalTestAtom(ctx, 2, argv + start);
    } else result = argv[start][0] != '\0';
    return result ? 0 : 1;
}

static int evalDoubleBracketOr(ShellContext *ctx, char **argv, int start, int end);

static int evalDoubleBracketPrimary(ShellContext *ctx, char **argv, int start, int end) {
    if (start >= end) return 1;
    if (strcmp(argv[start], "!") == 0) {
        int inner = evalDoubleBracketPrimary(ctx, argv, start + 1, end);
        return inner == 2 ? 2 : (inner == 0 ? 1 : 0);
    }
    if (strcmp(argv[start], "(") == 0 && end - 1 > start && strcmp(argv[end - 1], ")") == 0) {
        return evalDoubleBracketOr(ctx, argv, start + 1, end - 1);
    }
    return evalDoubleBracketAtom(ctx, argv, start, end);
}

static int evalDoubleBracketAnd(ShellContext *ctx, char **argv, int start, int end) {
    int depth = 0;
    for (int i = start; i < end; i++) {
        if (strcmp(argv[i], "(") == 0) depth++;
        else if (strcmp(argv[i], ")") == 0) depth--;
        else if (depth == 0 && i > start && i + 1 < end && strcmp(argv[i], "&&") == 0) {
            int left = evalDoubleBracketPrimary(ctx, argv, start, i);
            if (left != 0) return left;
            return evalDoubleBracketAnd(ctx, argv, i + 1, end);
        }
    }
    return evalDoubleBracketPrimary(ctx, argv, start, end);
}

static int evalDoubleBracketOr(ShellContext *ctx, char **argv, int start, int end) {
    int depth = 0;
    for (int i = start; i < end; i++) {
        if (strcmp(argv[i], "(") == 0) depth++;
        else if (strcmp(argv[i], ")") == 0) depth--;
        else if (depth == 0 && i > start && i + 1 < end && strcmp(argv[i], "||") == 0) {
            int left = evalDoubleBracketAnd(ctx, argv, start, i);
            if (left == 0) return 0;
            return evalDoubleBracketOr(ctx, argv, i + 1, end);
        }
    }
    return evalDoubleBracketAnd(ctx, argv, start, end);
}

int PosixDoubleBracket(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (argc > 1 && strcmp(argv[argc - 1], "]]") == 0) argc--;
    if (argc <= 1) return 1;
    return evalDoubleBracketOr(ctx, argv, 1, argc);
}

int PosixFunction(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)argc; (void)argv; (void)raw;
    fprintf(stderr, "function: syntax error: expected function name and body\n");
    return 2;
}

int PosixFc(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    bool list = false, execute = true, suppress = false;
    const char *old = NULL, *replacement = NULL, *first = NULL, *last = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-l") == 0) {
            list = true; execute = false;
        } else if (strcmp(argv[i], "-e") == 0 && i + 1 < argc) {
            (void)argv[++i];
        } else if (strcmp(argv[i], "-n") == 0) suppress = true;
        else if (strcmp(argv[i], "-r") == 0) {
            (void)0;
        } else if (strcmp(argv[i], "-s") == 0) execute = true;
        else if (argv[i][0] == '-' && strchr(argv[i], '=') == NULL) return 2;
        else if (strchr(argv[i], '=') && !old) {
            char *equals = strchr(argv[i], '=');
            *equals++ = '\0';
            old = argv[i]; replacement = equals;
        } else if (!first) first = argv[i];
        else if (!last) last = argv[i];
    }
    if (ctx->historyCount == 0) return 1;
    int start = ctx->historyCount - 1;
    int finish = start;
    if (first) {
        if (isdigit((unsigned char)first[0])) start = atoi(first) - 1;
        else {
            for (int i = ctx->historyCount - 1; i >= 0; i--)
                if (_strnicmp(ctx->history[i], first, strlen(first)) == 0) {
                    start = i;
                    break;
                }
        }
    }
    if (last) {
        if (isdigit((unsigned char)last[0])) finish = atoi(last) - 1;
        else {
            for (int i = ctx->historyCount - 1; i >= 0; i--)
                if (_strnicmp(ctx->history[i], last, strlen(last)) == 0) {
                    finish = i;
                    break;
                }
        }
    }
    if (start < 0) start += ctx->historyCount;
    if (finish < 0) finish += ctx->historyCount;
    int direction = start <= finish ? 1 : -1;
    int result = 0;
    for (int i = start; (direction > 0 ? i <= finish : i >= finish); i += direction) {
        if (i < 0 || i >= ctx->historyCount) continue;
        char command[MAX_INPUT_BUFFER];
        snprintf(command, sizeof(command), "%s", ctx->history[i]);
        if (old && replacement) {
            char replaced[MAX_INPUT_BUFFER] = "";
            const char *cursor = command;
            while (*cursor) {
                char *match = strstr(cursor, old);
                if (!match) {
                    appendText(replaced, sizeof(replaced), cursor);
                    break;
                }
                char before[MAX_INPUT_BUFFER] = "";
                memcpy(before, cursor, match - cursor);
                appendText(replaced, sizeof(replaced), before);
                appendText(replaced, sizeof(replaced), replacement);
                cursor = match + strlen(old);
            }
            snprintf(command, sizeof(command), "%s", replaced);
        }
        if (list) {
            if (suppress) printf("\t%s\n", command);
            else printf("%d\t%s\n", i + 1, command);
        } else if (execute) result = ctx->ExecuteLine(ctx, command);
    }
    return result;
}

int PosixCaller(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    int level = argc > 1 ? atoi(argv[1]) : 0;
    if (level >= ctx->functionDepth || !ctx->batch) return 1;
    printf("%d %s %s\n", level, ctx->batch->path,
           ctx->batch->path[0] ? ctx->batch->path : "main");
    return 0;
}

int PosixLogout(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)argc; (void)argv; (void)raw;
    ctx->running = false;
    return 0;
}

int PosixDirs(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    bool clear = false, numbers = false, vertical = false, physical = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-c") == 0) clear = true;
        else if (strcmp(argv[i], "-p") == 0) vertical = true;
        else if (strcmp(argv[i], "-v") == 0) numbers = vertical = true;
        else if (strcmp(argv[i], "-l") == 0) (void)physical;
        else if (_strnicmp(argv[i], "+", 1) == 0 || _strnicmp(argv[i], "-", 1) == 0)
            return 0;
    }
    if (clear) {
        ctx->directoryCount = 0;
        return 0;
    }
    char path[MAX_PATH];
    toPosixPath(ctx, ctx->currentDirectory, path, sizeof(path));
    if (numbers) printf(" 0  %s", path);
    else printf("%s", path);
    for (int i = ctx->directoryCount - 1; i >= 0; i--) {
        char old[MAX_PATH];
        toPosixPath(ctx, ctx->directories[i], old, sizeof(old));
        if (vertical) printf("\n");
        else putchar(' ');
        if (numbers) printf("%2d  ", ctx->directoryCount - i);
        printf("%s", old);
    }
    putchar('\n');
    return 0;
}

int PosixPushd(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (argc > 1 && (argv[1][0] == '+' || argv[1][0] == '-')) {
        int target = atoi(argv[1] + 1);
        if (target < 0 || target >= ctx->directoryCount) return 1;
        char destination[MAX_PATH];
        snprintf(destination, sizeof(destination), "%s", ctx->directories[target]);
        memmove(ctx->directories + target, ctx->directories + target + 1,
                (ctx->directoryCount - target - 1) * sizeof(ctx->directories[0]));
        ctx->directoryCount--;
        if (!SetCurrentDirectoryA(destination)) return 1;
        updateCurrentDirectory(ctx);
    } else {
        const char *target = argc > 1 ? argv[1] : ctx->homePath;
        char windows[MAX_PATH];
        toWindowsPath(ctx, target, windows, sizeof(windows));
        if (!SetCurrentDirectoryA(windows)) return 1;
        if (ctx->directoryCount < MAX_DIRECTORY_STACK) {
            snprintf(ctx->directories[ctx->directoryCount++], MAX_PATH, "%s",
                     ctx->currentDirectory);
        }
        updateCurrentDirectory(ctx);
    }
    return PosixDirs(ctx, 1, (char *[]){argv[0], NULL}, "");
}

int PosixPopd(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (ctx->directoryCount == 0) return 1;
    int selected = ctx->directoryCount - 1;
    if (argc > 1 && argv[1][0] == '+') selected = atoi(argv[1] + 1);
    if (selected < 0 || selected >= ctx->directoryCount) return 1;
    if (!SetCurrentDirectoryA(ctx->directories[selected])) return 1;
    memmove(ctx->directories + selected, ctx->directories + selected + 1,
            (ctx->directoryCount - selected - 1) * sizeof(ctx->directories[0]));
    ctx->directoryCount--;
    updateCurrentDirectory(ctx);
    return PosixDirs(ctx, 1, (char *[]){argv[0], NULL}, "");
}

int PosixSuspend(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (argc > 1 && strcmp(argv[1], "-f") != 0) return 2;
    printf("\n[%lu] Stopped  %s\n", GetCurrentProcessId(),
           argc > 1 ? "xsh -f" : "xsh");
    printf("Press any key to resume.\n");
    fflush(stdout);
    _getwch();
    ctx->lastExitCode = 0;
    return 0;
}

int PosixEnable(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    bool disable = false, display = false, all = false;
    int start = 1;
    for (; start < argc && argv[start][0] == '-'; start++) {
        if (strcmp(argv[start], "-n") == 0) disable = true;
        else if (strcmp(argv[start], "-p") == 0) display = true;
        else if (strcmp(argv[start], "-a") == 0) all = true;
        else if (strcmp(argv[start], "-f") == 0 && start + 1 < argc) {
            char **arguments = argv + start + 1;
            int loaded = ExecutePosixScript(ctx, arguments[0], 1, arguments);
            if (loaded != 0) return loaded;
            return 0;
        }
        else if (strcmp(argv[start], "-s") == 0) (void)0;
    }
    for (Command *command = g_PosixCommands; command->name; command++) {
        bool selected = all || display || start >= argc;
        for (int i = start; i < argc; i++)
            if (strcmp(argv[i], command->name) == 0) selected = true;
        if (selected) {
            char marker[256];
            snprintf(marker, sizeof(marker), "XSH_DISABLED_%s", command->name);
            if (!display) SetEnvironmentVariableA(marker, disable ? "1" : NULL);
            else {
                char disabled[8] = "";
                printf("enable -%c %s\n",
                       getEnvironmentValue(marker, disabled, sizeof(disabled)) ? 'n' : 'a',
                       command->name);
            }
        }
    }
    return 0;
}


int PosixHash(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    bool list = false, remove = false, path = false, clear = false;
    int start = 1;
    for (; start < argc && argv[start][0] == '-'; start++) {
        if (strcmp(argv[start], "-l") == 0) list = true;
        else if (strcmp(argv[start], "-r") == 0) clear = remove = true;
        else if (strcmp(argv[start], "-d") == 0) remove = true;
        else if (strcmp(argv[start], "-t") == 0) path = true;
        else if (strcmp(argv[start], "-p") == 0 && start + 1 < argc) {
            start++;
        }
    }
    if (clear || argc == 1) {
        enumerateEnvironment("XSH_HASH_");
        if (clear) {
            LPCH environment = GetEnvironmentStringsA();
            if (environment) {
                for (LPCH item = environment; *item; item += strlen(item) + 1) {
                    if (_strnicmp(item, "XSH_HASH_", 9) == 0) {
                        char copy[MAX_PATH];
                        char *equals = strchr(item, '=');
                        if (equals) {
                            size_t length = (size_t)(equals - item);
                            if (length < sizeof(copy)) {
                                memcpy(copy, item, length);
                                copy[length] = '\0';
                                SetEnvironmentVariableA(copy, NULL);
                            }
                        }
                    }
                }
                FreeEnvironmentStringsA(environment);
            }
        }
    }
    for (int i = start; i < argc; i++) {
        char variable[MAX_PATH];
        snprintf(variable, sizeof(variable), "XSH_HASH_%s", argv[i]);
        if (remove) SetEnvironmentVariableA(variable, NULL);
        else {
            char resolved[MAX_PATH] = "";
            char cached[MAX_PATH] = "";
            if (getEnvironmentValue(variable, cached, sizeof(cached)))
                snprintf(resolved, sizeof(resolved), "%s", cached);
            else SearchPathA(NULL, argv[i], ".exe", sizeof(resolved), resolved, NULL);
            SetEnvironmentVariableA(variable, resolved);
            if (list) printf("%s=%s\n", argv[i], resolved);
            else if (path && resolved[0]) printf("%s\n", resolved);
        }
    }
    return 0;
}

int PosixTrap(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    static const struct {
        const char *name;
        int value;
    } signals[] = {
        {"EXIT", 0}, {"HUP", 1}, {"INT", 2}, {"QUIT", 3}, {"ABRT", 6},
        {"KILL", 9}, {"ALRM", 14}, {"TERM", 15}, {"CHLD", 17},
        {"CONT", 18}, {"STOP", 19}, {"TSTP", 20}, {NULL, 0}
    };
    if (argc == 1 || (argc == 2 && strcmp(argv[1], "-p") == 0)) {
        for (int i = 0; signals[i].name; i++)
            if (ctx->trapCommands[signals[i].value][0])
                printf("trap -- '%s' %s\n",
                       ctx->trapCommands[signals[i].value], signals[i].name);
        return 0;
    }
    if (argc < 3) return 2;
    char command[MAX_INPUT_BUFFER] = "";
    snprintf(command, sizeof(command), "%s", argv[1]);
    for (int i = 2; i < argc; i++) {
        int signal = -1;
        if (isdigit((unsigned char)argv[i][0])) signal = atoi(argv[i]);
        else for (int s = 0; signals[s].name; s++)
            if (_stricmp(argv[i], signals[s].name) == 0) {
                signal = signals[s].value;
                break;
            }
        if (signal < 0 || signal > 31) return 2;
        if (signal == 9 || signal == 19) continue;
        snprintf(ctx->trapCommands[signal], MAX_INPUT_BUFFER, "%s",
                 strcmp(command, "-") == 0 ? "" : command);
    }
    return 0;
}

int PosixUlimit(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    bool set = false, hard = false, soft = false, all = false, allSoft = false;
    char resource = 'f';
    int start = 1;
    for (; start < argc && argv[start][0] == '-'; start++) {
        for (char *option = argv[start] + 1; *option; option++) {
            if (*option == 'H') hard = true;
            else if (*option == 'S') soft = true;
            else if (*option == 'a') all = true;
            else if (*option == 'n' || *option == 'f' || *option == 'd' ||
                     *option == 's' || *option == 'v' || *option == 'm' ||
                     *option == 'c' || *option == 'l' || *option == 't' ||
                     *option == 'u' || *option == 'p') resource = *option;
        }
    }
    static const char *names[] = {
        "core file size", "data seg size", "scheduling priority",
        "file size", "pending signals", "max locked memory",
        "max memory size", "open files", "pipe size",
        "POSIX message queues", "real-time priority",
        "stack size", "cpu time", "max user processes",
        "virtual memory", "file locks"
    };
    if (start < argc) set = true;
    if (all || allSoft) {
        for (int i = 0; i < (int)(sizeof(names) / sizeof(names[0])); i++)
            printf("%-28s unlimited\n", names[i]);
        return 0;
    }
    if (set) {
        char variable[32];
        snprintf(variable, sizeof(variable), "XSH_ULIMIT_%c_%c", resource,
                 hard ? 'H' : 'S');
        if (_stricmp(argv[start], "unlimited") == 0) argv[start] = (char *)"unlimited";
        SetEnvironmentVariableA(variable, argv[start]);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {0};
        DWORD limitFlags = 0;
        unsigned long long limit = strtoull(argv[start], NULL, 10);
        if (_stricmp(argv[start], "unlimited") != 0) {
            switch (resource) {
                case 'u':
                    limits.BasicLimitInformation.ActiveProcessLimit = (DWORD)limit;
                    limitFlags = JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
                    break;
                case 'v':
                case 'm':
                    limits.ProcessMemoryLimit = limit > 1ULL << 30 ? limit : limit * 1024;
                    limitFlags = JOB_OBJECT_LIMIT_PROCESS_MEMORY;
                    break;
                case 't':
                    limits.BasicLimitInformation.PerProcessUserTimeLimit.QuadPart =
                        (LONGLONG)limit * 10000000LL;
                    limitFlags = JOB_OBJECT_LIMIT_PROCESS_TIME;
                    break;
                default:
                    break;
            }
            if (ctx->windowsJob && limitFlags) {
                limits.BasicLimitInformation.LimitFlags = limitFlags;
                SetInformationJobObject(ctx->windowsJob, JobObjectExtendedLimitInformation,
                                        &limits, sizeof(limits));
            }
        }
    }
    const char *title = "file size";
    char variable[32], value[64] = "unlimited";
    switch (resource) {
        case 'n': title = "open files"; break;
        case 'd': title = "data seg size"; break;
        case 's': title = "stack size"; break;
        case 't': title = "cpu time"; break;
        case 'u': title = "max user processes"; break;
        case 'v': title = "virtual memory"; break;
        case 'm': title = "max memory size"; break;
        case 'c': title = "core file size"; break;
        case 'p': title = "pipe size"; break;
        default: break;
    }
    snprintf(variable, sizeof(variable), "XSH_ULIMIT_%c_%c", resource, hard ? 'H' : 'S');
    getEnvironmentValue(variable, value, sizeof(value));
    if (!soft && !hard && !set) printf("%s\n", value);
    else if (!set) printf("%-28s %s\n", title, value);
    return 0;
}


int PosixUmask(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    int previous = 0;
    int ignored = 0;
    if (_umask_s(0, &previous) != 0) return 1;
    _umask_s(previous, &ignored);
    if (argc == 1) {
        printf("%04o\n", previous);
        return 0;
    }
    if (strcmp(argv[1], "-S") == 0) {
        printf("u=rwx,g=%c%c%c,o=%c%c%c\n",
               previous & 040 ? '-' : 'r', previous & 020 ? '-' : 'w', previous & 010 ? '-' : 'x',
               previous & 004 ? '-' : 'r', previous & 002 ? '-' : 'w', previous & 001 ? '-' : 'x');
        return 0;
    }
    char *end = NULL;
    long value = strtol(argv[argc - 1], &end, 8);
    if (*end || value < 0 || value > 0777) return 1;
    _umask_s((int)value, &ignored);
    return 0;
}

int PosixHelp(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (argc > 1) {
        for (Command *command = g_PosixCommands; command->name; command++) {
            if (strcmp(command->name, argv[1]) == 0) {
                printf("%s\n\n%s\n", command->description, command->syntax);
                return 0;
            }
        }
        fprintf(stderr, "help: %s: no help topics match\n", argv[1]);
        return 1;
    }
    printf("CrossShell POSIX/KSH mode %s\n\n", CROSSSHELL_VERSION);
    for (Command *command = g_PosixCommands; command->name; command++)
        printf("%-12s %s\n", command->name, command->description);
    return 0;
}

int PosixMount(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (argc == 1) {
        for (int i = 0; i < ctx->mountCount; i++)
            printf("%s on %s\n", ctx->mounts[i].native,
                   ctx->mounts[i].logical);
        return 0;
    }
    if (argc != 3) {
        fprintf(stderr, "mount: usage: mount [posix-path windows-path]\n");
        return 2;
    }
    char logical[MAX_PATH];
    if (!normalizePosixMountName(argv[1], logical, sizeof(logical))) {
        fprintf(stderr, "mount: %s: mount name must begin with '/'\n", argv[1]);
        return 2;
    }
    setPosixMount(ctx, argv[1], argv[2]);
    for (int i = 0; i < ctx->mountCount; i++)
        if (_stricmp(ctx->mounts[i].logical, logical) == 0) return 0;
    fprintf(stderr, "mount: %s: invalid or inaccessible target\n", argv[2]);
    return 1;
}

Command g_PosixCommands[] = {
    {":", "Do nothing successfully", ":", PosixColon},
    {"true", "Return a successful status", "true", PosixTrue},
    {"false", "Return an unsuccessful status", "false", PosixFalse},
    {"exit", "Exit the shell", "exit [status]", PosixExit},
    {"cd", "Change the working directory", "cd [-L|-P] [-e] [directory]", PosixCd},
    {"pwd", "Print the working directory", "pwd [-L|-P]", PosixPwd},
    {"echo", "Write arguments", "echo [-neE] [arguments]", PosixEcho},
    {"print", "Write arguments using KSH semantics", "print [-nprsu] [arguments]", PosixPrint},
    {"printf", "Format and print data", "printf [-v var] format [arguments]", PosixPrintf},
    {"export", "Mark variables for export", "export [-np] [name[=value] ...]", PosixExport},
    {"readonly", "Mark variables read-only", "readonly [-p] [name[=value] ...]", PosixReadonly},
    {"unset", "Unset variables or functions", "unset [-fv] [name ...]", PosixUnset},
    {"set", "Set shell options or display variables", "set [-+abefhkmnptuvxBCEHPT] [-o option] [argument ...]", PosixSet},
    {"typeset", "Declare variables and attributes", "typeset [-aAfgilLprtux] [name[=value] ...]", PosixTypeset},
    {"declare", "Declare variables and attributes", "declare [-aAfgilLprtux] [name[=value] ...]", PosixTypeset},
    {"integer", "Declare integer variables", "integer [typeset-qualifiers] name ...", PosixInteger},
    {"float", "Declare floating variables", "float [typeset-qualifiers] name ...", PosixFloat},
    {"nameref", "Declare name references", "nameref [typeset-qualifiers] name=value ...", PosixNameref},
    {"compound", "Declare compound variables", "compound [typeset-qualifiers] name ...", PosixCompound},
    {"let", "Evaluate arithmetic expressions", "let expression ...", PosixLet},
    {"test", "Evaluate a conditional expression", "test expression", PosixTest},
    {"[", "Evaluate a conditional expression", "[ expression ]", PosixTest},
    {"read", "Read a line from standard input", "read [-ers] [-p prompt] [-n N] [-d delim] [name ...]", PosixRead},
    {"alias", "Define or display aliases", "alias [-p] [name[=value] ...]", PosixAlias},
    {"unalias", "Remove alias definitions", "unalias [-a] name ...", PosixUnalias},
    {"type", "Describe a command", "type [-apPt] name ...", PosixType},
    {"whence", "Describe a command", "whence [-apv] name ...", PosixType},
    {"command", "Run a command bypassing functions", "command [-pVv] command [arguments]", PosixCommand},
    {"builtin", "Execute a shell built-in", "builtin [shell-builtin] [arguments]", PosixBuiltin},
    {"break", "Exit from a for, while, until, or select loop", "break [n]", PosixBreak},
    {"continue", "Resume the next loop iteration", "continue [n]", PosixContinue},
    {"return", "Return from a shell function", "return [status]", PosixReturn},
    {"exec", "Replace the shell with a command", "exec [-cl] [-a name] [command [arguments]]", PosixExec},
    {"shift", "Shift positional parameters", "shift [n]", PosixShift},
    {"function", "Define a KSH function", "function name { commands; }", PosixFunction},
    {"functions", "List shell functions", "functions", PosixFunctions},
    {"autoload", "Autoload shell functions", "autoload [-X] name ...", PosixAutoload},
    {"local", "Declare function-local variables", "local [-aAirx] [name[=value] ...]", PosixLocal},
    {"sleep", "Delay for a specified time", "sleep seconds[s|m|h|d]", PosixSleep},
    {"time", "Time command execution", "time [-p] command [arguments]", PosixTime},
    {"compgen", "Generate completion candidates", "compgen [-abcdefgjkuvW] [word]", PosixCompgen},
    {"discipline", "Register variable discipline functions", "discipline variable operation function", PosixDiscipline},
    {"deprecate", "Mark built-ins as deprecated", "deprecate [name ...]", PosixDeprecate},
    {"complete", "Specify completion behavior", "complete [-pr] [-A action] [-F function] [-W words] name ...", PosixComplete},
    {"compopt", "Modify completion options", "compopt [-DE] [-o option] [+o option]", PosixCompopt},
    {"bind", "Set readline key bindings", "bind [-lpsqv] [-x string] [keyseq:function]", PosixBind},
    {"enum", "Declare an enumeration", "enum name=(value ...)", PosixEnum},
    {"namespace", "Declare or display a KSH namespace", "namespace [-d] name ...", PosixNamespace},
    {"coproc", "Run a command as a coprocess", "coproc [name] command [arguments]", PosixCoproc},
    {"[[", "Evaluate an extended conditional expression", "[[ expression ]]", PosixDoubleBracket},
    {"eval", "Evaluate arguments as a command", "eval [arguments]", PosixEval},
    {"getopts", "Parse positional parameters", "getopts optstring name [arguments]", PosixGetopts},
    {"hash", "Remember or display command locations", "hash [-dlpr] [-t] [name ...]", PosixHash},
    {"trap", "Set command traps for signals", "trap [-lp] [[command] signal ...]", PosixTrap},
    {"ulimit", "Display or set process limits", "ulimit [-HSacdfilmnpqrstuvx] [limit]", PosixUlimit},
    {"fc", "List or re-execute history entries", "fc [-e editor] [-lnr] [-s [old=new]] [first [last]]", PosixFc},
    {"r", "Re-execute the previous or specified command", "r [number|string]", PosixR},
    {"caller", "Display the current function call stack", "caller [expression]", PosixCaller},
    {"enable", "Enable or disable shell built-ins", "enable [-a] [-dnps] [-f filename] [name ...]", PosixEnable},
    {"logout", "Exit a login shell", "logout", PosixLogout},
    {"dirs", "Display the directory stack", "dirs [-clpv] [+n] [-n]", PosixDirs},
    {"pushd", "Add a directory to the stack", "pushd [directory | +n | -n]", PosixPushd},
    {"popd", "Remove a directory from the stack", "popd [-n] [+n]", PosixPopd},
    {"suspend", "Suspend shell execution", "suspend [-f]", PosixSuspend},
    {"mapfile", "Read lines into an indexed array", "mapfile [-d delim] [-n count] [-O origin] [-s count] array", PosixReadArray},
    {"readarray", "Read lines into an indexed array", "readarray [-d delim] [-n count] [-O origin] [-s count] array", PosixReadArray},
    {".", "Read and execute commands from a file", ". filename [arguments]", PosixSource},
    {"source", "Read and execute commands from a file", "source filename [arguments]", PosixSource},
    {"history", "Display and modify command history", "history [-acdnprsw] [n]", PosixHistory},
    {"shopt", "Set Bash shell filename-generation options", "shopt [-pqsu] [-o] [option ...]", PosixShopt},
    {"jobs", "Display active jobs", "jobs [-lnprs] [jobspec ...]", PosixJobs},
    {"fg", "Move a job to the foreground", "fg [jobspec]", PosixFg},
    {"bg", "Continue jobs in the background", "bg [jobspec ...]", PosixBg},
    {"wait", "Wait for jobs to complete", "wait [-n] [-p var] [jobspec ...]", PosixWait},
    {"disown", "Remove jobs from the job table", "disown [-arsh] [jobspec ...]", PosixDisown},
    {"kill", "Send a signal to a job or process", "kill [-s signal | -signal] pid | jobspec ...", PosixKill},
    {"times", "Display process times", "times", PosixTimes},
    {"umask", "Display or set the file creation mask", "umask [-pS] [mask]", PosixUmask},
    {"mount", "Display or add POSIX path mappings", "mount [logical-path windows-path]", PosixMount},
    {"help", "Display POSIX/KSH built-in help", "help [builtin]", PosixHelp},
    {NULL, NULL, NULL, NULL}
};

