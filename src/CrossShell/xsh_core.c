#include "xsh_internal.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool windowsVersion(DWORD *major, DWORD *minor, DWORD *build) {
    typedef LONG (WINAPI *RtlGetVersionFunction)(RTL_OSVERSIONINFOW *);
    HMODULE ntdll = GetModuleHandleA("ntdll.dll");
    RtlGetVersionFunction getVersion = ntdll
        ? (RtlGetVersionFunction)GetProcAddress(ntdll, "RtlGetVersion")
        : NULL;
    RTL_OSVERSIONINFOW info = {0};
    info.dwOSVersionInfoSize = sizeof(info);
    if (!getVersion || getVersion(&info) != 0) return false;
    *major = info.dwMajorVersion;
    *minor = info.dwMinorVersion;
    *build = info.dwBuildNumber;
    return true;
}

bool appendText(char *out, size_t outSize, const char *text) {
    size_t used = strlen(out);
    size_t length = strlen(text);
    if (used + length >= outSize) return false;
    memcpy(out + used, text, length + 1);
    return true;
}

char *trim(char *text) {
    while (*text && isspace((unsigned char)*text)) text++;
    char *end = text + strlen(text);
    while (end > text && isspace((unsigned char)end[-1])) *--end = '\0';
    return text;
}

bool xshUtf8ToWide(const char *utf8, WCHAR *wide, int wideCount) {
    if (!utf8 || !wide || wideCount <= 0) return false;
    if (!utf8[0]) {
        wide[0] = L'\0';
        return true;
    }
    int len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                  utf8, -1, wide, wideCount);
    if (len > 0) return true;
    return MultiByteToWideChar(CP_ACP, 0, utf8, -1, wide, wideCount) > 0;
}

bool xshWideToUtf8(const WCHAR *wide, char *utf8, int utf8Count) {
    if (!wide || !utf8 || utf8Count <= 0) return false;
    if (!wide[0]) {
        utf8[0] = '\0';
        return true;
    }
    return WideCharToMultiByte(CP_UTF8, 0, wide, -1,
                               utf8, utf8Count, NULL, NULL) > 0;
}

bool fileExists(const char *path) {
    WCHAR widePath[MAX_PATH * 2];
    if (!xshUtf8ToWide(path, widePath, (int)(sizeof(widePath) / sizeof(widePath[0]))))
        return false;
    DWORD attributes = GetFileAttributesW(widePath);
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

bool makeHomePath(char *out, size_t outSize, const char *home, const char *name) {
    return snprintf(out, outSize, "%s\\%s", home, name) > 0;
}

ShellMode loadConfiguredMode(const char *configPath) {
    FILE *file = NULL;
    if (fopen_s(&file, configPath, "r") != 0) return SHELL_MODE_CMD;
    char line[512];
    bool shellSection = false;
    ShellMode mode = SHELL_MODE_CMD;
    while (fgets(line, sizeof(line), file)) {
        char *value = trim(line);
        value[strcspn(value, "\r\n")] = '\0';
        if (!*value || *value == '#' || *value == ';') continue;
        if (*value == '[') {
            shellSection = _stricmp(value, "[shell]") == 0;
            continue;
        }

        if (!shellSection) continue;
        char *equals = strchr(value, '=');
        if (!equals) continue;
        *equals++ = '\0';
        if (_stricmp(trim(value), "mode") == 0) {
            char *selected = trim(equals);
            mode = _stricmp(selected, "posix") == 0 ? SHELL_MODE_POSIX : SHELL_MODE_CMD;
        }
    }
    fclose(file);
    return mode;
}

bool configuredBoolean(const char *configPath, const char *section,
                              const char *key, bool defaultValue) {
    FILE *file = NULL;
    if (fopen_s(&file, configPath, "r") != 0) return defaultValue;
    char line[512], wanted[128];
    snprintf(wanted, sizeof(wanted), "[%s]", section);
    bool active = false, result = defaultValue;
    while (fgets(line, sizeof(line), file)) {
        char *value = trim(line);
        value[strcspn(value, "\r\n")] = '\0';
        if (*value == '[') {
            active = _stricmp(value, wanted) == 0;
            continue;
        }
        if (!active) continue;
        char *equals = strchr(value, '=');
        if (!equals) continue;
        *equals++ = '\0';
        if (_stricmp(trim(value), key) != 0) continue;
        result = _stricmp(trim(equals), "true") == 0 ||
                 _stricmp(trim(equals), "1") == 0 ||
                 _stricmp(trim(equals), "yes") == 0;
    }
    fclose(file);
    return result;
}

bool ensureUserFile(const char *path, const char *contents) {
    if (fileExists(path)) return true;
    FILE *file = NULL;
    if (fopen_s(&file, path, "w") != 0) return false;
    fputs(contents, file);
    fclose(file);
    return true;
}

void ensureConfigSection(const char *path, const char *section,
                                const char *contents) {
    FILE *file = NULL;
    if (fopen_s(&file, path, "r") != 0) return;
    char line[512];
    bool found = false;
    while (fgets(line, sizeof(line), file)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (_stricmp(trim(line), section) == 0) {
            found = true;
            break;
        }
    }
    fclose(file);
    if (found) return;
    if (fopen_s(&file, path, "a") == 0) {
        fprintf(file, "\n%s\n%s", section, contents);
        fclose(file);
    }
}

void loadHistory(ShellContext *ctx) {
    FILE *file = NULL;
    if (fopen_s(&file, ctx->historyPath, "r") != 0) return;
    char line[MAX_INPUT_BUFFER];
    while (fgets(line, sizeof(line), file) && ctx->historyCount < MAX_HISTORY) {
        line[strcspn(line, "\r\n")] = '\0';
        if (line[0]) ctx->history[ctx->historyCount++] = _strdup(line);
    }
    fclose(file);
}

void appendHistory(ShellContext *ctx, const char *line) {
    if (!line[0]) return;
    if (ctx->historyCount > 0 && strcmp(ctx->history[ctx->historyCount - 1], line) == 0)
        return;
    if (ctx->historyCount == MAX_HISTORY) {
        free(ctx->history[0]);
        memmove(ctx->history, ctx->history + 1, (MAX_HISTORY - 1) * sizeof(ctx->history[0]));
        ctx->historyCount--;
    }
    ctx->history[ctx->historyCount++] = _strdup(line);
    FILE *file = NULL;
    if (fopen_s(&file, ctx->historyPath, "w") == 0) {
        for (int i = 0; i < ctx->historyCount; i++) fprintf(file, "%s\n", ctx->history[i]);
        fclose(file);
    }
}

char *stripQuotes(char *text) {
    size_t length = strlen(text);
    if (length >= 2 && text[0] == '"' && text[length - 1] == '"') {
        text[length - 1] = '\0';
        return text + 1;
    }
    return text;
}


void joinArguments(char **argv, int start, char *out, size_t outSize) {
    out[0] = '\0';
    for (int i = start; argv[i]; i++) {
        if (i != start) appendText(out, outSize, " ");
        appendText(out, outSize, argv[i]);
    }
}

bool parseHexDigit(char c, int *value) {
    if (c >= '0' && c <= '9') {
        *value = c - '0';
        return true;
    }
    c = (char)toupper((unsigned char)c);
    if (c >= 'A' && c <= 'F') {
        *value = c - 'A' + 10;
        return true;
    }
    return false;
}


bool commandNeedsHelp(int argc, char **argv) {
    return argc >= 2 && _stricmp(argv[1], "/?") == 0;
}

int printSyntaxError(const char *command) {
    (void)command;
    fprintf(stderr, "The syntax of the command is incorrect.\n");
    return 1;
}


int printWin32Error(const char *operation, const char *path, DWORD error) {
    if (error == 2 || error == 3) {
        fprintf(stderr, "The system cannot find the %s specified.\n",
                error == 3 ? "path" : "file");
    } else if (error == ERROR_ACCESS_DENIED) {
        fprintf(stderr, "Access is denied.\n");
    } else {
        LPSTR message = NULL;
        FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM,
                       NULL, error, 0, (LPSTR)&message, 0, NULL);
        fprintf(stderr, "%s%s%s", operation ? operation : "", path ? " " : "",
                path ? path : "");
        fprintf(stderr, "%s%s", operation || path ? ": " : "",
                message ? message : "The operation failed.\n");
        if (message) LocalFree(message);
    }
    return 1;
}


void clearConsole(void) {
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (!GetConsoleScreenBufferInfo(output, &info)) return;
    DWORD count = (DWORD)info.dwSize.X * (DWORD)info.dwSize.Y;
    COORD origin = {0, 0};
    DWORD written;
    FillConsoleOutputCharacterA(output, ' ', count, origin, &written);
    FillConsoleOutputAttribute(output, info.wAttributes, count, origin, &written);
    SetConsoleCursorPosition(output, origin);
}


bool readFileBytes(const char *path, BYTE **data, DWORD *size) {
    WCHAR widePath[MAX_PATH * 2];
    if (!xshUtf8ToWide(path, widePath, (int)(sizeof(widePath) / sizeof(widePath[0]))))
        return false;
    HANDLE file = CreateFileW(widePath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return false;
    *size = GetFileSize(file, NULL);
    *data = malloc(*size ? *size : 1);
    DWORD read = 0;
    BOOL result = *data ? ReadFile(file, *data, *size, &read, NULL) : FALSE;
    CloseHandle(file);
    *size = read;
    return result != 0;
}


int openFileUtf8(FILE **file, const char *path, const char *mode) {
    WCHAR widePath[MAX_PATH * 2];
    WCHAR wideMode[8];
    UINT codePage = CP_UTF8;
    int wideLength = MultiByteToWideChar(codePage, MB_ERR_INVALID_CHARS,
                                        path, -1, widePath,
                                        (int)(sizeof(widePath) /
                                              sizeof(widePath[0])));
    if (!wideLength) {
        codePage = CP_ACP;
        wideLength = MultiByteToWideChar(codePage, 0, path, -1, widePath,
                                        (int)(sizeof(widePath) /
                                              sizeof(widePath[0])));
    }
    if (!wideLength ||
        !MultiByteToWideChar(CP_ACP, 0, mode, -1, wideMode,
                             (int)(sizeof(wideMode) / sizeof(wideMode[0]))))
        return EINVAL;
    return _wfopen_s(file, widePath, wideMode);
}

