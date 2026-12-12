#include "xsh_terminal.h"

#include <conio.h>
#include <ctype.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xsh_internal.h"

#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif

bool xshConfigureTerminal(ShellContext *ctx, XshTerminalMode mode,
                          DWORD *errorCode) {
    if (!ctx) return false;
    if (errorCode) *errorCode = ERROR_SUCCESS;
    ctx->terminalMode = mode;
    if (mode == XSH_TERMINAL_AUTO) {
        HANDLE handles[] = {
            GetStdHandle(STD_OUTPUT_HANDLE),
            GetStdHandle(STD_ERROR_HANDLE)
        };
        for (int i = 0; i < 2; i++) {
            if (!handles[i] || handles[i] == INVALID_HANDLE_VALUE) continue;
            bool duplicate = i > 0 && handles[i] == handles[0];
            if (duplicate) continue;
            DWORD original = 0;
            if (!GetConsoleMode(handles[i], &original)) continue;
            if (SetConsoleMode(handles[i],
                               original | ENABLE_VIRTUAL_TERMINAL_PROCESSING)) {
                int slot = ctx->terminalModeHandleCount++;
                ctx->terminalModeHandles[slot] = handles[i];
                ctx->terminalModeOriginal[slot] = original;
            }
        }
        return true;
    }

    HANDLE handles[] = {
        GetStdHandle(STD_OUTPUT_HANDLE),
        GetStdHandle(STD_ERROR_HANDLE)
    };
    for (int i = 0; i < 2; i++) {
        if (!handles[i] || handles[i] == INVALID_HANDLE_VALUE) continue;
        if (i > 0 && handles[i] == handles[0]) continue;
        DWORD original = 0;
        if (!GetConsoleMode(handles[i], &original)) continue;
        DWORD desired = mode == XSH_TERMINAL_ANSI
            ? original | ENABLE_VIRTUAL_TERMINAL_PROCESSING
            : original & ~ENABLE_VIRTUAL_TERMINAL_PROCESSING;
        if (desired == original) continue;
        if (!SetConsoleMode(handles[i], desired)) {
            DWORD failure = GetLastError();
            xshRestoreTerminal(ctx);
            if (errorCode) *errorCode = failure;
            return false;
        }
        int slot = ctx->terminalModeHandleCount++;
        ctx->terminalModeHandles[slot] = handles[i];
        ctx->terminalModeOriginal[slot] = original;
    }
    return true;
}

void xshRestoreTerminal(ShellContext *ctx) {
    if (!ctx) return;
    while (ctx->terminalModeHandleCount > 0) {
        int slot = --ctx->terminalModeHandleCount;
        SetConsoleMode(ctx->terminalModeHandles[slot],
                       ctx->terminalModeOriginal[slot]);
        ctx->terminalModeHandles[slot] = NULL;
        ctx->terminalModeOriginal[slot] = 0;
    }
}

static void expandPromptValue(ShellContext *self, const char *format, char *out, size_t outSize) {
    SYSTEMTIME now;
    GetLocalTime(&now);
    out[0] = '\0';
    for (const char *p = format; *p; p++) {
        if (*p != '$' || !p[1]) {
            char one[2] = {*p, '\0'};
            appendText(out, outSize, one);
            continue;
        }
        char code = (char)toupper((unsigned char)*++p);
        char replacement[MAX_PATH] = {0};
        switch (code) {
            case 'A': strcpy_s(replacement, sizeof(replacement), "&"); break;
            case 'B': strcpy_s(replacement, sizeof(replacement), "|"); break;
            case 'C': strcpy_s(replacement, sizeof(replacement), "("); break;
            case 'D': snprintf(replacement, sizeof(replacement), "%02u/%02u/%04u", now.wMonth, now.wDay, now.wYear); break;
            case 'E': strcpy_s(replacement, sizeof(replacement), "\x1b"); break;
            case 'F': strcpy_s(replacement, sizeof(replacement), ")"); break;
            case 'G': strcpy_s(replacement, sizeof(replacement), ">"); break;
            case 'H': out[strlen(out) ? strlen(out) - 1 : 0] = '\0'; break;
            case 'L': strcpy_s(replacement, sizeof(replacement), "<"); break;
            case 'M':
                getEnvironmentValue("USERDOMAIN", replacement, sizeof(replacement));
                break;
            case 'N': replacement[0] = self->currentDirectory[0]; replacement[1] = '\0'; break;
            case 'P': snprintf(replacement, sizeof(replacement), "%s", self->currentDirectory); break;
            case 'Q': strcpy_s(replacement, sizeof(replacement), "="); break;
            case 'S': strcpy_s(replacement, sizeof(replacement), " "); break;
            case 'T': snprintf(replacement, sizeof(replacement), "%02u:%02u:%02u.%02u",
                               now.wHour, now.wMinute, now.wSecond, now.wMilliseconds / 10); break;
            case 'U':
                getEnvironmentValue("USERNAME", replacement, sizeof(replacement));
                break;
            case 'V': snprintf(replacement, sizeof(replacement), "10.0"); break;
            case '_': strcpy_s(replacement, sizeof(replacement), "\r\n"); break;
            case '$': strcpy_s(replacement, sizeof(replacement), "$"); break;
            case '+': for (int i = 0; i < self->directoryCount; i++) appendText(replacement, sizeof(replacement), "+"); break;
            default: break;
        }
        appendText(out, outSize, replacement);
    }
}

void xshPrintPrompt(ShellContext *self) {
    refreshJobs(self);
    for (int i = 0; i < self->jobCount; i++) {
        if (self->jobs[i].state == JOB_DONE && !self->jobs[i].notified) {
            printf("\n[%d]  Done  %s\n", self->jobs[i].id,
                   self->jobs[i].command);
            self->jobs[i].notified = true;
            if (self->trapCommands[17][0])
                self->ExecuteLine(self, self->trapCommands[17]);
        }
    }
    char prompt[MAX_INPUT_BUFFER];
    char environment[MAX_PATH];
    const char *format = self->promptFormat;
    if (self->mode == SHELL_MODE_POSIX) {
        char ps1[MAX_PATH] = "";
        if (!getEnvironmentValue("PS1", ps1, sizeof(ps1)) || !ps1[0])
            snprintf(ps1, sizeof(ps1), "$ ");
        prompt[0] = '\0';
        for (char *p = ps1; *p; p++) {
            if (*p == '\\' && p[1]) {
                p++;
                if (*p == 'u') {
                    char value[MAX_PATH] = "";
                    getEnvironmentValue("USERNAME", value, sizeof(value));
                    appendText(prompt, sizeof(prompt), value);
                } else if (*p == 'h') {
                    char value[MAX_PATH] = "";
                    getEnvironmentValue("COMPUTERNAME", value, sizeof(value));
                    appendText(prompt, sizeof(prompt), value);
                } else if (*p == 'w') {
                    char value[MAX_PATH] = "";
                    toPosixPath(self, self->currentDirectory, value, sizeof(value));
                    appendText(prompt, sizeof(prompt), value);
                } else if (*p == '$') {
                    appendText(prompt, sizeof(prompt), "$");
                } else {
                    char escaped[2] = {*p, '\0'};
                    appendText(prompt, sizeof(prompt), escaped);
                }
            } else {
                char one[2] = {*p, '\0'};
                appendText(prompt, sizeof(prompt), one);
            }
        }
    } else {
        if (getEnvironmentValue("PROMPT", environment, sizeof(environment)) && environment[0])
            format = environment;
        expandPromptValue(self, format, prompt, sizeof(prompt));
    }
    printf("%s", prompt);
    fflush(stdout);
}

void xshClearCompletionCandidates(ShellContext *ctx) {
    for (int i = 0; i < ctx->completionCount; i++) free(ctx->completion[i]);
    ctx->completionCount = 0;
    ctx->completionIndex = 0;
    ctx->completionPrefix[0] = '\0';
    ctx->completionStart = -1;
}

static int utf8CharacterLength(const char *text, int remaining) {
    if (remaining <= 0 || (unsigned char)text[0] < 0x80) return remaining > 0 ? 1 : 0;
    int length = 0;
    if (((unsigned char)text[0] & 0xe0) == 0xc0) length = 2;
    else if (((unsigned char)text[0] & 0xf0) == 0xe0) length = 3;
    else if (((unsigned char)text[0] & 0xf8) == 0xf0) length = 4;
    if (length > remaining) return 1;
    for (int i = 1; i < length; i++)
        if (((unsigned char)text[i] & 0xc0) != 0x80) return 1;
    return length;
}

static int previousUtf8CharacterLength(const char *text, int cursor) {
    if (cursor <= 0) return 0;
    int length = 1;
    while (cursor - length > 0 && length < 4 &&
           ((unsigned char)text[cursor - length] & 0xc0) == 0x80)
        length++;
    int decoded = utf8CharacterLength(text + cursor - length, length);
    return decoded == length ? length : 1;
}

static int wideFromUtf8(const char *text, WCHAR *wide, int wideCapacity) {
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1,
                               wide, wideCapacity);
}

static void addCompletionCandidate(ShellContext *ctx, const char *candidate) {
    if (!candidate || !*candidate || ctx->completionCount >= 256) return;
    for (int i = 0; i < ctx->completionCount; i++)
        if (_stricmp(ctx->completion[i], candidate) == 0) return;
    ctx->completion[ctx->completionCount++] = _strdup(candidate);
}

static void commonCompletionPrefix(ShellContext *ctx, char *out, size_t outSize) {
    out[0] = '\0';
    if (!ctx->completionCount) return;
    size_t common = strlen(ctx->completion[0]);
    for (int i = 1; i < ctx->completionCount; i++) {
        size_t j = 0;
        while (j < common && ctx->completion[0][j] &&
               tolower((unsigned char)ctx->completion[0][j]) ==
                   tolower((unsigned char)ctx->completion[i][j]))
            j++;
        common = j;
    }
    if (common >= outSize) common = outSize - 1;
    memcpy(out, ctx->completion[0], common);
    out[common] = '\0';
}

static bool replaceInteractiveRange(char *line, size_t lineSize, int start, int end,
                                    const char *replacement, int *length, int *cursor) {
    if (start < 0 || end < start || end > *length || *length < 0) return false;
    size_t replacementLength = strlen(replacement);
    size_t tailLength = (size_t)(*length - end);
    if ((size_t)start + replacementLength + tailLength >= lineSize) return false;
    memmove(line + start + replacementLength, line + end, tailLength + 1);
    memcpy(line + start, replacement, replacementLength);
    *length = (int)((size_t)start + replacementLength + tailLength);
    *cursor = (int)((size_t)start + replacementLength);
    line[*length] = '\0';
    return true;
}

static void redrawInteractiveInput(HANDLE output, COORD *start,
                                   const char *line, int cursor, int oldLength) {
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (!GetConsoleScreenBufferInfo(output, &info)) return;
    SetConsoleCursorPosition(output, *start);
    DWORD written = 0;
    WCHAR wideLine[MAX_INPUT_BUFFER] = {0};
    int lineLength = wideFromUtf8(line, wideLine,
                                  (int)(sizeof(wideLine) / sizeof(wideLine[0])));
    int wideCharacterCount = lineLength > 0 ? lineLength - 1 : 0;
    int oldWideCharacters = oldLength;
    int renderedLength = wideCharacterCount > oldWideCharacters
        ? wideCharacterCount : oldWideCharacters;
    if (wideCharacterCount > 0)
        WriteConsoleW(output, wideLine, (DWORD)wideCharacterCount, &written, NULL);
    for (int i = wideCharacterCount; i < oldWideCharacters; i++)
        WriteConsoleW(output, L" ", 1, &written, NULL);
    if (info.dwSize.X > 0 && GetConsoleScreenBufferInfo(output, &info)) {
        int rows = (start->X + renderedLength) / info.dwSize.X;
        int adjustedY = (int)info.dwCursorPosition.Y - rows;
        int wideCursor = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                             line, cursor, NULL, 0);
        if (wideCursor < 0) wideCursor = cursor;
        int linear = (start->X + wideCursor) % info.dwSize.X;
        int rowOffset = (start->X + wideCursor) / info.dwSize.X;
        if (adjustedY < 0) adjustedY = 0;
        start->Y = (SHORT)adjustedY;
        SetConsoleCursorPosition(output, *start);
        COORD target = {(SHORT)linear, (SHORT)(start->Y + rowOffset)};
        SetConsoleCursorPosition(output, target);
        return;
    }
    SetConsoleCursorPosition(output, *start);
}

static void updateInputStartAfterAppend(HANDLE output, COORD *start, int cursor) {
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (!GetConsoleScreenBufferInfo(output, &info) || info.dwSize.X <= 0) return;
    int rows = (start->X + cursor) / info.dwSize.X;
    start->Y = (SHORT)(info.dwCursorPosition.Y - rows);
    if (start->Y < 0) start->Y = 0;
}

static void erasePreviousConsoleCharacter(HANDLE output) {
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (!GetConsoleScreenBufferInfo(output, &info) || info.dwSize.X <= 0) return;
    COORD previous = info.dwCursorPosition;
    if (previous.X > 0) {
        previous.X--;
    } else if (previous.Y > 0) {
        previous.Y--;
        previous.X = (SHORT)(info.dwSize.X - 1);
    } else {
        return;
    }
    DWORD written = 0;
    SetConsoleCursorPosition(output, previous);
    WriteConsoleA(output, " ", 1, &written, NULL);
    SetConsoleCursorPosition(output, previous);
}

bool xshReadInteractiveLine(ShellContext *ctx, char *line, size_t lineSize) {
    if (_isatty(_fileno(stdin)) == 0) return fgets(line, (int)lineSize, stdin) != NULL;
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO consoleInfo;
    COORD inputStart = {0, 0};
    if (GetConsoleScreenBufferInfo(output, &consoleInfo))
        inputStart = consoleInfo.dwCursorPosition;
    int length = 0;
    int cursor = 0;
    int historyIndex = ctx->historyCount;
    SHORT consoleWidth = consoleInfo.dwSize.X;
    line[0] = '\0';
    for (;;) {
        wchar_t wide = _getwch();
        CONSOLE_SCREEN_BUFFER_INFO currentInfo;
        if (GetConsoleScreenBufferInfo(output, &currentInfo) &&
            currentInfo.dwSize.X > 0 && currentInfo.dwSize.X != consoleWidth) {
            consoleWidth = currentInfo.dwSize.X;
            redrawInteractiveInput(output, &inputStart, line, cursor, length);
            fflush(stdout);
        }
        char controlName[32] = "";
        if (wide > 0 && wide < 32)
            snprintf(controlName, sizeof(controlName), "\\\\C-%c", 'a' + wide - 1);
        if (controlName[0]) {
            char bindingName[128], binding[MAX_PATH] = "";
            snprintf(bindingName, sizeof(bindingName), "XSH_BIND_%s", controlName);
            if (getEnvironmentValue(bindingName, binding, sizeof(binding))) {
                if (strcmp(binding, "beginning-of-line") == 0) {
                    cursor = 0;
                    redrawInteractiveInput(output, &inputStart, line, cursor, length);
                    continue;
                }
                if (strcmp(binding, "end-of-line") == 0) {
                    cursor = length;
                    redrawInteractiveInput(output, &inputStart, line, cursor, length);
                    continue;
                }
                if (strcmp(binding, "clear-screen") == 0) {
                    clearConsole();
                    ctx->PrintPrompt(ctx);
                    if (GetConsoleScreenBufferInfo(output, &consoleInfo))
                        inputStart = consoleInfo.dwCursorPosition;
                    fputs(line, stdout);
                    continue;
                }
            }
        }
        if (wide == 18 && ctx->historyCount > 0) { /* Ctrl+R reverse-i-search */
            char query[256] = "";
            int qlen = 0;
            int matchIdx = ctx->historyCount - 1;
            for (;;) {
                int found = -1;
                if (qlen == 0) {
                    found = matchIdx;
                } else {
                    for (int h = matchIdx; h >= 0; h--) {
                        if (strstr(ctx->history[h], query)) {
                            found = h;
                            break;
                        }
                    }
                }
                char preview[MAX_INPUT_BUFFER];
                snprintf(preview, sizeof(preview), "(reverse-i-search)`%s': %s",
                         query, found >= 0 ? ctx->history[found] : "");
                int oldLength = length;
                strncpy_s(line, lineSize, preview, _TRUNCATE);
                length = (int)strlen(line);
                cursor = length;
                redrawInteractiveInput(output, &inputStart, line, cursor, oldLength);
                fflush(stdout);

                wchar_t rch = _getwch();
                if (rch == 27) { /* Esc: cancel */
                    int prevLen = length;
                    line[0] = '\0';
                    length = cursor = 0;
                    redrawInteractiveInput(output, &inputStart, line, cursor, prevLen);
                    break;
                }
                if (rch == L'\r' || rch == 10) {
                    int prevLen = length;
                    if (found >= 0) {
                        strncpy_s(line, lineSize, ctx->history[found], _TRUNCATE);
                        length = cursor = (int)strlen(line);
                    } else {
                        line[0] = '\0';
                        length = cursor = 0;
                    }
                    redrawInteractiveInput(output, &inputStart, line, cursor, prevLen);
                    break;
                }
                if (rch == 18) { /* Ctrl+R again: older match */
                    if (found > 0) matchIdx = found - 1;
                    continue;
                }
                if (rch == L'\b') {
                    if (qlen > 0) query[--qlen] = '\0';
                    matchIdx = ctx->historyCount - 1;
                    continue;
                }
                if (rch >= 32 && rch < 127 && qlen < (int)sizeof(query) - 1) {
                    query[qlen++] = (char)rch;
                    query[qlen] = '\0';
                }
            }
            continue;
        }
        if (wide == 16 || wide == 14) {
            if (ctx->historyCount > 0) {
                int oldLength = length;
                if (wide == 16 && historyIndex > 0) historyIndex--;
                else if (wide == 14 && historyIndex < ctx->historyCount) historyIndex++;
                if (historyIndex < ctx->historyCount) {
                    strncpy_s(line, lineSize, ctx->history[historyIndex], _TRUNCATE);
                    length = (int)strlen(line);
                } else {
                    line[0] = '\0';
                    length = 0;
                }
                cursor = length;
                redrawInteractiveInput(output, &inputStart, line, cursor,
                                       oldLength);
                fflush(stdout);
            }
            continue;
        }
        if (wide == L'\t') {
            char prefix[MAX_PATH] = "";
            int start = cursor;
            int end = cursor;
            while (start > 0 && line[start - 1] != ' ' && line[start - 1] != '\t') start--;
            while (end < length && line[end] != ' ' && line[end] != '\t') end++;
            size_t prefixLength = (size_t)(cursor - start);
            if (prefixLength >= sizeof(prefix)) prefixLength = sizeof(prefix) - 1;
            memcpy(prefix, line + start, prefixLength);
            prefix[prefixLength] = '\0';
            if (!prefix[0]) continue;
            bool cycling = ctx->completionCount > 0 &&
                           start == ctx->completionStart &&
                           ctx->completionIndex < ctx->completionCount &&
                           strcmp(prefix, ctx->completion[ctx->completionIndex]) == 0;
            if (!cycling) {
                xshClearCompletionCandidates(ctx);
                ctx->completionStart = start;
                snprintf(ctx->completionPrefix, sizeof(ctx->completionPrefix), "%s", prefix);
            }
            char pattern[MAX_PATH], directory[MAX_PATH], mask[MAX_PATH];
            snprintf(pattern, sizeof(pattern), "%s*", prefix);
            char *slash = strrchr(pattern, '\\');
            if (!slash) slash = strrchr(pattern, '/');
            if (slash) {
                snprintf(directory, sizeof(directory), "%s", pattern);
                directory[(size_t)(slash - pattern)] = '\0';
                snprintf(mask, sizeof(mask), "%s", slash + 1);
            } else {
                snprintf(directory, sizeof(directory), ".");
                snprintf(mask, sizeof(mask), "%s", pattern);
            }
            char search[MAX_PATH];
            makePath(search, sizeof(search), directory, mask);
            if (!cycling) {
                WCHAR wideSearch[MAX_PATH * 2] = {0};
                if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                         search, -1, wideSearch,
                                         (int)(sizeof(wideSearch) /
                                               sizeof(wideSearch[0]))))
                    MultiByteToWideChar(CP_ACP, 0, search, -1, wideSearch,
                                        (int)(sizeof(wideSearch) /
                                              sizeof(wideSearch[0])));
                WIN32_FIND_DATAW data;
                HANDLE find = FindFirstFileW(wideSearch, &data);
                if (find != INVALID_HANDLE_VALUE) {
                    do {
                        char fileName[MAX_PATH * 2] = "";
                        if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
                                                data.cFileName, -1,
                                                fileName, sizeof(fileName),
                                                NULL, NULL))
                            continue;
                        if (isDotEntry(fileName)) continue;
                        char pathPrefix[MAX_PATH] = "", completed[MAX_PATH] = "";
                        if (slash) {
                            size_t pathPrefixLength = (size_t)(slash - pattern + 1);
                            memcpy(pathPrefix, prefix, pathPrefixLength);
                            pathPrefix[pathPrefixLength] = '\0';
                        }
                        snprintf(completed, sizeof(completed), "%s%s", pathPrefix,
                                 fileName);
                        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                            appendText(completed, sizeof(completed), "\\");
                        addCompletionCandidate(ctx, completed);
                    } while (FindNextFileW(find, &data));
                    FindClose(find);
                }
                char firstWord[MAX_PATH] = "";
                const char *wordEnd = line;
                while (*wordEnd == ' ' || *wordEnd == '\t') wordEnd++;
                const char *wordStart = wordEnd;
                while (*wordEnd && *wordEnd != ' ' && *wordEnd != '\t') wordEnd++;
                size_t wordLength = (size_t)(wordEnd - wordStart);
                if (wordLength < sizeof(firstWord)) {
                    memcpy(firstWord, wordStart, wordLength);
                    firstWord[wordLength] = '\0';
                }
                char completionName[256], completion[MAX_ENV_VALUE] = "";
                snprintf(completionName, sizeof(completionName), "XSH_COMPLETE_%s",
                         firstWord);
                if (getEnvironmentValue(completionName, completion, sizeof(completion))) {
                    if (_strnicmp(completion, "W:", 2) == 0) {
                        char *items = completion + 2;
                        char *context = NULL;
                        for (char *item = strtok_s(items, " ", &context); item;
                             item = strtok_s(NULL, " ", &context))
                            if (_strnicmp(item, prefix, strlen(prefix)) == 0)
                                addCompletionCandidate(ctx, item);
                    }
                }
                Command *commands = ctx->mode == SHELL_MODE_POSIX
                    ? g_PosixCommands : g_Commands;
                for (Command *command = commands; command->name; command++)
                    if (_strnicmp(command->name, prefix, strlen(prefix)) == 0)
                        addCompletionCandidate(ctx, command->name);
            }
            if (ctx->completionCount) {
                if (!cycling && ctx->completionCount > 1) {
                    char common[MAX_PATH] = "";
                    commonCompletionPrefix(ctx, common, sizeof(common));
                    if (strlen(common) > strlen(prefix)) {
                        int oldLength = length;
                        if (!replaceInteractiveRange(line, lineSize, start, end, common,
                                                     &length, &cursor)) continue;
                        redrawInteractiveInput(output, &inputStart, line, cursor,
                                               oldLength);
                        xshClearCompletionCandidates(ctx);
                        fflush(stdout);
                        continue;
                    }
                }
                if (cycling)
                    ctx->completionIndex = (ctx->completionIndex + 1) % ctx->completionCount;
                else ctx->completionIndex = 0;
                int oldLength = length;
                if (!replaceInteractiveRange(line, lineSize, start, end,
                                             ctx->completion[ctx->completionIndex],
                                             &length, &cursor)) continue;
                redrawInteractiveInput(output, &inputStart, line, cursor,
                                       oldLength);
                line[length] = '\0';
            } else xshClearCompletionCandidates(ctx);
            fflush(stdout);
            continue;
        }
        if (wide == L'\r') {
            putchar('\n');
            line[length] = '\0';
            return true;
        }
        if (wide == L'\b') {
            if (cursor > 0) {
                bool atEnd = cursor == length;
                int oldLength = length;
                int characterLength = previousUtf8CharacterLength(line, cursor);
                memmove(line + cursor - characterLength, line + cursor,
                        (size_t)(length - cursor + 1));
                length -= characterLength;
                cursor -= characterLength;
                if (atEnd) {
                    erasePreviousConsoleCharacter(output);
                    updateInputStartAfterAppend(output, &inputStart, cursor);
                } else {
                    redrawInteractiveInput(output, &inputStart, line, cursor,
                                           oldLength);
                }
            }
            continue;
        }
        if (wide == 0 || wide == 224) {
            wchar_t code = _getwch();
            if ((code == 72 || code == 80) && ctx->historyCount > 0) {
                if (code == 72 && historyIndex > 0) historyIndex--;
                else if (code == 80 && historyIndex < ctx->historyCount) historyIndex++;
                while (length > 0) {
                    printf("\b \b");
                    length--;
                }
                if (historyIndex < ctx->historyCount) {
                    strncpy_s(line, lineSize, ctx->history[historyIndex], _TRUNCATE);
                    length = (int)strlen(line);
                    fputs(line, stdout);
                } else line[0] = '\0';
                cursor = length;
                fflush(stdout);
            } else if (code == 75 && cursor > 0) {
                cursor -= previousUtf8CharacterLength(line, cursor);
                redrawInteractiveInput(output, &inputStart, line, cursor, length);
            } else if (code == 115 && cursor > 0) { /* Ctrl+Left: word back */
                while (cursor > 0 && isspace((unsigned char)line[cursor - 1])) cursor--;
                while (cursor > 0 && !isspace((unsigned char)line[cursor - 1])) cursor--;
                redrawInteractiveInput(output, &inputStart, line, cursor, length);
            } else if (code == 77 && cursor < length) {
                cursor += utf8CharacterLength(line + cursor, length - cursor);
                redrawInteractiveInput(output, &inputStart, line, cursor, length);
            } else if (code == 116 && cursor < length) { /* Ctrl+Right: word forward */
                while (cursor < length && !isspace((unsigned char)line[cursor])) cursor++;
                while (cursor < length && isspace((unsigned char)line[cursor])) cursor++;
                redrawInteractiveInput(output, &inputStart, line, cursor, length);
            } else if (code == 71) {
                cursor = 0;
                redrawInteractiveInput(output, &inputStart, line, cursor, length);
            } else if (code == 79) {
                cursor = length;
                redrawInteractiveInput(output, &inputStart, line, cursor, length);
            } else if (code == 83 && cursor < length) {
                int oldLength = length;
                int characterLength = utf8CharacterLength(line + cursor,
                                                          length - cursor);
                memmove(line + cursor, line + cursor + characterLength,
                        (size_t)(length - cursor - characterLength + 1));
                length -= characterLength;
                redrawInteractiveInput(output, &inputStart, line, cursor, oldLength);
            } else if (code >= 59 && code <= 67 && ctx->historyCount) {
                int selected = (int)(code - 59);
                if (selected < ctx->historyCount) {
                    int oldLength = length;
                    strncpy_s(line, lineSize, ctx->history[selected], _TRUNCATE);
                    length = cursor = (int)strlen(line);
                    redrawInteractiveInput(output, &inputStart, line, cursor,
                                           oldLength);
                    fflush(stdout);
                }
            }
            continue;
        }
        if (wide == 3) {
            printf("^C\n");
            line[0] = '\0';
            ctx->lastExitCode = 130;
            return true;
        }
        if (wide >= 32) {
            xshClearCompletionCandidates(ctx);
            char encoded[8] = "";
            WCHAR source[2] = {wide, L'\0'};
            int encodedLength = WideCharToMultiByte(CP_UTF8,
                                                   WC_ERR_INVALID_CHARS,
                                                   source, 1, encoded, sizeof(encoded),
                                                   NULL, NULL);
            if (encodedLength <= 0 || (size_t)length + (size_t)encodedLength >= lineSize)
                continue;
            bool appendAtEnd = cursor == length;
            memmove(line + cursor + encodedLength, line + cursor,
                    (size_t)(length - cursor + 1));
            memcpy(line + cursor, encoded, (size_t)encodedLength);
            int oldLength = length;
            length += encodedLength;
            cursor += encodedLength;
            if (appendAtEnd) {
                DWORD written = 0;
                WriteConsoleW(output, source, 1, &written, NULL);
                updateInputStartAfterAppend(output, &inputStart, cursor);
            } else {
                redrawInteractiveInput(output, &inputStart, line, cursor, oldLength);
            }
            fflush(stdout);
        }
    }
}

