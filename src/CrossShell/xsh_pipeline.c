#include "xsh_pipeline.h"

#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "xsh_parser.h"
#include "xsh_process.h"
#include "xsh_internal.h"

static bool findRedirection(const char *line, int *kind, size_t *position,
                            char **fileStart, int *sourceDescriptor) {
    bool singleQuote = false;
    bool doubleQuote = false;
    for (const char *p = line; *p; p++) {
        if (*p == '\\' && !singleQuote && p[1]) {
            p++;
            continue;
        }
        if (*p == '\'' && !doubleQuote) {
            singleQuote = !singleQuote;
            continue;
        }
        if (*p == '"' && !singleQuote && !xshCommandCharacterEscaped(line, p)) {
            doubleQuote = !doubleQuote;
            continue;
        }
        if (singleQuote || doubleQuote || (*p != '>' && *p != '<')) continue;
        if (xshCommandCharacterEscaped(line, p) || p[1] == '(') continue;
        int descriptor = *p == '<' ? 0 : 1;
        const char *operatorStart = p;
        if (p > line && isdigit((unsigned char)p[-1])) {
            const char *digitStart = p - 1;
            while (digitStart > line && isdigit((unsigned char)digitStart[-1]))
                digitStart--;
            descriptor = atoi(digitStart);
            if ((digitStart == line || isspace((unsigned char)digitStart[-1]) ||
                 digitStart[-1] == '(' || digitStart[-1] == '&' ||
                 digitStart[-1] == '|') && descriptor <= 9)
                operatorStart = digitStart;
        }
        int type = *p == '<' ? 1 : 2;
        if (*p == '<' && p[1] == '>') type = 4;
        else if (*p == '>' && p[1] == '>') type = 3;
        else if (*p == '>' && p[1] == '|') type = 5;
        *kind = type;
        *position = (size_t)(operatorStart - line);
        *sourceDescriptor = descriptor;
        if (p[1] == '>' || (*p == '>' && p[1] == '|') || (*p == '<' && p[1] == '>')) p++;
        p++;
        while (*p == ' ' || *p == '\t') p++;
        *fileStart = (char *)p;
        return true;
    }
    return false;
}

static int invalidDescriptor(int descriptor) {
    fprintf(stderr, "xsh: invalid file descriptor: %d\n", descriptor);
    return 1;
}

static void syncWin32StdHandle(int fd) {
    if (fd < 0 || fd > 2) return;
    intptr_t osf = _get_osfhandle(fd);
    if (osf == -1) return;
    SetHandleInformation((HANDLE)osf, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    DWORD stdId = fd == 0 ? STD_INPUT_HANDLE
                          : (fd == 1 ? STD_OUTPUT_HANDLE : STD_ERROR_HANDLE);
    SetStdHandle(stdId, (HANDLE)osf);
}

typedef struct VirtualDeviceStream {
    HANDLE writePipe;
    bool randomBytes;
} VirtualDeviceStream;

static DWORD WINAPI virtualDeviceWriterThread(void *opaque) {
    VirtualDeviceStream *stream = (VirtualDeviceStream *)opaque;
    HANDLE pipe = stream->writePipe;
    bool isRandom = stream->randomBytes;
    free(stream);
    typedef BOOLEAN (WINAPI *RtlGenRandomFn)(PVOID, ULONG);
    HMODULE advapi = isRandom ? GetModuleHandleA("advapi32.dll") : NULL;
    RtlGenRandomFn genRandom = advapi
        ? (RtlGenRandomFn)GetProcAddress(advapi, "SystemFunction036") : NULL;
    BYTE buffer[4096];
    if (!isRandom) ZeroMemory(buffer, sizeof(buffer));
    for (;;) {
        if (isRandom) {
            if (genRandom) genRandom(buffer, sizeof(buffer));
            else {
                for (size_t i = 0; i < sizeof(buffer); i++) buffer[i] = (BYTE)(rand() & 0xFF);
            }
        }
        DWORD written = 0;
        if (!WriteFile(pipe, buffer, sizeof(buffer), &written, NULL) || written == 0)
            break;
    }
    CloseHandle(pipe);
    return 0;
}

static int openVirtualDeviceFd(bool randomBytes) {
    HANDLE readPipe = NULL, writePipe = NULL;
    SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, TRUE};
    if (!CreatePipe(&readPipe, &writePipe, &sa, 0)) return -1;
    SetHandleInformation(writePipe, HANDLE_FLAG_INHERIT, 0);
    VirtualDeviceStream *stream = malloc(sizeof(VirtualDeviceStream));
    if (!stream) {
        CloseHandle(readPipe);
        CloseHandle(writePipe);
        return -1;
    }
    stream->writePipe = writePipe;
    stream->randomBytes = randomBytes;
    HANDLE thread = CreateThread(NULL, 0, virtualDeviceWriterThread, stream, 0, NULL);
    if (!thread) {
        free(stream);
        CloseHandle(readPipe);
        CloseHandle(writePipe);
        return -1;
    }
    CloseHandle(thread);
    int fd = _open_osfhandle((intptr_t)readPipe, _O_RDONLY | _O_BINARY);
    if (fd < 0) CloseHandle(readPipe);
    return fd;
}

static int openPosixTtyFd(int kind, int sourceDescriptor) {
    if (kind == 4) {
        const char *device = sourceDescriptor == 0 ? "CONIN$" : "CONOUT$";
        HANDLE handle = CreateFileA(device, GENERIC_READ | GENERIC_WRITE,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE,
                                    NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (handle == INVALID_HANDLE_VALUE) return -1;
        int fd = _open_osfhandle((intptr_t)handle, _O_RDWR | _O_BINARY);
        if (fd < 0) CloseHandle(handle);
        return fd;
    }
    const char *device = kind == 1 ? "CONIN$" : "CONOUT$";
    DWORD access = kind == 1 ? GENERIC_READ : GENERIC_WRITE;
    HANDLE handle = CreateFileA(device, access,
                                FILE_SHARE_READ | FILE_SHARE_WRITE,
                                NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (handle == INVALID_HANDLE_VALUE) return -1;
    int flags = (kind == 1 ? _O_RDONLY : _O_WRONLY) | _O_BINARY;
    int fd = _open_osfhandle((intptr_t)handle, flags);
    if (fd < 0) CloseHandle(handle);
    return fd;
}

typedef struct ClipboardWriteContext {
    HANDLE readPipe;
    bool append;
} ClipboardWriteContext;

static char *readClipboardUtf8(size_t *outLength) {
    *outLength = 0;
    if (!OpenClipboard(NULL)) return NULL;
    HANDLE data = GetClipboardData(CF_UNICODETEXT);
    if (!data) {
        CloseClipboard();
        return NULL;
    }
    const WCHAR *wide = (const WCHAR *)GlobalLock(data);
    if (!wide) {
        CloseClipboard();
        return NULL;
    }
    int needed = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
    char *utf8 = NULL;
    if (needed > 1) {
        utf8 = malloc((size_t)needed);
        if (utf8 && WideCharToMultiByte(CP_UTF8, 0, wide, -1, utf8, needed,
                                        NULL, NULL) > 0) {
            *outLength = (size_t)(needed - 1);
        } else {
            free(utf8);
            utf8 = NULL;
        }
    }
    GlobalUnlock(data);
    CloseClipboard();
    return utf8;
}

static void writeClipboardUtf8(const char *utf8) {
    int wideLen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                      utf8, -1, NULL, 0);
    UINT cp = CP_UTF8;
    if (wideLen <= 0) {
        cp = CP_ACP;
        wideLen = MultiByteToWideChar(cp, 0, utf8, -1, NULL, 0);
    }
    if (wideLen <= 0) return;
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (size_t)wideLen * sizeof(WCHAR));
    if (!mem) return;
    WCHAR *wide = (WCHAR *)GlobalLock(mem);
    if (!wide || MultiByteToWideChar(cp, 0, utf8, -1, wide, wideLen) <= 0) {
        if (wide) GlobalUnlock(mem);
        GlobalFree(mem);
        return;
    }
    GlobalUnlock(mem);
    if (!OpenClipboard(NULL)) {
        GlobalFree(mem);
        return;
    }
    EmptyClipboard();
    if (!SetClipboardData(CF_UNICODETEXT, mem)) {
        GlobalFree(mem);
    }
    CloseClipboard();
}

static DWORD WINAPI clipboardWriterThread(void *opaque) {
    ClipboardWriteContext *context = (ClipboardWriteContext *)opaque;
    HANDLE pipe = context->readPipe;
    bool append = context->append;
    free(context);

    size_t capacity = 4096;
    size_t used = 0;
    char *buffer = malloc(capacity);
    if (buffer && append) {
        size_t existingLen = 0;
        char *existing = readClipboardUtf8(&existingLen);
        if (existing && existingLen > 0) {
            if (existingLen + 1 > capacity) {
                capacity = existingLen + 4096;
                char *grown = realloc(buffer, capacity);
                if (grown) buffer = grown;
            }
            if (buffer && existingLen + 1 <= capacity) {
                memcpy(buffer, existing, existingLen);
                used = existingLen;
            }
        }
        free(existing);
    }
    if (buffer) {
        for (;;) {
            if (used + 4096 + 1 > capacity) {
                size_t nextCapacity = capacity * 2;
                char *grown = realloc(buffer, nextCapacity);
                if (!grown) break;
                buffer = grown;
                capacity = nextCapacity;
            }
            DWORD readBytes = 0;
            if (!ReadFile(pipe, buffer + used, 4096, &readBytes, NULL) ||
                readBytes == 0) {
                break;
            }
            used += readBytes;
        }
        buffer[used] = '\0';
        writeClipboardUtf8(buffer);
        free(buffer);
    }
    CloseHandle(pipe);
    return 0;
}

static int openClipboardFd(int kind, HANDLE *writerThreadOut) {
    *writerThreadOut = NULL;
    HANDLE readPipe = NULL, writePipe = NULL;
    SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, TRUE};
    if (!CreatePipe(&readPipe, &writePipe, &sa, 0)) return -1;

    if (kind == 1) {
        SetHandleInformation(writePipe, HANDLE_FLAG_INHERIT, 0);
        size_t len = 0;
        char *text = readClipboardUtf8(&len);
        if (text && len > 0) {
            size_t offset = 0;
            while (offset < len) {
                DWORD chunk = (DWORD)((len - offset) > 65536 ? 65536 : (len - offset));
                DWORD written = 0;
                if (!WriteFile(writePipe, text + offset, chunk, &written, NULL) ||
                    written == 0) {
                    break;
                }
                offset += written;
            }
        }
        free(text);
        CloseHandle(writePipe);
        int fd = _open_osfhandle((intptr_t)readPipe, _O_RDONLY | _O_BINARY);
        if (fd < 0) CloseHandle(readPipe);
        return fd;
    }

    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);
    ClipboardWriteContext *context = malloc(sizeof(ClipboardWriteContext));
    if (!context) {
        CloseHandle(readPipe);
        CloseHandle(writePipe);
        return -1;
    }
    context->readPipe = readPipe;
    context->append = (kind == 3);
    HANDLE thread = CreateThread(NULL, 0, clipboardWriterThread, context, 0, NULL);
    if (!thread) {
        free(context);
        CloseHandle(readPipe);
        CloseHandle(writePipe);
        return -1;
    }
    int fd = _open_osfhandle((intptr_t)writePipe, _O_WRONLY | _O_BINARY);
    if (fd < 0) {
        CloseHandle(writePipe);
        WaitForSingleObject(thread, 5000);
        CloseHandle(thread);
        return -1;
    }
    *writerThreadOut = thread;
    return fd;
}

int xshRedirectAndExecute(ShellContext *ctx, char *line,
                          const XshPipelineCallbacks *callbacks) {
    if (ctx->mode == SHELL_MODE_POSIX &&
        _strnicmp(callbacks->trim(line), "exec ", 5) == 0) {
        char expanded[MAX_INPUT_BUFFER];
        if (callbacks->expandPosix(ctx, callbacks->trim(line), expanded,
                                   sizeof(expanded))) {
            char parse[MAX_INPUT_BUFFER];
            snprintf(parse, sizeof(parse), "%s", expanded);
            char *arguments[MAX_ARGS];
            int count = callbacks->parseArguments(parse, arguments);
            if (count > 0 && strcmp(arguments[0], "exec") == 0)
                return callbacks->executePosixExec(ctx, count, arguments, expanded);
        }
    }
    int kind = 0;
    int sourceDescriptor = 1;
    size_t position = 0;
    char *fileStart = NULL;
    if (!findRedirection(line, &kind, &position, &fileStart, &sourceDescriptor))
        return callbacks->executeSingle(ctx, line);
    int maxFd = 9;
    if (sourceDescriptor < 0 || sourceDescriptor > maxFd)
        return invalidDescriptor(sourceDescriptor);

    char filename[MAX_PATH] = {0};
    char *end = fileStart;
    bool quoted = *end == '"';
    if (quoted) end++;
    char *target = end;
    int parenDepth = 0;
    while (*end && (quoted ? *end != '"' : (parenDepth > 0 || !isspace((unsigned char)*end)))) {
        if (!quoted) {
            if (*end == '(') parenDepth++;
            else if (*end == ')' && parenDepth > 0) parenDepth--;
        }
        end++;
    }
    size_t length = (size_t)(end - target);
    if (length >= sizeof(filename)) length = sizeof(filename) - 1;
    memcpy(filename, target, length);
    filename[length] = '\0';
    if (ctx->mode == SHELL_MODE_POSIX && callbacks->expandPosix &&
        (strchr(filename, '$') || strchr(filename, '`') || filename[0] == '~' ||
         strstr(filename, "<(") || strstr(filename, ">("))) {
        char expandedName[MAX_PATH] = "";
        if (callbacks->expandPosix(ctx, filename, expandedName, sizeof(expandedName))) {
            char *expArgs[MAX_ARGS];
            if (callbacks->parsePosixArguments &&
                callbacks->parsePosixArguments(expandedName, expArgs) > 0) {
                snprintf(filename, sizeof(filename), "%s", expArgs[0]);
            } else {
                snprintf(filename, sizeof(filename), "%s", expandedName);
            }
        }
    }
    bool posixTty = ctx->mode == SHELL_MODE_POSIX &&
                    _stricmp(filename, "/dev/tty") == 0;
    bool posixClipboard = ctx->mode == SHELL_MODE_POSIX &&
                          _stricmp(filename, "/dev/clipboard") == 0;
    if (ctx->mode == SHELL_MODE_POSIX) {
        if (_stricmp(filename, "/dev/null") == 0) snprintf(filename, sizeof(filename), "NUL");
        else if (_stricmp(filename, "/dev/stdin") == 0) snprintf(filename, sizeof(filename), "&0");
        else if (_stricmp(filename, "/dev/stdout") == 0) snprintf(filename, sizeof(filename), "&1");
        else if (_stricmp(filename, "/dev/stderr") == 0) snprintf(filename, sizeof(filename), "&2");
        else if (_strnicmp(filename, "/dev/fd/", 8) == 0 &&
                 filename[8] >= '0' && filename[8] <= '9' && filename[9] == '\0') {
            snprintf(filename, sizeof(filename), "&%c", filename[8]);
        }
    }
    if (quoted && *end == '"') end++;
    while (*end == ' ' || *end == '\t') end++;
    char remaining[MAX_INPUT_BUFFER] = "";
    snprintf(remaining, sizeof(remaining), "%s", end);
    char expandedHeredoc[MAX_PATH] = "";
    const char *baseName = strrchr(filename, '\\');
    if (baseName) baseName++;
    else baseName = filename;
    if (kind == 1 && _strnicmp(baseName, "xhd", 3) == 0) {
        char directory[MAX_PATH] = "";
        GetTempPathA(sizeof(directory), directory);
        if (GetTempFileNameA(directory, "xhe", 0, expandedHeredoc)) {
            FILE *input = NULL, *output = NULL;
            if (fopen_s(&input, filename, "r") == 0 &&
                fopen_s(&output, expandedHeredoc, "w") == 0) {
                char heredocLine[MAX_INPUT_BUFFER];
                while (fgets(heredocLine, sizeof(heredocLine), input)) {
                    heredocLine[strcspn(heredocLine, "\r\n")] = '\0';
                    char expandedLine[MAX_INPUT_BUFFER] = "";
                    if (callbacks->expandPosix(ctx, heredocLine, expandedLine,
                                               sizeof(expandedLine)))
                        fprintf(output, "%s\n", expandedLine);
                }
                fclose(input);
                fclose(output);
                snprintf(filename, sizeof(filename), "%s", expandedHeredoc);
            }
        }
    }
    line[position] = '\0';
    char redirectedLine[MAX_INPUT_BUFFER];
    snprintf(redirectedLine, sizeof(redirectedLine), "%s%s%s", line,
             remaining[0] ? " " : "", remaining);
    int fd = -1, standard = -1, saved = -1;
    HANDLE clipboardThread = NULL;
    if (posixTty) fd = openPosixTtyFd(kind, sourceDescriptor);
    if (posixClipboard) {
        if (kind == 4) {
            fprintf(stderr, "xsh: /dev/clipboard does not support read/write redirection with <>\n");
            return 1;
        }
        fd = openClipboardFd(kind, &clipboardThread);
    }
    if (_stricmp(filename, "NUL") == 0) {
        HANDLE device = CreateFileA("NUL",
            kind == 1 ? GENERIC_READ : GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL, NULL);
        if (device != INVALID_HANDLE_VALUE)
            fd = _open_osfhandle((intptr_t)device,
                                 kind == 1 ? _O_RDONLY : _O_WRONLY);
    } else if (_stricmp(filename, "CON") == 0) {
        fd = _dup(kind == 1 ? _fileno(stdin) : _fileno(stdout));
    }
    if (kind == 4) {
        if (fd < 0)
            _sopen_s(&fd, filename, _O_RDWR | _O_CREAT | _O_BINARY, _SH_DENYNO,
                     _S_IREAD | _S_IWRITE);
        standard = sourceDescriptor;
    } else if (kind == 1) {
        if (ctx->mode == SHELL_MODE_POSIX && _stricmp(filename, "/dev/zero") == 0) {
            fd = openVirtualDeviceFd(false);
        } else if (ctx->mode == SHELL_MODE_POSIX &&
                   (_stricmp(filename, "/dev/urandom") == 0 ||
                    _stricmp(filename, "/dev/random") == 0)) {
            fd = openVirtualDeviceFd(true);
        } else if (fd < 0 && filename[0] == '&') {
            int targetDescriptor = atoi(filename + 1);
            if (targetDescriptor < 0 || targetDescriptor > maxFd ||
                (targetDescriptor > 2 && !ctx->fdOpen[targetDescriptor]))
                return invalidDescriptor(targetDescriptor);
            int savedDescriptor = (sourceDescriptor <= 2 || ctx->fdOpen[sourceDescriptor])
                ? _dup(sourceDescriptor) : -1;
            if (_dup2(targetDescriptor, sourceDescriptor) != 0) {
                if (savedDescriptor >= 0) _close(savedDescriptor);
                return 1;
            }
            bool prevOpen = ctx->fdOpen[sourceDescriptor];
            ctx->fdOpen[sourceDescriptor] = true;
            int result = callbacks->executeLine(ctx, redirectedLine);
            fflush(stdin);
            if (savedDescriptor >= 0) {
                _dup2(savedDescriptor, sourceDescriptor);
                _close(savedDescriptor);
            } else if (sourceDescriptor > 2) {
                _close(sourceDescriptor);
                ctx->fdOpen[sourceDescriptor] = prevOpen;
            }
            return result;
        }
        if (fd < 0)
            _sopen_s(&fd, filename, _O_RDONLY | _O_BINARY, _SH_DENYNO, _S_IREAD);
        standard = sourceDescriptor == 0 ? _fileno(stdin) : sourceDescriptor;
    } else {
        if (filename[0] == '&') {
            if (filename[1] == '-') {
                if (sourceDescriptor <= 2 || ctx->fdOpen[sourceDescriptor]) {
                    _close(sourceDescriptor);
                    ctx->fdOpen[sourceDescriptor] = false;
                }
                for (int i = 0; i < ctx->jobCount; i++) {
                    if (ctx->jobs[i].inputFd == sourceDescriptor)
                        ctx->jobs[i].inputFd = -1;
                    if (ctx->jobs[i].outputFd == sourceDescriptor)
                        ctx->jobs[i].outputFd = -1;
                }
                return callbacks->executeLine(ctx, redirectedLine);
            }
            int targetDescriptor = atoi(filename + 1);
            if (targetDescriptor < 0 || targetDescriptor > maxFd ||
                (targetDescriptor > 2 && !ctx->fdOpen[targetDescriptor]))
                return invalidDescriptor(targetDescriptor);
            int savedDescriptor = (sourceDescriptor <= 2 || ctx->fdOpen[sourceDescriptor])
                ? _dup(sourceDescriptor) : -1;
            if (_dup2(targetDescriptor, sourceDescriptor) != 0) {
                if (savedDescriptor >= 0) _close(savedDescriptor);
                return 1;
            }
            bool prevOpen = ctx->fdOpen[sourceDescriptor];
            ctx->fdOpen[sourceDescriptor] = true;
            syncWin32StdHandle(sourceDescriptor);
            int result = callbacks->executeLine(ctx, redirectedLine);
            fflush(stdout);
            fflush(stderr);
            if (savedDescriptor >= 0) {
                _dup2(savedDescriptor, sourceDescriptor);
                _close(savedDescriptor);
                syncWin32StdHandle(sourceDescriptor);
            } else if (sourceDescriptor > 2) {
                _close(sourceDescriptor);
                ctx->fdOpen[sourceDescriptor] = prevOpen;
            }
            return result;
        }
        if (fd < 0 && ctx->mode == SHELL_MODE_POSIX && kind == 2) {
            char noclobber[8] = "";
            if ((GetEnvironmentVariableA("XSH_SET_C", noclobber, sizeof(noclobber)) ||
                 GetEnvironmentVariableA("XSH_SET_OPTION_noclobber", noclobber, sizeof(noclobber))) &&
                GetFileAttributesA(filename) != INVALID_FILE_ATTRIBUTES) {
                fprintf(stderr, "xsh: %s: cannot overwrite existing file\n", filename);
                return 1;
            }
        }
        if (fd < 0) {
            int flags = _O_WRONLY | _O_CREAT |
                        (kind == 3 ? _O_APPEND : _O_TRUNC);
            _sopen_s(&fd, filename, flags | _O_BINARY, _SH_DENYNO,
                     _S_IREAD | _S_IWRITE);
        }
        standard = sourceDescriptor;
    }
    if (fd < 0)
        return callbacks->reportWin32Error(NULL, filename, GetLastError());
    fflush(stdin);
    fflush(stdout);
    fflush(stderr);
    saved = (standard <= 2 || ctx->fdOpen[standard]) ? _dup(standard) : -1;
    if ((saved < 0 && standard <= 2) || _dup2(fd, standard) != 0) {
        if (saved >= 0) _close(saved);
        _close(fd);
        return 1;
    }
    bool prevStandardOpen = ctx->fdOpen[standard];
    ctx->fdOpen[standard] = true;
    syncWin32StdHandle(standard);
    int result = callbacks->executeLine(ctx, redirectedLine);
    fflush(stdin);
    fflush(stdout);
    fflush(stderr);
    if (saved >= 0) {
        _dup2(saved, standard);
        _close(saved);
        syncWin32StdHandle(standard);
    } else if (standard > 2) {
        _close(standard);
        ctx->fdOpen[standard] = prevStandardOpen;
    }
    if (fd != standard) _close(fd);
    if (clipboardThread) {
        WaitForSingleObject(clipboardThread, 5000);
        CloseHandle(clipboardThread);
    }
    if (expandedHeredoc[0]) DeleteFileA(expandedHeredoc);
    return result;
}

int xshExecuteNativePipeline(ShellContext *ctx, char *firstStage,
                             char *remaining,
                             const XshPipelineCallbacks *callbacks) {
    char remainingCopy[MAX_INPUT_BUFFER];
    snprintf(remainingCopy, sizeof(remainingCopy), "%s", remaining);
    char *stages[MAX_PIPELINE] = {firstStage};
    int stageCount = 1;
    char *cursor = remainingCopy;
    while (*cursor && stageCount < MAX_PIPELINE) {
        const char *position = NULL;
        int length = 0;
        if (!xshFindConditionalOperator(cursor, &position, &length)) {
            stages[stageCount++] = cursor;
            cursor = NULL;
            break;
        }
        if (length != 1 || position[0] != '|') return -1;
        size_t stageLength = (size_t)(position - cursor);
        stages[stageCount++] = cursor;
        cursor[stageLength] = '\0';
        cursor = (char *)position + 1;
    }
    if (!stageCount || (stageCount == MAX_PIPELINE && cursor && *cursor)) {
        fprintf(stderr, "xsh: pipeline has too many stages\n");
        return 1;
    }
    bool finalInProcess = false;
    for (int i = 0; i < stageCount; i++) {
        char parse[MAX_INPUT_BUFFER];
        snprintf(parse, sizeof(parse), "%s", callbacks->trim(stages[i]));
        char *arguments[MAX_ARGS];
        int count = ctx->mode == SHELL_MODE_POSIX
            ? callbacks->parsePosixArguments(parse, arguments)
            : callbacks->parseArguments(parse, arguments);
        bool isBuiltinOrFunc = !count || strchr(arguments[0], '=') != NULL;
        if (!isBuiltinOrFunc) {
            Command *commands = ctx->mode == SHELL_MODE_POSIX
                ? callbacks->posixCommands : callbacks->commands;
            for (Command *command = commands; command->name; command++)
                if ((ctx->mode == SHELL_MODE_POSIX
                         ? strcmp(arguments[0], command->name)
                         : _stricmp(arguments[0], command->name)) == 0) {
                    if (ctx->mode == SHELL_MODE_POSIX &&
                        xshPosixBuiltinOverridden(arguments[0]))
                        break;
                    isBuiltinOrFunc = true;
                    break;
                }
        }
        if (!isBuiltinOrFunc && ctx->mode == SHELL_MODE_POSIX &&
            callbacks->findFunction && callbacks->findFunction(ctx, arguments[0])) {
            isBuiltinOrFunc = true;
        }
        if (!isBuiltinOrFunc && ctx->mode == SHELL_MODE_POSIX &&
            (strcmp(arguments[0], "if") == 0 || strcmp(arguments[0], "while") == 0 ||
             strcmp(arguments[0], "until") == 0 || strcmp(arguments[0], "for") == 0 ||
             strcmp(arguments[0], "case") == 0 || strcmp(arguments[0], "select") == 0 ||
             arguments[0][0] == '{' || arguments[0][0] == '(')) {
            isBuiltinOrFunc = true;
        }
        if (isBuiltinOrFunc) {
            if (ctx->mode != SHELL_MODE_POSIX) return -1;
            if (i == stageCount - 1) finalInProcess = true;
        }
    }

    HANDLE reads[MAX_PIPELINE - 1] = {0};
    HANDLE writes[MAX_PIPELINE - 1] = {0};
    PROCESS_INFORMATION processes[MAX_PIPELINE] = {0};
    SECURITY_ATTRIBUTES attributes = {sizeof(attributes), NULL, TRUE};
    fflush(stdout);
    fflush(stderr);
    for (int i = 0; i < stageCount - 1; i++) {
        if (!CreatePipe(&reads[i], &writes[i], &attributes, 0)) return 1;
        SetHandleInformation(reads[i], HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(writes[i], HANDLE_FLAG_INHERIT, 0);
    }

    char application[MAX_PATH];
    WCHAR wideApp[MAX_PATH * 2];
    if (!GetModuleFileNameW(NULL, wideApp, (DWORD)(sizeof(wideApp) / sizeof(wideApp[0]))) ||
        !xshWideToUtf8(wideApp, application, sizeof(application))) return 1;
    int processStages = finalInProcess ? stageCount - 1 : stageCount;
    int created = 0;
    for (int i = 0; i < processStages; i++) {
        HANDLE childInput = i ? reads[i - 1] : GetStdHandle(STD_INPUT_HANDLE);
        HANDLE childOutput = i + 1 < stageCount
            ? writes[i] : GetStdHandle(STD_OUTPUT_HANDLE);
        HANDLE snapshot = (ctx->mode == SHELL_MODE_POSIX)
            ? xshCreateSubshellSnapshot(ctx) : NULL;
        char mapArg[64] = "";
        if (snapshot) {
            snprintf(mapArg, sizeof(mapArg), "--subshell-map=%llx",
                     (unsigned long long)(uintptr_t)snapshot);
        }
        char *arguments[8];
        int argCount = 0;
        arguments[argCount++] = application;
        arguments[argCount++] = (char *)(ctx->mode == SHELL_MODE_POSIX ? "--posix" : "--cmd");
        if (mapArg[0]) arguments[argCount++] = mapArg;
        arguments[argCount++] = (char *)"/D";
        arguments[argCount++] = (char *)"/Q";
        arguments[argCount++] = (char *)"/C";
        arguments[argCount++] = callbacks->trim(stages[i]);
        arguments[argCount] = NULL;

        char commandLine[MAX_INPUT_BUFFER];
        char *envBlock = NULL;
        bool environmentReady = ctx->mode != SHELL_MODE_POSIX ||
            xshBuildPosixEnvironmentBlock(ctx, &envBlock);
        bool ok = environmentReady &&
                  xshBuildWindowsCommandLine(argCount, arguments, 0, commandLine,
                                             sizeof(commandLine)) &&
                  xshCreateSubshellProcess(ctx, application, commandLine, envBlock,
                                           childInput, childOutput,
                                           GetStdHandle(STD_ERROR_HANDLE),
                                           snapshot, &processes[i]);
        free(envBlock);
        if (snapshot) CloseHandle(snapshot);
        if (i > 0) SetHandleInformation(childInput, HANDLE_FLAG_INHERIT, 0);
        if (i + 1 < stageCount) SetHandleInformation(childOutput, HANDLE_FLAG_INHERIT, 0);
        if (!ok) {
            if (!environmentReady)
                fprintf(stderr, "xsh: unable to build POSIX pipeline environment\n");
            else
                callbacks->reportWin32Error("CreateProcess", application, GetLastError());
            break;
        }
        if (ctx->windowsJob)
            AssignProcessToJobObject(ctx->windowsJob, processes[i].hProcess);
        ctx->pipelineProcesses[created] = processes[i].hProcess;
        ctx->pipelineProcessGroups[created] = processes[i].dwProcessId;
        created++;
    }
    for (int i = 0; i < stageCount - 1; i++) {
        if (!finalInProcess || i != stageCount - 2) CloseHandle(reads[i]);
        CloseHandle(writes[i]);
    }
    ctx->pipelineProcessCount = created;
    int result = 1;
    int finalInProcessStatus = 0;
    if (finalInProcess && created == processStages) {
        int pipeReadFd = _open_osfhandle((intptr_t)reads[stageCount - 2], _O_RDONLY | _O_BINARY);
        if (pipeReadFd >= 0) {
            fflush(stdin);
            int savedIn = _dup(_fileno(stdin));
            _dup2(pipeReadFd, _fileno(stdin));
            finalInProcessStatus = callbacks->executeLine(ctx, callbacks->trim(stages[stageCount - 1]));
            fflush(stdin);
            _dup2(savedIn, _fileno(stdin));
            _close(savedIn);
            _close(pipeReadFd);
        } else {
            CloseHandle(reads[stageCount - 2]);
            finalInProcessStatus = 1;
        }
    }
    if (created == processStages) {
        if (!finalInProcess && created > 0) {
            WaitForSingleObject(processes[created - 1].hProcess, INFINITE);
        }
        for (int i = created - 1; i >= 0; i--) {
            DWORD waitMs = (!finalInProcess && i == created - 1) ? 0 : 200;
            if (WaitForSingleObject(processes[i].hProcess, waitMs) == WAIT_TIMEOUT) {
                TerminateProcess(processes[i].hProcess, 141);
                WaitForSingleObject(processes[i].hProcess, 100);
            }
            DWORD code = 0;
            GetExitCodeProcess(processes[i].hProcess, &code);
            ctx->pipeStatuses[i] = (ctx->mode == SHELL_MODE_POSIX)
                ? xshTranslatePosixExitCode(code) : (int)code;
        }
        if (finalInProcess) {
            ctx->pipeStatuses[stageCount - 1] = finalInProcessStatus;
        }
        ctx->pipeStatusCount = stageCount;
        result = ctx->pipeStatuses[stageCount - 1];
        if (ctx->mode == SHELL_MODE_POSIX) {
            char pipefail[8] = "";
            if (GetEnvironmentVariableA("XSH_SET_OPTION_pipefail", pipefail, sizeof(pipefail))) {
                for (int i = stageCount - 1; i >= 0; i--) {
                    if (ctx->pipeStatuses[i] != 0) {
                        result = ctx->pipeStatuses[i];
                        break;
                    }
                }
            }
        }
        char pipeline[MAX_ENV_VALUE] = "";
        for (int i = 0; i < stageCount; i++) {
            char value[32];
            if (i) callbacks->appendText(pipeline, sizeof(pipeline), " ");
            snprintf(value, sizeof(value), "%d", ctx->pipeStatuses[i]);
            callbacks->appendText(pipeline, sizeof(pipeline), value);
        }
        SetEnvironmentVariableA("PIPESTATUS", pipeline);
    }
    for (int i = 0; i < created; i++) {
        CloseHandle(processes[i].hProcess);
        CloseHandle(processes[i].hThread);
    }
    ctx->pipelineProcessCount = 0;
    return result;
}

int xshExecuteSequentialPipeline(ShellContext *ctx, char *left, char *right,
                                 const XshPipelineCallbacks *callbacks) {
    char *stages[MAX_PIPELINE] = {left};
    int stageCount = 1;
    char *cursor = right;
    while (cursor && *cursor && stageCount < MAX_PIPELINE) {
        const char *position = NULL;
        int length = 0;
        if (!xshFindConditionalOperator(cursor, &position, &length) ||
            length != 1 || position[0] != '|') {
            stages[stageCount++] = cursor;
            break;
        }
        size_t stageLength = (size_t)(position - cursor);
        stages[stageCount++] = cursor;
        cursor[stageLength] = '\0';
        cursor = (char *)position + 1;
    }

    char tempDir[MAX_PATH] = "";
    GetTempPathA(sizeof(tempDir), tempDir);
    char prevTemp[MAX_PATH] = "";
    int finalResult = 0;
    ctx->pipeStatusCount = 0;

    for (int i = 0; i < stageCount; i++) {
        char nextTemp[MAX_PATH] = "";
        int savedOut = -1, outFd = -1;
        int savedIn = -1, inFd = -1;
        if (i + 1 < stageCount) {
            if (!GetTempFileNameA(tempDir, "xpl", 0, nextTemp)) {
                if (prevTemp[0]) DeleteFileA(prevTemp);
                return 1;
            }
            _sopen_s(&outFd, nextTemp, _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY,
                     _SH_DENYNO, _S_IREAD | _S_IWRITE);
            if (outFd < 0) {
                DeleteFileA(nextTemp);
                if (prevTemp[0]) DeleteFileA(prevTemp);
                return 1;
            }
            fflush(stdout);
            savedOut = _dup(_fileno(stdout));
            _dup2(outFd, _fileno(stdout));
        }
        if (i > 0 && prevTemp[0]) {
            _sopen_s(&inFd, prevTemp, _O_RDONLY | _O_BINARY, _SH_DENYNO, _S_IREAD);
            if (inFd >= 0) {
                fflush(stdin);
                savedIn = _dup(_fileno(stdin));
                _dup2(inFd, _fileno(stdin));
            }
        }
        int stageResult = callbacks->executeLine(ctx, stages[i]);
        if (savedOut >= 0) {
            fflush(stdout);
            _dup2(savedOut, _fileno(stdout));
            _close(savedOut);
            _close(outFd);
        }
        if (savedIn >= 0) {
            fflush(stdin);
            _dup2(savedIn, _fileno(stdin));
            _close(savedIn);
            _close(inFd);
        }
        if (prevTemp[0]) DeleteFileA(prevTemp);
        snprintf(prevTemp, sizeof(prevTemp), "%s", nextTemp);
        ctx->pipeStatuses[ctx->pipeStatusCount++] = stageResult;
        finalResult = stageResult;
    }

    if (ctx->mode == SHELL_MODE_POSIX) {
        char pipefail[8] = "";
        if (GetEnvironmentVariableA("XSH_SET_OPTION_pipefail", pipefail, sizeof(pipefail))) {
            for (int i = ctx->pipeStatusCount - 1; i >= 0; i--) {
                if (ctx->pipeStatuses[i] != 0) {
                    finalResult = ctx->pipeStatuses[i];
                    break;
                }
            }
        }
    }

    char statuses[MAX_ENV_VALUE] = "";
    for (int i = 0; i < ctx->pipeStatusCount; i++) {
        char val[32];
        if (i) callbacks->appendText(statuses, sizeof(statuses), " ");
        snprintf(val, sizeof(val), "%d", ctx->pipeStatuses[i]);
        callbacks->appendText(statuses, sizeof(statuses), val);
    }
    SetEnvironmentVariableA("PIPESTATUS", statuses);
    return finalResult;
}
