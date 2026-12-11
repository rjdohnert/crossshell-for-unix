#include "xsh_expansion.h"

#include <ctype.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "xsh_internal.h"
#include "xsh_process.h"
static bool appendCmdExpansion(char *out, size_t outSize, const char *value) {
    for (const char *cursor = value; *cursor; cursor++) {
        if (*cursor == '"') {
            if (!appendText(out, outSize, "^\"")) return false;
        } else {
            char one[2] = {*cursor, '\0'};
            if (!appendText(out, outSize, one)) return false;
        }
    }
    return true;
}

bool xshExpandLineMode(ShellContext *ctx, const char *input, char *output,
                           size_t outputSize, bool expandPercent,
                           bool expandDelayed, bool processEscapes) {
    output[0] = '\0';
    const char *trimmedInput = input;
    while (*trimmedInput == ' ' || *trimmedInput == '\t') trimmedInput++;
    bool forCommand = _strnicmp(trimmedInput, "for ", 4) == 0;
    bool percentMode = false;
    char literalVariable[MAX_ENV_VALUE] = {0};
    for (const char *cursor = input; *cursor; cursor++) {
        if (processEscapes && *cursor == '^' && cursor[1]) {
            if (expandPercent && cursor[1] == '%') {
                /* In cmd.exe, %VAR% expansion occurs before ^ escape handling. */
                continue;
            }
            cursor++;
            if (*cursor == '"') {
                if (!appendText(output, outputSize, "^\"")) return false;
            } else {
                char one[2] = {*cursor, '\0'};
                if (!appendText(output, outputSize, one)) return false;
            }
            continue;
        }
        if (*cursor == '%' && cursor[1] == '~' && ctx && ctx->batch) {
            const char *modifierEnd = cursor + 2;
            if (*modifierEnd == '$') {
                modifierEnd = strchr(modifierEnd + 1, ':');
                if (modifierEnd) modifierEnd++;
            } else {
                while (isalpha((unsigned char)*modifierEnd)) modifierEnd++;
            }
            if (modifierEnd && isdigit((unsigned char)*modifierEnd)) {
                char name[256] = "~";
                for (const char *modifier = cursor + 2; modifier < modifierEnd; modifier++) {
                    char one[2] = {*modifier, '\0'};
                    appendText(name, sizeof(name), one);
                }
                char digit[2] = {*modifierEnd, '\0'};
                appendText(name, sizeof(name), digit);
                char modifier[MAX_ENV_VALUE] = "";
                expandVariableName(ctx, name, modifier, sizeof(modifier));
                if (!appendCmdExpansion(output, outputSize, modifier)) return false;
                cursor = modifierEnd;
                continue;
            }
        }
        if (expandPercent && *cursor == '%' &&
            cursor[1] >= '0' && cursor[1] <= '9' &&
            ctx && ctx->batch) {
            int index = cursor[1] - '0';
            const char *value = ctx->batch->parameters[index];
            if (!value) value = "";
            if (cursor[2] == '~') cursor++;
            else {
                if (!appendCmdExpansion(output, outputSize, value)) return false;
                cursor++;
                continue;
            }
            char name[16];
            snprintf(name, sizeof(name), "~%d", index);
            cursor += 2;
            while (*cursor && isalpha((unsigned char)*cursor)) {
                char one[2] = {*cursor++, '\0'};
                appendText(name, sizeof(name), one);
            }
            cursor--;
            char modifier[MAX_ENV_VALUE] = "";
            expandVariableName(ctx, name, modifier, sizeof(modifier));
            if (!appendCmdExpansion(output, outputSize, modifier)) return false;
            continue;
        }
        if (expandPercent && *cursor == '%' && cursor[1] == '*' && ctx && ctx->batch) {
            if (!appendCmdExpansion(output, outputSize,
                                    ctx->batch->allParameters)) return false;
            cursor++;
            continue;
        }
        if (expandPercent && *cursor == '%' && cursor[1] == '%' ) {
            char pair[2] = {'%', '\0'};
            if (!appendText(output, outputSize, pair)) return false;
            cursor++;
            continue;
        }
        if (expandPercent && forCommand && *cursor == '%' &&
            (isalpha((unsigned char)cursor[1]) || cursor[1] == '~')) {
            if (!appendText(output, outputSize, "%")) return false;
            continue;
        }
        if (*cursor == '%' && expandPercent) {
            if (ctx && ctx->batch && cursor[1] && cursor[1] != ' ' &&
                cursor[1] != '\t' && cursor[1] == '*') {
                if (!appendCmdExpansion(output, outputSize,
                                        ctx->batch->allParameters)) return false;
                cursor++;
                continue;
            }
            if (!percentMode) {
                literalVariable[0] = '\0';
                percentMode = true;
            } else {
                char replacement[MAX_ENV_VALUE] = {0};
                expandVariableName(ctx, literalVariable, replacement, sizeof(replacement));
                if (!ctx->batch && !replacement[0]) {
                    char probe[MAX_ENV_VALUE];
                    if (!getEnvironmentValue(literalVariable, probe, sizeof(probe))) {
                        if (!appendText(output, outputSize, "%") ||
                            !appendText(output, outputSize, literalVariable) ||
                            !appendText(output, outputSize, "%")) return false;
                        percentMode = false;
                        continue;
                    }
                }
                if (!appendCmdExpansion(output, outputSize, replacement)) return false;
                percentMode = false;
            }
            continue;
        }
        if (percentMode) {
            char one[2] = {*cursor, '\0'};
            if (!appendText(literalVariable, sizeof(literalVariable), one)) return false;
            continue;
        }
        if (expandDelayed && ctx && ctx->delayedExpansion && *cursor == '!') {
            const char *end = strchr(cursor + 1, '!');
            if (end) {
                char name[MAX_ENV_VALUE] = {0};
                size_t length = (size_t)(end - (cursor + 1));
                if (length >= sizeof(name)) return false;
                memcpy(name, cursor + 1, length);
                name[length] = '\0';
                char replacement[MAX_ENV_VALUE] = {0};
                expandVariableName(ctx, name, replacement, sizeof(replacement));
                if (!appendCmdExpansion(output, outputSize, replacement)) return false;
                cursor = end;
                continue;
            }
        }
        char one[2] = {*cursor, '\0'};
        if (!appendText(output, outputSize, one)) return false;
    }
    if (percentMode) {
        if (!appendText(output, outputSize, "%")) return false;
        if (!appendText(output, outputSize, literalVariable)) return false;
    }
    return true;
}

bool xshExpandLine(ShellContext *ctx, const char *input, char *output,
                       size_t outputSize) {
    return xshExpandLineMode(ctx, input, output, outputSize, true, true, true);
}

static bool expandBraceWord(const char *word, char *out, size_t outSize) {
    const char *open = strchr(word, '{');
    if (!open || (open > word && open[-1] == '$')) {
        return appendText(out, outSize, word);
    }
    const char *close = strchr(open + 1, '}');
    if (!close) return appendText(out, outSize, word);
    char body[MAX_INPUT_BUFFER] = "";
    size_t bodyLength = (size_t)(close - open - 1);
    if (bodyLength >= sizeof(body)) return false;
    memcpy(body, open + 1, bodyLength);
    body[bodyLength] = '\0';
    char *range = strstr(body, "..");
    if (!range && !strchr(body, ',')) return appendText(out, outSize, word);
    char alternatives[MAX_ARGS][64];
    int alternativeCount = 0;
    if (range) {
        *range = '\0';
        char *start = body, *end = range + 2;
        if (isdigit((unsigned char)*start) || *start == '-') {
            int first = atoi(start), last = atoi(end), step = last >= first ? 1 : -1;
            for (int value = first;
                 (step > 0 ? value <= last : value >= last) && alternativeCount < MAX_ARGS;
                 value += step)
                snprintf(alternatives[alternativeCount++], 64, "%d", value);
        } else if (isalpha((unsigned char)*start) && isalpha((unsigned char)*end)) {
            int first = (unsigned char)*start, last = (unsigned char)*end;
            int step = last >= first ? 1 : -1;
            for (int value = first;
                 (step > 0 ? value <= last : value >= last) && alternativeCount < MAX_ARGS;
                 value += step)
                alternatives[alternativeCount++][0] = (char)value,
                alternatives[alternativeCount - 1][1] = '\0';
        } else return appendText(out, outSize, word);
    } else {
        char *context = NULL;
        for (char *item = strtok_s(body, ",", &context);
             item && alternativeCount < MAX_ARGS; item = strtok_s(NULL, ",", &context))
            snprintf(alternatives[alternativeCount++], 64, "%s", item);
    }
    for (int i = 0; i < alternativeCount; i++) {
        char candidate[MAX_INPUT_BUFFER] = "";
        if (open - word) appendText(candidate, sizeof(candidate), word);
        size_t prefixLength = (size_t)(open - word);
        candidate[prefixLength] = '\0';
        appendText(candidate, sizeof(candidate), alternatives[i]);
        appendText(candidate, sizeof(candidate), close + 1);
        char expanded[MAX_INPUT_BUFFER] = "";
        if (!expandBraceWord(candidate, expanded, sizeof(expanded))) return false;
        if (out[0]) appendText(out, outSize, " ");
        if (!appendText(out, outSize, expanded)) return false;
    }
    return true;
}

static bool expandBraceInput(const char *input, char *out, size_t outSize) {
    out[0] = '\0';
    char word[MAX_INPUT_BUFFER] = "";
    bool quote = false;
    for (const char *p = input;; p++) {
        char current = *p;
        if (current == '"' || current == '\'') quote = !quote;
        if (current == '\0' || (!quote &&
            (current == ' ' || current == '\t' || current == '\n'))) {
            if (word[0]) {
                char expanded[MAX_INPUT_BUFFER] = "";
                if (!expandBraceWord(word, expanded, sizeof(expanded))) return false;
                if (!appendText(out, outSize, expanded)) return false;
                word[0] = '\0';
            }
            if (!current) break;
            char separator[2] = {current, '\0'};
            if (!appendText(out, outSize, separator)) return false;
        } else {
            char one[2] = {current, '\0'};
            if (!appendText(word, sizeof(word), one)) return false;
        }
    }
    return true;
}

static const char *findPosixClosingParenthesis(const char *open) {
    int depth = 1;
    bool singleQuoted = false, doubleQuoted = false;
    for (const char *cursor = open + 1; *cursor; cursor++) {
        if (*cursor == '\\' && cursor[1] && !singleQuoted) {
            cursor++;
            continue;
        }
        if (*cursor == '\'' && !doubleQuoted) singleQuoted = !singleQuoted;
        else if (*cursor == '"' && !singleQuoted) doubleQuoted = !doubleQuoted;
        if (singleQuoted || doubleQuoted) continue;
        if (*cursor == '(') depth++;
        else if (*cursor == ')' && --depth == 0) return cursor;
    }
    return NULL;
}

static const char *findArithmeticClosing(const char *expression) {
    int depth = 0;
    bool singleQuoted = false, doubleQuoted = false;
    for (const char *cursor = expression; *cursor; cursor++) {
        if (*cursor == '\\' && cursor[1]) {
            cursor++;
            continue;
        }
        if (*cursor == '\'' && !doubleQuoted) singleQuoted = !singleQuoted;
        else if (*cursor == '"' && !singleQuoted) doubleQuoted = !doubleQuoted;
        if (singleQuoted || doubleQuoted) continue;
        if (*cursor == '(') depth++;
        else if (*cursor == ')' && depth) depth--;
        else if (*cursor == ')' && cursor[1] == ')') return cursor;
    }
    return NULL;
}

static void applyPatternSubstitution(char *value, size_t valueSize,
                                       const char *operatorCode,
                                       const char *parameterWord) {
    size_t n = strlen(value);
    if (operatorCode[0] == '#') {
        bool longest = operatorCode[1] == '#';
        if (longest) {
            for (size_t len = n + 1; len-- > 0;) {
                char prefix[MAX_ENV_VALUE];
                if (len >= sizeof(prefix)) continue;
                memcpy(prefix, value, len);
                prefix[len] = '\0';
                if (xshGlobMatches(parameterWord, prefix)) {
                    memmove(value, value + len, n - len + 1);
                    return;
                }
            }
        } else {
            for (size_t len = 0; len <= n; len++) {
                char prefix[MAX_ENV_VALUE];
                if (len >= sizeof(prefix)) break;
                memcpy(prefix, value, len);
                prefix[len] = '\0';
                if (xshGlobMatches(parameterWord, prefix)) {
                    memmove(value, value + len, n - len + 1);
                    return;
                }
            }
        }
    } else if (operatorCode[0] == '%') {
        bool longest = operatorCode[1] == '%';
        if (longest) {
            for (size_t pos = 0; pos <= n; pos++) {
                if (xshGlobMatches(parameterWord, value + pos)) {
                    value[pos] = '\0';
                    return;
                }
            }
        } else {
            for (size_t pos = n + 1; pos-- > 0;) {
                if (xshGlobMatches(parameterWord, value + pos)) {
                    value[pos] = '\0';
                    return;
                }
            }
        }
    } else if (operatorCode[0] == '/') {
        bool replaceAll = operatorCode[1] == '/';
        char wordCopy[MAX_ENV_VALUE];
        snprintf(wordCopy, sizeof(wordCopy), "%s", parameterWord);
        char *slash = strchr(wordCopy, '/');
        const char *rep = "";
        if (slash) {
            *slash = '\0';
            rep = slash + 1;
        }
        const char *pat = wordCopy;
        if (!pat[0]) return;
        char result[MAX_ENV_VALUE] = "";
        size_t pos = 0;
        bool replaced = false;
        while (pos < n) {
            bool matched = false;
            if (!replaced || replaceAll) {
                for (size_t len = n - pos; len >= 1; len--) {
                    char sub[MAX_ENV_VALUE];
                    if (len >= sizeof(sub)) continue;
                    memcpy(sub, value + pos, len);
                    sub[len] = '\0';
                    if (xshGlobMatches(pat, sub)) {
                        appendText(result, sizeof(result), rep);
                        pos += len;
                        matched = true;
                        replaced = true;
                        break;
                    }
                }
            }
            if (!matched) {
                char one[2] = {value[pos++], '\0'};
                appendText(result, sizeof(result), one);
            } else if (!replaceAll) {
                appendText(result, sizeof(result), value + pos);
                break;
            }
        }
        snprintf(value, valueSize, "%s", result);
    }
}

typedef struct ProcessSubWorker {
    HANDLE pipe;
    bool isInput; /* true: <(cmd) writes to pipe; false: >(cmd) reads from pipe */
    char command[MAX_INPUT_BUFFER];
    char *envBlock;
} ProcessSubWorker;

static DWORD WINAPI processSubWorkerThread(void *opaque) {
    ProcessSubWorker *worker = (ProcessSubWorker *)opaque;
    if (ConnectNamedPipe(worker->pipe, NULL) ||
        GetLastError() == ERROR_PIPE_CONNECTED) {
        char app[MAX_PATH] = "";
        if (GetModuleFileNameA(NULL, app, sizeof(app))) {
            char *args[] = {app, (char *)"--posix", (char *)"/D", (char *)"/Q",
                            (char *)"/C", worker->command, NULL};
            char cmdLine[MAX_INPUT_BUFFER] = "";
            if (xshBuildWindowsCommandLine(6, args, 0, cmdLine, sizeof(cmdLine))) {
                SetHandleInformation(worker->pipe, HANDLE_FLAG_INHERIT,
                                     HANDLE_FLAG_INHERIT);
                STARTUPINFOA si = {0};
                si.cb = sizeof(si);
                si.dwFlags = STARTF_USESTDHANDLES;
                si.hStdInput = worker->isInput
                    ? GetStdHandle(STD_INPUT_HANDLE) : worker->pipe;
                si.hStdOutput = worker->isInput
                    ? worker->pipe : GetStdHandle(STD_OUTPUT_HANDLE);
                si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
                PROCESS_INFORMATION pi = {0};
                if (CreateProcessA(app, cmdLine, NULL, NULL, TRUE,
                                   CREATE_NEW_PROCESS_GROUP, worker->envBlock,
                                   NULL, &si, &pi)) {
                    WaitForSingleObject(pi.hProcess, INFINITE);
                    CloseHandle(pi.hProcess);
                    CloseHandle(pi.hThread);
                }
                SetHandleInformation(worker->pipe, HANDLE_FLAG_INHERIT, 0);
            }
        }
        FlushFileBuffers(worker->pipe);
        DisconnectNamedPipe(worker->pipe);
    }
    CloseHandle(worker->pipe);
    free(worker->envBlock);
    free(worker);
    return 0;
}

static bool appendPosixExpansion(char *out, size_t outSize, const char *value,
                                 bool doubleQuoted) {
    for (const char *cursor = value; *cursor; cursor++) {
        if (doubleQuoted && *cursor == '*') {
            char one[2] = {XSH_QUOTED_STAR, '\0'};
            if (!appendText(out, outSize, one)) return false;
            continue;
        }
        if (doubleQuoted && *cursor == '?') {
            char one[2] = {XSH_QUOTED_QUESTION, '\0'};
            if (!appendText(out, outSize, one)) return false;
            continue;
        }
        if (doubleQuoted && *cursor == '[') {
            char one[2] = {XSH_QUOTED_BRACKET, '\0'};
            if (!appendText(out, outSize, one)) return false;
            continue;
        }
        if (*cursor == '\\' || *cursor == '"' ||
            (!doubleQuoted && *cursor == '\'')) {
            if (!appendText(out, outSize, "\\")) return false;
        }
        char one[2] = {*cursor, '\0'};
        if (!appendText(out, outSize, one)) return false;
    }
    return true;
}

bool xshExpandPosixLine(ShellContext *ctx, const char *input, char *output, size_t outputSize) {
    char braceExpanded[MAX_INPUT_BUFFER];
    if (!expandBraceInput(input, braceExpanded, sizeof(braceExpanded))) return false;
    input = braceExpanded;
    output[0] = '\0';
    bool singleQuoted = false;
    bool doubleQuoted = false;
    for (const char *p = input; *p; p++) {
        if (!singleQuoted && !doubleQuoted && *p == '{') {
            const char *close = strchr(p + 1, '}');
            if (close) {
                char body[MAX_INPUT_BUFFER] = "";
                size_t length = (size_t)(close - (p + 1));
                if (length < sizeof(body)) {
                    memcpy(body, p + 1, length);
                    body[length] = '\0';
                    char *range = strstr(body, "..");
                    if (strchr(body, ',') || range) {
                        char *items[MAX_ARGS];
                        int count = 0;
                        if (range) {
                            *range = '\0';
                            char *start = body;
                            char *end = range + 2;
                            if (isdigit((unsigned char)*start) || *start == '-') {
                                int first = atoi(start), last = atoi(end), step = last >= first ? 1 : -1;
                                for (int number = first;
                                     (step > 0 ? number <= last : number >= last) && count < MAX_ARGS;
                                     number += step) {
                                    items[count] = malloc(32);
                                    snprintf(items[count++], 32, "%d", number);
                                }
                            } else if (isalpha((unsigned char)*start) && isalpha((unsigned char)*end)) {
                                int first = (unsigned char)*start, last = (unsigned char)*end;
                                int step = last >= first ? 1 : -1;
                                for (int character = first;
                                     (step > 0 ? character <= last : character >= last) && count < MAX_ARGS;
                                     character += step) {
                                    items[count] = malloc(2);
                                    items[count][0] = (char)character;
                                    items[count++][1] = '\0';
                                }
                            }
                        } else {
                            char *context = NULL;
                            for (char *item = strtok_s(body, ",", &context); item && count < MAX_ARGS;
                                 item = strtok_s(NULL, ",", &context))
                                items[count++] = item;
                        }
                        size_t prefixEnd = strlen(output);
                        size_t prefixStart = prefixEnd;
                        while (prefixStart > 0 && !isspace((unsigned char)output[prefixStart - 1]))
                            prefixStart--;
                        char wordPrefix[MAX_INPUT_BUFFER] = "";
                        memcpy(wordPrefix, output + prefixStart, prefixEnd - prefixStart);
                        wordPrefix[prefixEnd - prefixStart] = '\0';
                        for (int i = 0; i < count; i++) {
                            if (i > 0) {
                                appendText(output, outputSize, " ");
                                appendText(output, outputSize, wordPrefix);
                            }
                            appendText(output, outputSize, items[i]);
                            if (range) free(items[i]);
                        }
                        p = close;
                        continue;
                    }
                }
            }
        }
        if (!singleQuoted && (p[0] == '<' || p[0] == '>') && p[1] == '(') {
            bool captureInput = p[0] == '<';
            const char *close = findPosixClosingParenthesis(p + 1);
            if (!close) return false;
            char command[MAX_INPUT_BUFFER] = "";
            size_t length = (size_t)(close - (p + 2));
            if (length >= sizeof(command)) return false;
            memcpy(command, p + 2, length);
            command[length] = '\0';
            static volatile LONG pipeSeq = 0;
            LONG seq = InterlockedIncrement(&pipeSeq);
            char pipeName[MAX_PATH];
            snprintf(pipeName, sizeof(pipeName), "\\\\.\\pipe\\xsh-psub-%lu-%ld",
                     GetCurrentProcessId(), seq);
            DWORD openMode = captureInput ? PIPE_ACCESS_OUTBOUND : PIPE_ACCESS_INBOUND;
            HANDLE pipe = CreateNamedPipeA(pipeName, openMode,
                                           PIPE_TYPE_BYTE | PIPE_WAIT, 1,
                                           65536, 65536, 0, NULL);
            if (pipe == INVALID_HANDLE_VALUE) return false;
            ProcessSubWorker *worker = malloc(sizeof(ProcessSubWorker));
            if (!worker) {
                CloseHandle(pipe);
                return false;
            }
            worker->pipe = pipe;
            worker->isInput = captureInput;
            snprintf(worker->command, sizeof(worker->command), "%s", command);
            if (!xshBuildPosixEnvironmentBlock(ctx, &worker->envBlock)) {
                fprintf(stderr, "xsh: unable to build process-substitution environment\n");
                free(worker);
                CloseHandle(pipe);
                return false;
            }
            HANDLE thread = CreateThread(NULL, 0, processSubWorkerThread, worker, 0, NULL);
            if (!thread) {
                free(worker->envBlock);
                free(worker);
                CloseHandle(pipe);
                return false;
            }
            CloseHandle(thread);
            if (!appendPosixExpansion(output, outputSize, pipeName, true)) return false;
            p = close;
            continue;
        }
        if (*p == '\'') {
            singleQuoted = !singleQuoted;
            if (!appendText(output, outputSize, "'")) return false;
            continue;
        }
        if (*p == '"') {
            doubleQuoted = !doubleQuoted;
            if (!appendText(output, outputSize, "\"")) return false;
            continue;
        }
        if (*p == '\\' && p[1] && !singleQuoted) {
            if (doubleQuoted && !strchr("$`\"\\\n", p[1])) {
                if (!appendText(output, outputSize, "\\")) return false;
                continue;
            }
            char one[2] = {*++p, '\0'};
            if (!appendText(output, outputSize, one)) return false;
            continue;
        }
        if (*p == '`' && !singleQuoted) {
            const char *close = strchr(p + 1, '`');
            if (!close) return false;
            char command[MAX_INPUT_BUFFER] = "";
            size_t commandLength = (size_t)(close - (p + 1));
            if (commandLength >= sizeof(command)) return false;
            memcpy(command, p + 1, commandLength);
            command[commandLength] = '\0';
            char opening[] = "$(";
            char transformed[MAX_INPUT_BUFFER] = "";
            appendText(transformed, sizeof(transformed), opening);
            appendText(transformed, sizeof(transformed), command);
            appendText(transformed, sizeof(transformed), ")");
            char substituted[MAX_INPUT_BUFFER] = "";
            if (!xshExpandPosixLine(ctx, transformed, substituted, sizeof(substituted))) return false;
            if (!appendPosixExpansion(output, outputSize, substituted,
                                      doubleQuoted)) return false;
            p = close;
            continue;
        }
        if (*p == '$' && p[1] == '\'' && !singleQuoted) {
            p += 2;
            char quoteValue[MAX_INPUT_BUFFER] = "";
            while (*p && *p != '\'') {
                if (*p == '\\' && p[1]) {
                    char translated = 0;
                    switch (*++p) {
                        case 'a': translated = '\a'; break;
                        case 'b': translated = '\b'; break;
                        case 'f': translated = '\f'; break;
                        case 'n': translated = '\n'; break;
                        case 'r': translated = '\r'; break;
                        case 't': translated = '\t'; break;
                        case 'v': translated = '\v'; break;
                        case '\\': translated = '\\'; break;
                        case '\'': translated = '\''; break;
                        default: translated = *p; break;
                    }
                    char one[2] = {translated, '\0'};
                    appendText(quoteValue, sizeof(quoteValue), one);
                } else {
                    char one[2] = {*p, '\0'};
                    appendText(quoteValue, sizeof(quoteValue), one);
                }
                p++;
            }
            appendPosixExpansion(output, outputSize, quoteValue, doubleQuoted);
            continue;
        }
        if (*p == '$' && !singleQuoted) {
            if (p[1] == '{') {
                const char *braceEnd = strchr(p + 2, '}');
                if (!braceEnd) return false;
                char simpleName[MAX_ENV_VALUE] = "";
                size_t simpleLength = (size_t)(braceEnd - (p + 2));
                if (simpleLength < sizeof(simpleName)) {
                    memcpy(simpleName, p + 2, simpleLength);
                    simpleName[simpleLength] = '\0';
                    for (size_t i = 0; i < simpleLength; i++)
                        if (!isalnum((unsigned char)simpleName[i]) && simpleName[i] != '_')
                            simpleLength = 0;
                    if (simpleLength && !isdigit((unsigned char)simpleName[0])) {
                        char simpleValue[MAX_ENV_VALUE] = "";
                        getEnvironmentValue(simpleName, simpleValue, sizeof(simpleValue));
                        if (!appendPosixExpansion(output, outputSize, simpleValue,
                                                  doubleQuoted)) return false;
                        p = braceEnd;
                        continue;
                    }
                }
            }
            if (p[1] == '(' && p[2] != '(') {
                const char *close = findPosixClosingParenthesis(p + 1);
                if (!close) return false;
                char command[MAX_INPUT_BUFFER] = "";
                size_t length = (size_t)(close - (p + 2));
                if (length >= sizeof(command)) return false;
                memcpy(command, p + 2, length);
                command[length] = '\0';
                char path[MAX_PATH] = "";
                GetTempPathA(sizeof(path), path);
                char temporary[MAX_PATH] = "";
                if (!GetTempFileNameA(path, "xsh", 0, temporary)) return false;
                int saved = _dup(_fileno(stdout));
                int file = -1;
                _sopen_s(&file, temporary, _O_WRONLY | _O_TRUNC | _O_TEXT,
                         _SH_DENYNO, _S_IWRITE);
                fflush(stdout);
                _dup2(file, _fileno(stdout));
                int subResult = executePosixSubshell(ctx, command);
                ctx->lastExitCode = subResult;
                fflush(stdout);
                _dup2(saved, _fileno(stdout));
                _close(saved);
                _close(file);
                FILE *capture = NULL;
                char captured[MAX_ENV_VALUE] = "";
                if (fopen_s(&capture, temporary, "r") == 0) {
                    size_t read = fread(captured, 1, sizeof(captured) - 1, capture);
                    captured[read] = '\0';
                    fclose(capture);
                }
                DeleteFileA(temporary);
                while (captured[0] &&
                       (captured[strlen(captured) - 1] == '\n' ||
                        captured[strlen(captured) - 1] == '\r'))
                    captured[strlen(captured) - 1] = '\0';
                if (!appendPosixExpansion(output, outputSize, captured,
                                          doubleQuoted)) return false;
                p = close;
                continue;
            }
            if (p[1] == '(' && p[2] == '(') {
                const char *close = findArithmeticClosing(p + 3);
                if (!close) return false;
                size_t length = (size_t)(close - (p + 3));
                char expression[MAX_INPUT_BUFFER];
                if (length >= sizeof(expression)) return false;
                memcpy(expression, p + 3, length);
                expression[length] = '\0';
                char expandedExpression[MAX_INPUT_BUFFER];
                if (strchr(expression, '$')) {
                    if (!xshExpandPosixLine(ctx, expression, expandedExpression, sizeof(expandedExpression)))
                        return false;
                    snprintf(expression, sizeof(expression), "%s", expandedExpression);
                }
                bool valid = false;
                double value = floatingArithmeticValue(expression, &valid);
                char formatted[128];
                if (!valid || !formatArithmeticResult(formatted, sizeof(formatted), value))
                    return false;
                if (!appendText(output, outputSize, formatted)) return false;
                p = close + 1;
                continue;
            }
            char name[MAX_ENV_VALUE] = "";
            size_t nameLength = 0;
            const char *end = p;
            bool braced = p[1] == '{';
            if (braced) end = strchr(p + 2, '}');
            else {
                end = p + 1;
                if (*end == '?' || *end == '$' || *end == '#' || *end == '!' ||
                    *end == '@' || *end == '*' ||
                    (*end >= '0' && *end <= '9')) {
                    name[nameLength++] = *end++;
                } else while (isalnum((unsigned char)*end) || *end == '_') {
                    if (nameLength + 1 < sizeof(name)) name[nameLength++] = *end;
                    end++;
                }
            }
            if (braced && end) {
                size_t length = (size_t)(end - (p + 2));
                if (length >= sizeof(name)) return false;
                memcpy(name, p + 2, length);
                name[length] = '\0';
            } else name[nameLength] = '\0';
            bool lengthExpansion = braced && name[0] == '#' && name[1];
            bool indirect = braced && name[0] == '!';
            if (lengthExpansion || indirect) memmove(name, name + 1, strlen(name));
            const char *parameterOperator = NULL;
            for (const char *candidate = name; *candidate; candidate++) {
                if (candidate != name && strchr(":#%/-?+= ", *candidate)) {
                    parameterOperator = candidate;
                    break;
                }
            }
            char parameterWord[MAX_ENV_VALUE] = "";
            char operatorCode[4] = "";
            if (parameterOperator) {
                snprintf(parameterWord, sizeof(parameterWord), "%s",
                         parameterOperator +
                         (parameterOperator[0] == ':' ||
                          parameterOperator[1] == parameterOperator[0] ? 2 : 1));
                operatorCode[0] = *parameterOperator;
                if (parameterOperator[0] == ':' || parameterOperator[1] == ':' ||
                    parameterOperator[1] == '/' ||
                    parameterOperator[1] == parameterOperator[0])
                    operatorCode[1] = parameterOperator[1];
                ((char *)parameterOperator)[0] = '\0';
            }
            char value[MAX_ENV_VALUE] = "";
            bool parameterSet = false;
            bool countArray = false;
            char *arrayOpen = strchr(name, '[');
            if (lengthExpansion && arrayOpen) {
                countArray = true;
            }
            bool allDigits = name[0] != '\0';
            for (size_t d = 0; name[d]; d++) {
                if (!isdigit((unsigned char)name[d])) {
                    allDigits = false;
                    break;
                }
            }
            if (arrayOpen) {
                char *close = strchr(arrayOpen, ']');
                if (close) {
                    *close = '\0';
                    *arrayOpen++ = '\0';
                    if (countArray && strcmp(arrayOpen, "@") == 0) {
                        snprintf(value, sizeof(value), "%d", arrayLength(name));
                        parameterSet = true;
                    } else if (strcmp(arrayOpen, "@") == 0 || strcmp(arrayOpen, "*") == 0) {
                        ArrayEntry entries[MAX_ARGS];
                        int entryCount = collectArrayEntries(name, entries, MAX_ARGS);
                        for (int entry = 0; entry < entryCount; entry++) {
                            if (entry) appendText(value, sizeof(value), " ");
                            appendText(value, sizeof(value), entries[entry].value);
                        }
                        parameterSet = entryCount > 0;
                    } else parameterSet = getArrayValue(name, arrayOpen, value, sizeof(value));
                }
            } else if (ctx->batch && allDigits) {
                int position = atoi(name);
                if (position >= 0 && position < ctx->batch->argumentCount &&
                    ctx->batch->arguments[position]) {
                    snprintf(value, sizeof(value), "%s", ctx->batch->arguments[position]);
                    parameterSet = true;
                }
            } else if (ctx->batch && (name[0] == '@' || name[0] == '*') && !name[1]) {
                if (name[0] == '@' && doubleQuoted) {
                    if (ctx->batch->argumentCount <= 1) {
                        size_t outLen = strlen(output);
                        const char *afterVar = braced ? (end + 1) : end;
                        if (outLen > 0 && output[outLen - 1] == '"' &&
                            afterVar && *afterVar == '"') {
                            output[outLen - 1] = '\0';
                            doubleQuoted = false;
                            p = afterVar;
                            continue;
                        }
                    } else {
                        for (int argIdx = 1; argIdx < ctx->batch->argumentCount; argIdx++) {
                            if (argIdx > 1 && !appendText(output, outputSize, "\" \""))
                                return false;
                            if (!appendPosixExpansion(output, outputSize,
                                                      ctx->batch->arguments[argIdx],
                                                      true))
                                return false;
                        }
                        p = braced ? end : end - 1;
                        continue;
                    }
                } else {
                    char sep[2] = {' ', '\0'};
                    if (name[0] == '*' && doubleQuoted) {
                        char ifs[64] = "";
                        if (getEnvironmentValue("IFS", ifs, sizeof(ifs))) {
                            sep[0] = ifs[0];
                        }
                    }
                    for (int argIdx = 1; argIdx < ctx->batch->argumentCount; argIdx++) {
                        if (argIdx > 1 && sep[0]) appendText(value, sizeof(value), sep);
                        appendText(value, sizeof(value), ctx->batch->arguments[argIdx]);
                    }
                    parameterSet = ctx->batch->argumentCount > 1;
                }
            }
            else if (name[0] == '?') {
                snprintf(value, sizeof(value), "%d", ctx->lastExitCode);
                parameterSet = true;
            }
            else if (name[0] == '$') {
                DWORD pid = (ctx && ctx->rootPid) ? ctx->rootPid : GetCurrentProcessId();
                snprintf(value, sizeof(value), "%lu", pid);
                parameterSet = true;
            }
            else if (strcmp(name, "BASHPID") == 0) {
                snprintf(value, sizeof(value), "%lu", GetCurrentProcessId());
                parameterSet = true;
            }
            else if (name[0] == '#' && !name[1]) {
                snprintf(value, sizeof(value), "%d", ctx->batch
                         ? (ctx->batch->argumentCount > 0
                            ? ctx->batch->argumentCount - 1 : 0) : 0);
                parameterSet = true;
            }
            else if (name[0] == '!' && !name[1]) {
                if (ctx->jobCount) {
                    snprintf(value, sizeof(value), "%lu",
                             ctx->jobs[ctx->jobCount - 1].processId);
                    parameterSet = true;
                }
            }
            else {
                char disciplineName[512], discipline[512] = "";
                snprintf(disciplineName, sizeof(disciplineName),
                         "XSH_DISCIPLINE_%s_get", name);
                if (getEnvironmentValue(disciplineName, discipline, sizeof(discipline)) &&
                    discipline[0] && g_ConsoleShell) {
                    ShellFunction *callback = findFunction(g_ConsoleShell, discipline);
                    if (callback) {
                        char *arguments[] = {(char *)discipline, (char *)name, NULL};
                        executeFunction(g_ConsoleShell, callback, 2, arguments);
                    }
                }
                if (indirect) {
                    char target[MAX_PATH] = "";
                    getEnvironmentValue(name, target, sizeof(target));
                    parameterSet = getEnvironmentValue(target, value, sizeof(value));
                } else parameterSet = getEnvironmentValue(name, value, sizeof(value));
                bool nullValue = value[0] == '\0';
                bool checkNull = operatorCode[0] == ':';
                char operation = checkNull ? operatorCode[1] : operatorCode[0];
                bool unsetOrNull = !parameterSet || (checkNull && nullValue);
                if (operation == '-' && unsetOrNull)
                    snprintf(value, sizeof(value), "%s", parameterWord);
                else if (operation == '=' && unsetOrNull) {
                    setPosixScalar(name, parameterWord);
                    snprintf(value, sizeof(value), "%s", parameterWord);
                } else if (operation == '?' && unsetOrNull) {
                    fprintf(stderr, "%s: %s\n", name,
                            parameterWord[0] ? parameterWord : "parameter not set");
                    return false;
                } else if (operation == '+')
                    snprintf(value, sizeof(value), "%s", unsetOrNull ? "" : parameterWord);
                else if (operatorCode[0] == ':') {
                    char *colon = strchr(parameterWord, ':');
                    long offset = strtol(parameterWord, NULL, 10);
                    long count = colon ? strtol(colon + 1, NULL, 10) : LONG_MAX;
                    size_t length = strlen(value);
                    size_t start = offset < 0
                        ? ((size_t)-offset > length ? 0 : length - (size_t)-offset)
                        : ((size_t)offset > length ? length : (size_t)offset);
                    size_t available = length - start;
                    size_t take = count == LONG_MAX ? available : (size_t)(count < 0 ? 0 : count);
                    if (take > available) take = available;
                    memmove(value, value + start, take);
                    value[take] = '\0';
                }
                else if (operatorCode[0] == '#' || operatorCode[0] == '%' ||
                         operatorCode[0] == '/') {
                    applyPatternSubstitution(value, sizeof(value), operatorCode,
                                             parameterWord);
                }
                if (!parameterOperator && !parameterSet) {
                    char nounset[8] = "";
                    if (getEnvironmentValue("XSH_SET_u", nounset, sizeof(nounset))) {
                        fprintf(stderr, "%s: unbound variable\n", name);
                        return false;
                    }
                }
                if (lengthExpansion) {
                    char length[32];
                    snprintf(length, sizeof(length), "%zu", strlen(value));
                    snprintf(value, sizeof(value), "%s", length);
                }
            }
            if (end && name[0]) {
                if (!appendPosixExpansion(output, outputSize, value,
                                          doubleQuoted)) return false;
                p = braced ? end : end - 1;
                continue;
            }
        }
        if (*p == '~' && (p == input || p[-1] == ' ')) {
            for (const char *home = ctx->homePath; *home; home++) {
                if (isspace((unsigned char)*home))
                    if (!appendText(output, outputSize, "\\")) return false;
                char one[2] = {*home, '\0'};
                if (!appendText(output, outputSize, one)) return false;
            }
            continue;
        }
        if ((singleQuoted || doubleQuoted) &&
            (*p == '*' || *p == '?' || *p == '[')) {
            char quoted = *p == '*' ? XSH_QUOTED_STAR :
                          *p == '?' ? XSH_QUOTED_QUESTION :
                                      XSH_QUOTED_BRACKET;
            char one[2] = {quoted, '\0'};
            if (!appendText(output, outputSize, one)) return false;
            continue;
        }
        char one[2] = {*p, '\0'};
        if (!appendText(output, outputSize, one)) return false;
    }
    return !singleQuoted && !doubleQuoted;
}

static bool globCharEqual(char a, char b, bool caseInsensitive) {
    if (caseInsensitive) {
        return tolower((unsigned char)a) == tolower((unsigned char)b);
    }
    return a == b;
}

bool xshGlobMatchesCase(const char *pattern, const char *name, bool caseInsensitive) {
    while (*pattern) {
        if (*pattern == '*') {
            while (*pattern == '*') pattern++;
            if (!*pattern) return true;
            while (*name) {
                if (xshGlobMatchesCase(pattern, name++, caseInsensitive)) return true;
            }
            return xshGlobMatchesCase(pattern, name, caseInsensitive);
        }
        if (*pattern == '?') {
            if (!*name) return false;
            pattern++;
            name++;
            continue;
        }
        if (*pattern == '[') {
            bool negate = pattern[1] == '!' || pattern[1] == '^';
            if (negate) pattern++;
            bool matched = false;
            pattern++;
            if (!*name) return false;
            unsigned char ch = (unsigned char)(caseInsensitive
                ? tolower((unsigned char)*name) : *name);
            while (*pattern && *pattern != ']') {
                if (pattern[1] == '-' && pattern[2] && pattern[2] != ']') {
                    unsigned char lo = (unsigned char)(caseInsensitive
                        ? tolower((unsigned char)pattern[0]) : pattern[0]);
                    unsigned char hi = (unsigned char)(caseInsensitive
                        ? tolower((unsigned char)pattern[2]) : pattern[2]);
                    if (ch >= lo && ch <= hi) matched = true;
                    pattern += 3;
                } else {
                    unsigned char pat = (unsigned char)(caseInsensitive
                        ? tolower((unsigned char)*pattern) : *pattern);
                    if (ch == pat) matched = true;
                    pattern++;
                }
            }
            if (*pattern == ']') pattern++;
            if (matched == negate) return false;
            name++;
            continue;
        }
        if (!globCharEqual(*pattern, *name, caseInsensitive)) return false;
        pattern++;
        name++;
    }
    return *name == '\0';
}

bool xshGlobMatches(const char *pattern, const char *name) {
    return xshGlobMatchesCase(pattern, name, false);
}

int xshExpandPosixGlobs(ShellContext *ctx, int argc, char **argv,
                            char storage[MAX_ARGS][MAX_PATH], char **expandedArgv) {
    int expandedCount = 0;
    char dotglobSetting[8] = "";
    char nocaseglobSetting[8] = "";
    bool dotglob = getEnvironmentValue("XSH_SHOPT_dotglob", dotglobSetting,
                                       sizeof(dotglobSetting));
    bool nocaseglob = getEnvironmentValue("XSH_SHOPT_nocaseglob", nocaseglobSetting,
                                          sizeof(nocaseglobSetting));
    for (int i = 0; i < argc && expandedCount < MAX_ARGS - 1; i++) {
        if (i == 0 || ctx->posixNoGlob || (!strchr(argv[i], '*') && !strchr(argv[i], '?') &&
                                 !strchr(argv[i], '['))) {
            snprintf(storage[expandedCount], MAX_PATH, "%s", argv[i]);
            expandedArgv[expandedCount] = storage[expandedCount];
            expandedCount++;
            continue;
        }
        char windowsPattern[MAX_PATH];
        char directory[MAX_PATH];
        char mask[MAX_PATH];
        if (!toWindowsPath(ctx, argv[i], windowsPattern, sizeof(windowsPattern))) continue;
        char *separator = strrchr(windowsPattern, '\\');
        if (separator) {
            *separator++ = '\0';
            snprintf(directory, sizeof(directory), "%s", windowsPattern);
            snprintf(mask, sizeof(mask), "%s", separator);
            makePath(windowsPattern, sizeof(windowsPattern), directory, "*");
        } else {
            snprintf(directory, sizeof(directory), ".");
            snprintf(mask, sizeof(mask), "%s", windowsPattern);
            snprintf(windowsPattern, sizeof(windowsPattern), "*");
        }
        char prefix[MAX_PATH] = "";
        const char *lastFwd = strrchr(argv[i], '/');
        const char *lastBwd = strrchr(argv[i], '\\');
        const char *lastSlash = lastFwd > lastBwd ? lastFwd : lastBwd;
        if (lastSlash) {
            size_t length = (size_t)(lastSlash - argv[i] + 1);
            if (length < sizeof(prefix)) {
                memcpy(prefix, argv[i], length);
                prefix[length] = '\0';
                for (char *s = prefix; *s; s++) {
                    if (*s == '\\') *s = '/';
                }
            }
        }
        WCHAR widePattern[MAX_PATH * 2];
        WIN32_FIND_DATAW data;
        HANDLE find = xshUtf8ToWide(windowsPattern, widePattern,
                                    (int)(sizeof(widePattern) / sizeof(widePattern[0])))
            ? FindFirstFileW(widePattern, &data)
            : INVALID_HANDLE_VALUE;
        int matches = 0;
        if (find != INVALID_HANDLE_VALUE) {
            do {
                char fileName[MAX_PATH] = "";
                if (!xshWideToUtf8(data.cFileName, fileName, sizeof(fileName))) continue;
                if (isDotEntry(fileName) ||
                    !xshGlobMatchesCase(mask, fileName, nocaseglob)) continue;
                if (!dotglob && fileName[0] == '.' &&
                    (!lastSlash ? argv[i][0] != '.' : lastSlash[1] != '.')) continue;
                snprintf(storage[expandedCount], MAX_PATH, "%s%s", prefix, fileName);
                expandedArgv[expandedCount] = storage[expandedCount];
                expandedCount++;
                matches++;
                if (expandedCount >= MAX_ARGS - 1) break;
            } while (FindNextFileW(find, &data));
            FindClose(find);
        }
        if (!matches) {
            char marker[128], setting[8] = "";
            snprintf(marker, sizeof(marker), "XSH_SHOPT_nullglob");
            if (!getEnvironmentValue(marker, setting, sizeof(setting))) {
                snprintf(marker, sizeof(marker), "XSH_SHOPT_failglob");
                if (getEnvironmentValue(marker, setting, sizeof(setting))) {
                    fprintf(stderr, "%s: no match: %s\n", argv[0], argv[i]);
                    return -1;
                }
                snprintf(storage[expandedCount], MAX_PATH, "%s", argv[i]);
                expandedArgv[expandedCount] = storage[expandedCount];
                expandedCount++;
            }
        }
    }
    expandedArgv[expandedCount] = NULL;
    return expandedCount;
}

void xshRestoreQuotedGlobCharacters(char *text) {
    for (; *text; text++) {
        if (*text == XSH_QUOTED_STAR) *text = '*';
        else if (*text == XSH_QUOTED_QUESTION) *text = '?';
        else if (*text == XSH_QUOTED_BRACKET) *text = '[';
    }
}

