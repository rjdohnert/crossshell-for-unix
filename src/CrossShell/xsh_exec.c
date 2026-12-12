#include "xsh_internal.h"
#include "xsh_expansion.h"
#include "xsh_parser.h"
#include "xsh_pipeline.h"
#include "xsh_process.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int ExecuteLineImplBody(ShellContext *self, char *line);
int ExecuteLineImpl(ShellContext *self, char *line);

static bool buildWindowsCommandLine(int argc, char **argv, int start,
                                    char *out, size_t outSize) {
    return xshBuildWindowsCommandLine(argc, argv, start, out, outSize);
}

static bool expandLineMode(ShellContext *ctx, const char *input, char *output,
                           size_t outputSize, bool expandPercent,
                           bool expandDelayed, bool processEscapes) {
    return xshExpandLineMode(ctx, input, output, outputSize, expandPercent,
                             expandDelayed, processEscapes);
}

bool parseFunctionDefinition(ShellContext *ctx, const char *line) {
    char copy[MAX_INPUT_BUFFER];
    snprintf(copy, sizeof(copy), "%s", line);
    char *name = trim(copy);
    bool ksh = strncmp(name, "function", 8) == 0 &&
               isspace((unsigned char)name[8]);
    if (ksh) name = trim(name + 8);
    char *parentheses = strstr(name, "()");
    if (!ksh && !parentheses) return false;
    char *body = strchr(name, '{');
    bool hasOpeningBrace = body != NULL;
    if (!body) {
        if (parentheses) body = strchr(parentheses + 2, '{');
        if (!parentheses || !body) return false;
        *parentheses = '\0';
    } else {
        if (parentheses) *parentheses = '\0';
        else {
            char *space = body - 1;
            while (space > name && isspace((unsigned char)*space)) *space-- = '\0';
            *body = '\0';
        }
    }
    name = trim(name);
    body = trim(body + 1);
    char *end = strrchr(body, '}');
    if (!hasOpeningBrace || !end) return false;
    *end = '\0';
    if (!name[0]) return false;
    installFunction(ctx, name, trim(body), false);
    return true;
}

static bool findConditionalOperator(const char *line, const char **operatorPosition, int *length) {
    return xshFindConditionalOperator(line, operatorPosition, length);
}

static bool findPosixAndOr(const char *line, const char **position, int *length) {
    bool singleQuoted = false, doubleQuoted = false;
    int depth = 0;
    int doubleBracketDepth = 0;
    for (const char *cursor = line; *cursor; cursor++) {
        if (*cursor == '\\' && cursor[1]) {
            cursor++;
            continue;
        }
        if (*cursor == '\'' && !doubleQuoted) singleQuoted = !singleQuoted;
        else if (*cursor == '"' && !singleQuoted) doubleQuoted = !doubleQuoted;
        if (singleQuoted || doubleQuoted) continue;
        if (cursor[0] == '[' && cursor[1] == '[' &&
            (cursor == line || isspace((unsigned char)cursor[-1])) &&
            isspace((unsigned char)cursor[2])) {
            doubleBracketDepth++;
            cursor++;
            continue;
        }
        if (doubleBracketDepth > 0 && cursor[0] == ']' && cursor[1] == ']' &&
            isspace((unsigned char)cursor[-1]) &&
            (!cursor[2] || isspace((unsigned char)cursor[2]) || cursor[2] == ';' ||
             cursor[2] == '&' || cursor[2] == '|')) {
            doubleBracketDepth--;
            cursor++;
            continue;
        }
        if (*cursor == '(') depth++;
        else if (*cursor == ')') depth--;
        else if (depth == 0 && doubleBracketDepth == 0 &&
                 ((cursor[0] == '&' && cursor[1] == '&') ||
                  (cursor[0] == '|' && cursor[1] == '|'))) {
            *position = cursor;
            *length = 2;
            return true;
        }
    }
    return false;
}

static int executePosixAndOr(ShellContext *ctx, char *line) {
    const char *operator = NULL;
    int operatorLength = 0;
    if (!findPosixAndOr(line, &operator, &operatorLength)) return -1;
    char command[MAX_INPUT_BUFFER];
    size_t length = (size_t)(operator - line);
    memcpy(command, line, length);
    command[length] = '\0';
    int result = ctx->ExecuteLine(ctx, trim(command));
    const char *cursor = operator + operatorLength;
    bool run = operator[0] == '&' ? result == 0 : result != 0;
    for (;;) {
        const char *next = NULL;
        int nextLength = 0;
        bool found = findPosixAndOr(cursor, &next, &nextLength);
        length = found ? (size_t)(next - cursor) : strlen(cursor);
        if (length >= sizeof(command)) return 2;
        if (run) {
            memcpy(command, cursor, length);
            command[length] = '\0';
            result = ctx->ExecuteLine(ctx, trim(command));
        }
        if (!found) return result;
        run = next[0] == '&' ? result == 0 : result != 0;
        cursor = next + nextLength;
    }
}

static int spawnProcessArguments(const char *application, int argc, char **argv, int start) {
    return xshSpawnProcessArguments(application, argc, argv, start,
                                    g_ConsoleShell, printWin32Error);
}

static int launchAssociatedDocument(const char *document, const char *arguments) {
    return xshLaunchAssociatedDocument(document, arguments);
}

int parseArguments(char *command, char **argv) {
    return xshParseArguments(command, argv, MAX_ARGS);
}

int parsePosixArguments(char *command, char **argv) {
    return xshParsePosixArguments(command, argv, MAX_ARGS);
}

static bool expandPosixLine(ShellContext *ctx, const char *input, char *output,
                            size_t outputSize) {
    return xshExpandPosixLine(ctx, input, output, outputSize);
}
static bool splitPosixFieldsByIfs(char *line) {
    char *firstEnd = line;
    bool firstQuote = false;
    while (*firstEnd) {
        if (*firstEnd == '\\' && firstEnd[1]) {
            firstEnd += 2;
            continue;
        }
        if (*firstEnd == '\'' || *firstEnd == '"') {
            firstQuote = !firstQuote;
            firstEnd++;
            continue;
        }
        if (!firstQuote && isspace((unsigned char)*firstEnd)) break;
        firstEnd++;
    }
    char *assignment = memchr(line, '=', (size_t)(firstEnd - line));
    if (assignment &&
        (assignment > line) &&
        (isalpha((unsigned char)line[0]) || line[0] == '_')) {
        bool validName = true;
        for (char *name = line; name < assignment; name++)
            if (!isalnum((unsigned char)*name) && *name != '_') validName = false;
        if (validName && (!*firstEnd || *firstEnd == '\0')) return true;
    }
    char ifs[64] = " \t\n";
    if (!getEnvironmentValue("IFS", ifs, sizeof(ifs))) {
        snprintf(ifs, sizeof(ifs), " \t\n");
    }
    bool singleQuoted = false, doubleQuoted = false;
    for (char *p = line; *p; p++) {
        if (*p == '\\' && !singleQuoted && p[1]) {
            p++;
            continue;
        }
        if (*p == '\'' && !doubleQuoted) {
            singleQuoted = !singleQuoted;
            continue;
        }
        if (*p == '"' && !singleQuoted) {
            doubleQuoted = !doubleQuoted;
            continue;
        }
        if (singleQuoted || doubleQuoted || !strchr(ifs, *p)) continue;
        bool whitespace = isspace((unsigned char)*p) != 0;
        char previous = *p;
        *p = ' ';
        if (whitespace) {
            char *next = p + 1;
            while (*next && strchr(ifs, *next) && isspace((unsigned char)*next))
                memmove(next, next + 1, strlen(next));
        } else if (p == line || isspace((unsigned char)p[-1]) ||
                   (previous != ' ' && p[1] != '\0' && strchr(ifs, p[1]))) {
            /* Non-whitespace IFS delimiters produce field boundaries. */
        }
    }
    return !singleQuoted && !doubleQuoted;
}

static bool posixCommandStartsWith(const char *line, const char *command) {
    while (isspace((unsigned char)*line)) line++;
    size_t length = strlen(command);
    return strncmp(line, command, length) == 0 &&
           (!line[length] || isspace((unsigned char)line[length]));
}

bool xshPosixBuiltinOverridden(const char *name) {
    if (!name || !*name) return false;
    char overrideList[MAX_ENV_VALUE] = "";
    if (!getEnvironmentValue("XSH_OVERRIDE_BUILTINS", overrideList,
                             sizeof(overrideList)))
        return false;
    const char *cursor = overrideList;
    while (*cursor) {
        while (*cursor == ' ' || *cursor == '\t' || *cursor == ',' ||
               *cursor == ';')
            cursor++;
        const char *start = cursor;
        while (*cursor && *cursor != ' ' && *cursor != '\t' &&
               *cursor != ',' && *cursor != ';')
            cursor++;
        size_t length = (size_t)(cursor - start);
        if (length == strlen(name) && memcmp(start, name, length) == 0)
            return true;
    }
    return false;
}

static bool isPosixShellInterpreter(const char *interpreter) {
    const char *base = strrchr(interpreter, '/');
    const char *backslash = strrchr(interpreter, '\\');
    if (backslash && (!base || backslash > base)) base = backslash;
    base = base ? base + 1 : interpreter;
    return _stricmp(base, "sh") == 0 || _stricmp(base, "sh.exe") == 0 ||
           _stricmp(base, "bash") == 0 || _stricmp(base, "bash.exe") == 0 ||
           _stricmp(base, "ksh") == 0 || _stricmp(base, "ksh.exe") == 0 ||
           _stricmp(base, "ash") == 0 || _stricmp(base, "ash.exe") == 0 ||
           _stricmp(base, "xsh") == 0 || _stricmp(base, "xsh.exe") == 0;
}

static bool isEnvInterpreter(const char *interpreter) {
    const char *base = strrchr(interpreter, '/');
    const char *backslash = strrchr(interpreter, '\\');
    if (backslash && (!base || backslash > base)) base = backslash;
    base = base ? base + 1 : interpreter;
    return _stricmp(base, "env") == 0 || _stricmp(base, "env.exe") == 0;
}

static int executeShebangIfPresent(ShellContext *ctx, const char *scriptPath,
                                   int argc, char **argv, bool *handled) {
    *handled = false;
    FILE *file = NULL;
    if (openFileUtf8(&file, scriptPath, "rb") != 0 || !file) return 0;
    char line[512] = "";
    size_t read = fread(line, 1, sizeof(line) - 1, file);
    fclose(file);
    line[read] = '\0';
    if (read < 2 || line[0] != '#' || line[1] != '!') return 0;

    char *newline = strpbrk(line, "\r\n");
    if (newline) *newline = '\0';
    char *cursor = line + 2;
    while (*cursor == ' ' || *cursor == '\t') cursor++;
    if (!*cursor) return 0;

    char *interpreter = cursor;
    while (*cursor && *cursor != ' ' && *cursor != '\t') cursor++;
    char *extraArg = NULL;
    if (*cursor) {
        *cursor++ = '\0';
        while (*cursor == ' ' || *cursor == '\t') cursor++;
        if (*cursor) extraArg = trim(cursor);
    }

    *handled = true;
    char resolvedInterpreter[MAX_PATH] = "";
    char *spawnArgv[MAX_ARGS];
    int spawnArgc = 0;

    if (isEnvInterpreter(interpreter)) {
        if (!extraArg || !*extraArg) {
            fprintf(stderr, "%s: bad interpreter: missing command after env\n",
                    scriptPath);
            return 127;
        }
        char *envCmd = extraArg;
        char *envArg = NULL;
        char *space = strpbrk(envCmd, " \t");
        if (space) {
            *space++ = '\0';
            while (*space == ' ' || *space == '\t') space++;
            if (*space) envArg = space;
        }
        if (isPosixShellInterpreter(envCmd)) {
            WCHAR wideSelf[MAX_PATH * 2];
            if (!GetModuleFileNameW(NULL, wideSelf,
                                    (DWORD)(sizeof(wideSelf) / sizeof(wideSelf[0]))) ||
                !xshWideToUtf8(wideSelf, resolvedInterpreter,
                               sizeof(resolvedInterpreter))) {
                return 127;
            }
            spawnArgv[spawnArgc++] = resolvedInterpreter;
            spawnArgv[spawnArgc++] = (char *)"--posix";
            if (envArg) spawnArgv[spawnArgc++] = envArg;
        } else {
            if (!resolvePosixExecutable(ctx, envCmd, resolvedInterpreter,
                                        sizeof(resolvedInterpreter))) {
                fprintf(stderr, "%s: %s: command not found\n", scriptPath, envCmd);
                return 127;
            }
            spawnArgv[spawnArgc++] = resolvedInterpreter;
            if (envArg) spawnArgv[spawnArgc++] = envArg;
        }
    } else if (isPosixShellInterpreter(interpreter)) {
        WCHAR wideSelf[MAX_PATH * 2];
        if (!GetModuleFileNameW(NULL, wideSelf,
                                (DWORD)(sizeof(wideSelf) / sizeof(wideSelf[0]))) ||
            !xshWideToUtf8(wideSelf, resolvedInterpreter,
                           sizeof(resolvedInterpreter))) {
            return 127;
        }
        spawnArgv[spawnArgc++] = resolvedInterpreter;
        spawnArgv[spawnArgc++] = (char *)"--posix";
        if (extraArg) spawnArgv[spawnArgc++] = extraArg;
    } else {
        if (!resolvePosixExecutable(ctx, interpreter, resolvedInterpreter,
                                    sizeof(resolvedInterpreter))) {
            fprintf(stderr, "%s: %s: bad interpreter: No such file or directory\n",
                    scriptPath, interpreter);
            return 127;
        }
        spawnArgv[spawnArgc++] = resolvedInterpreter;
        if (extraArg) spawnArgv[spawnArgc++] = extraArg;
    }

    spawnArgv[spawnArgc++] = (char *)scriptPath;
    for (int i = 1; i < argc && spawnArgc < MAX_ARGS - 1; i++) {
        spawnArgv[spawnArgc++] = argv[i];
    }
    spawnArgv[spawnArgc] = NULL;

    const char *interpExt = strrchr(resolvedInterpreter, '.');
    if (interpExt && (_stricmp(interpExt, ".bat") == 0 ||
                      _stricmp(interpExt, ".cmd") == 0)) {
        return ExecuteBatch(ctx, resolvedInterpreter, spawnArgc, spawnArgv, false);
    }
    return spawnProcessArguments(resolvedInterpreter, spawnArgc, spawnArgv, 0);
}

static int executePosixSingleCommandBody(ShellContext *ctx, char *line, char *expanded) {
    char *trimmedLine = trim(line);
    if ((trimmedLine[0] == '{' || trimmedLine[0] == '(') &&
        strncmp(trimmedLine, "((", 2) != 0) {
        char closing = trimmedLine[0] == '{' ? '}' : ')';
        char *end = strrchr(trimmedLine, closing);
        if (end && trim(end + 1)[0] == '\0') {
            char inner[MAX_INPUT_BUFFER];
            size_t len = (size_t)(end - (trimmedLine + 1));
            if (len < sizeof(inner)) {
                memcpy(inner, trimmedLine + 1, len);
                inner[len] = '\0';
                char *body = trim(inner);
                if (closing == ')') {
                    int result = executePosixSubshell(ctx, body);
                    ctx->lastExitCode = result;
                    return result;
                }
                int result = ctx->ExecuteLine(ctx, body);
                ctx->lastExitCode = result;
                return result;
            }
        }
    }
    bool specialBuiltin =
        posixCommandStartsWith(line, "alias") ||
        posixCommandStartsWith(line, "unalias") ||
        posixCommandStartsWith(line, "trap");
    char specialName[16] = "";
    if (posixCommandStartsWith(line, "unalias"))
        snprintf(specialName, sizeof(specialName), "unalias");
    else if (posixCommandStartsWith(line, "alias"))
        snprintf(specialName, sizeof(specialName), "alias");
    else if (posixCommandStartsWith(line, "trap"))
        snprintf(specialName, sizeof(specialName), "trap");
    if (specialBuiltin && !xshPosixBuiltinOverridden(specialName)) {
        char literal[MAX_INPUT_BUFFER];
        snprintf(literal, sizeof(literal), "%s", line);
        char *arguments[MAX_ARGS];
        int count = parsePosixArguments(literal, arguments);
        for (Command *command = g_PosixCommands; command->name; command++) {
            if (count && strcmp(arguments[0], command->name) == 0)
                return command->execute(ctx, count, arguments, line);
        }
    }
    if (!expandPosixLine(ctx, trim(line), expanded, MAX_INPUT_BUFFER)) {
        return 2;
    }
    char xtrace[8] = "";
    if (GetEnvironmentVariableA("XSH_SET_x", xtrace, sizeof(xtrace))) {
        fprintf(stderr, "+ %s\n", expanded);
    }
    if (parseFunctionDefinition(ctx, expanded)) return 0;
    char *arrayEquals = strchr(expanded, '=');
    bool standaloneArray = arrayEquals && arrayEquals[1] == '(';
    if (standaloneArray) {
        for (const char *p = expanded; p < arrayEquals; p++) {
            if (isspace((unsigned char)*p)) {
                standaloneArray = false;
                break;
            }
        }
    }
    if (standaloneArray) {
        char *close = strrchr(expanded, ')');
        if (!close) return 2;
        char *assignmentEquals = arrayEquals;
        bool append = arrayEquals > expanded && arrayEquals[-1] == '+';
        if (append) arrayEquals--;
        *arrayEquals = '\0';
        char *arrayName = trim(expanded);
        *close = '\0';
        char values[MAX_INPUT_BUFFER];
        snprintf(values, sizeof(values), "%s", assignmentEquals + 2);
        if (!append) unsetArray(arrayName);
        char *items[MAX_ARGS];
        int count = parseArguments(values, items);
        int indexed = append ? arrayLength(arrayName) : 0;
        for (int i = 0; i < count; i++) {
            char index[128];
            char *value = items[i];
            if (value[0] == '[') {
                char *end = strchr(value, ']');
                char *equals = end ? strchr(end, '=') : NULL;
                if (end && equals) {
                    *end = '\0';
                    *equals++ = '\0';
                    snprintf(index, sizeof(index), "%s", value + 1);
                    value = equals;
                    setArrayValue(arrayName, index, value);
                    continue;
                }
            }
            snprintf(index, sizeof(index), "%d", indexed++);
            setArrayValue(arrayName, index, value);
        }
        return 0;
    }
    char *subscript = strchr(expanded, '[');
    bool subscriptAssignment = subscript && expanded[0] != '[';
    if (subscriptAssignment) {
        for (const char *p = expanded; p < subscript; p++) {
            if (isspace((unsigned char)*p) || *p == '(') {
                subscriptAssignment = false;
                break;
            }
        }
    }
    if (subscriptAssignment) {
        char *subscriptEnd = strchr(subscript, ']');
        if (subscriptEnd) {
            char *assignment = strchr(subscriptEnd, '=');
            if (assignment) {
                *subscript++ = '\0';
                *subscriptEnd = '\0';
                *assignment++ = '\0';
                setArrayValue(trim(expanded), subscript, assignment);
                return 0;
            }
        }
    }
    if (strncmp(trim(expanded), "((", 2) == 0) {
        char expression[MAX_INPUT_BUFFER];
        snprintf(expression, sizeof(expression), "%s", trim(expanded) + 2);
        char *close = strstr(expression, "))");
        if (close) *close = '\0';
        bool valid = false;
        double value = floatingArithmeticValue(expression, &valid);
        ctx->lastExitCode = !valid || value == 0.0;
        return ctx->lastExitCode;
    }
    char *parse = malloc(MAX_INPUT_BUFFER);
    char (*globStorage)[MAX_PATH] = malloc(sizeof(char[MAX_ARGS][MAX_PATH]));
    if (!parse || !globStorage) {
        free(parse);
        free(globStorage);
        return 1;
    }
    snprintf(parse, MAX_INPUT_BUFFER, "%s", expanded);
    if (!splitPosixFieldsByIfs(parse)) {
        free(parse);
        free(globStorage);
        return 2;
    }
    char *argv[MAX_ARGS];
    int argc = parsePosixArguments(parse, argv);
    if (!argc) {
        free(parse);
        free(globStorage);
        return 0;
    }
    ShellFunction *function = findFunction(ctx, argv[0]);
    if (function && !function->autoload) {
        int res = executeFunction(ctx, function, argc, argv);
        free(parse);
        free(globStorage);
        return res;
    }
    if (function && function->autoload) {
        char path[MAX_PATH];
        snprintf(path, sizeof(path), "%s\\FPATH\\%s.ksh", ctx->homePath, function->name);
        if (fileExists(path)) {
            ExecutePosixScript(ctx, path, argc, argv);
            function = findFunction(ctx, argv[0]);
            if (function && !function->autoload) {
                int res = executeFunction(ctx, function, argc, argv);
                free(parse);
                free(globStorage);
                return res;
            }
        }
    }
    char *globbedArgv[MAX_ARGS];
    argc = xshExpandPosixGlobs(ctx, argc, argv, globStorage, globbedArgv);
    if (argc < 0) {
        free(parse);
        free(globStorage);
        return 1;
    }
    argv[0] = globbedArgv[0];
    for (int i = 0; i < argc; i++) {
        argv[i] = globbedArgv[i];
        xshRestoreQuotedGlobCharacters(argv[i]);
    }
    argv[argc] = NULL;
    if (strcmp(argv[0], "[") == 0 && argc > 1 && strcmp(argv[argc - 1], "]") == 0)
        argc--;
    char disabled[8] = "";
    char disabledName[256];
    snprintf(disabledName, sizeof(disabledName), "XSH_DISABLED_%s", argv[0]);
    if (getEnvironmentValue(disabledName, disabled, sizeof(disabled))) {
        fprintf(stderr, "%s: command disabled\n", argv[0]);
        free(parse);
        free(globStorage);
        return 1;
    }
    char deprecatedName[256], deprecated[8] = "";
    snprintf(deprecatedName, sizeof(deprecatedName), "XSH_DEPRECATED_%s", argv[0]);
    if (getEnvironmentValue(deprecatedName, deprecated, sizeof(deprecated)))
        fprintf(stderr, "warning: %s is deprecated\n", argv[0]);
    char *equals = strchr(argv[0], '=');
    if (equals && equals > argv[0] && argc == 1) {
        *equals++ = '\0';
        char marker[128];
        snprintf(marker, sizeof(marker), "XSH_READONLY_%s", argv[0]);
        char readonlyValue[8] = "";
        if (getEnvironmentValue(marker, readonlyValue, sizeof(readonlyValue))) {
            fprintf(stderr, "%s: is read only\n", argv[0]);
            free(parse);
            free(globStorage);
            return 1;
        }
        bool setOk = setPosixScalar(argv[0], equals);
        free(parse);
        free(globStorage);
        return setOk ? 0 : 1;
    }
    char aliasName[256];
    snprintf(aliasName, sizeof(aliasName), "XSH_ALIAS_%s", argv[0]);
    char aliasValue[MAX_INPUT_BUFFER] = "";
    if (getEnvironmentValue(aliasName, aliasValue, sizeof(aliasValue))) {
        const char *remainder = strchr(expanded, ' ');
        if (remainder) appendText(aliasValue, sizeof(aliasValue), remainder);
        free(parse);
        free(globStorage);
        return ctx->ExecuteLine(ctx, aliasValue);
    }
    for (Command *command = g_PosixCommands; command->name; command++) {
        if (strcmp(argv[0], command->name) == 0 &&
            !xshPosixBuiltinOverridden(argv[0])) {
            int result = command->execute(ctx, argc, argv, expanded);
            ctx->lastExitCode = result;
            free(parse);
            free(globStorage);
            return result;
        }
    }
    char resolved[MAX_PATH] = "";
    if (!resolvePosixExecutable(ctx, argv[0], resolved, sizeof(resolved))) {
        fprintf(stderr, "%s: command not found\n", argv[0]);
        ctx->lastExitCode = 127;
        free(parse);
        free(globStorage);
        return 127;
    }
    const char *extension = strrchr(resolved, '.');
    if (extension && (_stricmp(extension, ".bat") == 0 ||
                      _stricmp(extension, ".cmd") == 0)) {
        int result = ExecuteBatch(ctx, resolved, argc, argv, false);
        ctx->lastExitCode = result;
        free(parse);
        free(globStorage);
        return result;
    }
    bool shebangHandled = false;
    int shebangResult = executeShebangIfPresent(ctx, resolved, argc, argv,
                                                &shebangHandled);
    if (shebangHandled) {
        ctx->lastExitCode = shebangResult;
        free(parse);
        free(globStorage);
        return shebangResult;
    }
    int result = spawnProcessArguments(resolved, argc, argv, 0);
    ctx->lastExitCode = result;
    free(parse);
    free(globStorage);
    return result;
}

int executePosixSingleCommand(ShellContext *ctx, char *line) {
    char *expanded = malloc(MAX_INPUT_BUFFER);
    if (!expanded) return 1;
    int result = executePosixSingleCommandBody(ctx, line, expanded);
    free(expanded);
    return result;
}

static int executeSingleCommand(ShellContext *ctx, char *line) {
    if (ctx->mode == SHELL_MODE_POSIX) return executePosixSingleCommand(ctx, line);
    char *command = trim(line);
    if (!*command) return 0;
    if (command[0] == '@') command = trim(command + 1);
    if (command[0] == ':') return 0;
    char expanded[MAX_INPUT_BUFFER];
    if (!expandLineMode(ctx, command, expanded, sizeof(expanded),
                        !ctx->cmdPercentExpanded, true, true)) {
        fprintf(stderr, "The command line is too long.\n");
        return 1;
    }
    char parse[MAX_INPUT_BUFFER];
    snprintf(parse, sizeof(parse), "%s", expanded);
    char *argv[MAX_ARGS];
    int argc = parseArguments(parse, argv);
    if (!argc) return 0;
    char raw[MAX_INPUT_BUFFER];
    snprintf(raw, sizeof(raw), "%s", expanded);
    if (_stricmp(argv[0], "doskey") != 0) {
        char macroKey[300], macroBody[MAX_INPUT_BUFFER] = "";
        snprintf(macroKey, sizeof(macroKey), "XSH_DOSKEY_%s", argv[0]);
        if (getEnvironmentValue(macroKey, macroBody, sizeof(macroBody)) && macroBody[0]) {
            char activeFlag[8] = "";
            if (!getEnvironmentValue("XSH_DOSKEY_ACTIVE", activeFlag, sizeof(activeFlag))) {
                char expandedMacro[MAX_INPUT_BUFFER] = "";
                for (const char *m = macroBody; *m; m++) {
                    if (*m == '$' && (m[1] == '*' || (m[1] >= '1' && m[1] <= '9') ||
                                      m[1] == 't' || m[1] == 'T')) {
                        m++;
                        if (*m == '*') {
                            char rest[MAX_INPUT_BUFFER] = "";
                            joinArguments(argv, 1, rest, sizeof(rest));
                            appendText(expandedMacro, sizeof(expandedMacro), rest);
                        } else if (*m == 't' || *m == 'T') {
                            appendText(expandedMacro, sizeof(expandedMacro), " & ");
                        } else {
                            int idx = *m - '0';
                            if (idx < argc) appendText(expandedMacro, sizeof(expandedMacro), argv[idx]);
                        }
                    } else {
                        char one[2] = {*m, '\0'};
                        appendText(expandedMacro, sizeof(expandedMacro), one);
                    }
                }
                SetEnvironmentVariableA("XSH_DOSKEY_ACTIVE", "1");
                int res = ctx->ExecuteLine(ctx, expandedMacro);
                SetEnvironmentVariableA("XSH_DOSKEY_ACTIVE", NULL);
                ctx->lastExitCode = res;
                return res;
            }
        }
    }
    for (Command *entry = g_Commands; entry->name; entry++) {
        if (_stricmp(argv[0], entry->name) == 0) {
            int result = entry->execute(ctx, argc, argv, raw);
            ctx->lastExitCode = result;
            return result;
        }
    }
    char resolved[MAX_PATH] = "";
    if (!resolveCmdExecutable(argv[0], resolved, sizeof(resolved))) {
        fprintf(stderr, "'%s' is not recognized as an internal or external command,\n"
                        "operable program or batch file.\n", argv[0]);
        ctx->lastExitCode = 9009;
        return 9009;
    }
    const char *extension = strrchr(resolved, '.');
    if (extension && (_stricmp(extension, ".bat") == 0 ||
                      _stricmp(extension, ".cmd") == 0))
        return ExecuteBatch(ctx, resolved, argc, argv, false);
    if (extension && _stricmp(extension, ".exe") != 0 &&
        _stricmp(extension, ".com") != 0) {
        char arguments[MAX_INPUT_BUFFER] = "";
        if (!buildWindowsCommandLine(argc, argv, 1, arguments, sizeof(arguments)))
            return 1;
        int associated = launchAssociatedDocument(resolved, arguments);
        if (associated >= 0) return associated;
    }
    int result = spawnProcessArguments(resolved, argc, argv, 0);
    ctx->lastExitCode = result;
    return result;
}

static bool pipelineFindFunction(ShellContext *ctx, const char *name) {
    return findFunction(ctx, name) != NULL;
}

static const XshPipelineCallbacks *getPipelineCallbacks(void) {
    static const XshPipelineCallbacks callbacks = {
        ExecuteLineImpl,
        executeSingleCommand,
        PosixExec,
        expandPosixLine,
        parseArguments,
        parsePosixArguments,
        pipelineFindFunction,
        printWin32Error,
        trim,
        appendText,
        g_Commands,
        g_PosixCommands
    };
    return &callbacks;
}

static int redirectAndExecute(ShellContext *ctx, char *line) {
    return xshRedirectAndExecute(ctx, line, getPipelineCallbacks());
}

static int executeNativePipeline(ShellContext *ctx, char *firstStage, char *remaining) {
    return xshExecuteNativePipeline(ctx, firstStage, remaining, getPipelineCallbacks());
}

static int executeSequentialPipeline(ShellContext *ctx, char *left, char *right) {
    return xshExecuteSequentialPipeline(ctx, left, right, getPipelineCallbacks());
}
int executePosixSubshell(ShellContext *ctx, const char *command) {
    char *envSnapshot = scopeEnvironmentCopy();
    char savedCwd[MAX_PATH] = "";
    GetCurrentDirectoryA(sizeof(savedCwd), savedCwd);
    ShellContext *subshell = malloc(sizeof(ShellContext));
    if (!subshell) {
        free(envSnapshot);
        return 1;
    }
    memcpy(subshell, ctx, sizeof(*subshell));
    subshell->historyCount = 0;
    subshell->jobCount = 0;
    subshell->completionCount = 0;
    subshell->posixVars = NULL;
    subshell->posixVarCount = 0;
    subshell->posixVarCapacity = 0;
    clonePosixVars(ctx, subshell);
    for (int i = 0; i < subshell->functionCount; i++) {
        subshell->functions[i].body = ctx->functions[i].body
            ? _strdup(ctx->functions[i].body) : NULL;
    }
    char body[MAX_INPUT_BUFFER];
    snprintf(body, sizeof(body), "%s", command);
    ShellContext *previousConsole = g_ConsoleShell;
    g_ConsoleShell = subshell;
    int result = subshell->ExecuteLine(subshell, body);
    g_ConsoleShell = previousConsole;
    for (int i = 0; i < subshell->functionCount; i++) {
        free(subshell->functions[i].body);
        subshell->functions[i].body = NULL;
    }
    freePosixVars(subshell);
    free(subshell);
    if (savedCwd[0]) {
        SetCurrentDirectoryA(savedCwd);
        updateCurrentDirectory(ctx);
    }
    if (envSnapshot) restoreEnvironment(envSnapshot);
    return result;
}

int executePosixPipelineString(ShellContext *self, char *line) {
    const char *operatorPosition = NULL;
    int operatorLength = 0;
    if (findConditionalOperator(line, &operatorPosition, &operatorLength) &&
        operatorLength == 1 && operatorPosition[0] == '|') {
        char left[MAX_INPUT_BUFFER], right[MAX_INPUT_BUFFER];
        size_t leftLength = (size_t)(operatorPosition - line);
        if (leftLength >= sizeof(left)) return 2;
        memcpy(left, line, leftLength);
        left[leftLength] = '\0';
        snprintf(right, sizeof(right), "%s", operatorPosition + 1);
        unsetArray("PIPESTATUS");
        int pipelineResult = executeNativePipeline(self, left, right);
        if (pipelineResult < 0)
            pipelineResult = executeSequentialPipeline(self, left, right);
        if (pipelineResult >= 0) {
            for (int i = 0; i < self->pipeStatusCount; i++) {
                char index[16], value[32];
                snprintf(index, sizeof(index), "%d", i);
                snprintf(value, sizeof(value), "%d", self->pipeStatuses[i]);
                setArrayValue("PIPESTATUS", index, value);
            }
            self->lastExitCode = pipelineResult;
            return pipelineResult;
        }
        fprintf(stderr, "xsh: unsupported pipeline expression\n");
        return 2;
    }
    return executePosixSimpleLine(self, line);
}

int executePosixSimpleLine(ShellContext *self, char *line) {
    char *trimmed = trim(line);
    if (!*trimmed) return 0;
    char hereStringRedirect[] = "<<<";
    char *hereString = strstr(trimmed, hereStringRedirect);
    if (hereString) {
        bool singleQuoted = false, doubleQuoted = false;
        for (const char *p = trimmed; p < hereString; p++) {
            if (*p == '\\' && !singleQuoted && p[1]) { p++; continue; }
            if (*p == '\'' && !doubleQuoted) singleQuoted = !singleQuoted;
            else if (*p == '"' && !singleQuoted) doubleQuoted = !doubleQuoted;
        }
        if (!singleQuoted && !doubleQuoted) {
            char *start = hereString + 3;
            while (*start == ' ' || *start == '\t') start++;
            char tempDirectory[MAX_PATH], temporary[MAX_PATH];
            GetTempPathA(sizeof(tempDirectory), tempDirectory);
            if (GetTempFileNameA(tempDirectory, "xhs", 0, temporary)) {
                FILE *file = NULL;
                if (fopen_s(&file, temporary, "w") == 0) {
                    char value[MAX_INPUT_BUFFER] = "";
                    expandPosixLine(self, start, value, sizeof(value));
                    fprintf(file, "%s\n", stripQuotes(value));
                    fclose(file);
                    *hereString = '\0';
                    char redirected[MAX_INPUT_BUFFER];
                    snprintf(redirected, sizeof(redirected), "%s <%s", trimmed, temporary);
                    int result = redirectAndExecute(self, redirected);
                    DeleteFileA(temporary);
                    self->lastExitCode = result;
                    return result;
                }
            }
        }
    }
    self->lastExitCode = redirectAndExecute(self, trimmed);
    return self->lastExitCode;
}

static int ExecuteLineImplBody(ShellContext *self, char *line) {
    if (self->mode == SHELL_MODE_POSIX) {
        int result = executePosixAst(self, line);
        self->lastExitCode = result;
        return result;
    }
    const char *compoundPosition = NULL;
    int compoundLength = 0;
    if (self->mode == SHELL_MODE_CMD && !self->cmdPercentExpanded &&
        findConditionalOperator(line, &compoundPosition, &compoundLength)) {
        (void)compoundLength;
        char percentExpanded[MAX_INPUT_BUFFER];
        if (!expandLineMode(self, line, percentExpanded, sizeof(percentExpanded),
                            true, false, false))
            return 1;
        bool previous = self->cmdPercentExpanded;
        self->cmdPercentExpanded = true;
        int result = self->ExecuteLine(self, percentExpanded);
        self->cmdPercentExpanded = previous;
        return result;
    }
    if (self->mode == SHELL_MODE_CMD) {
        char *group = trim(line);
        if (*group == '(') {
            bool q = false;
            int pDepth = 0;
            char *matchClose = NULL;
            for (char *c = group; *c; c++) {
                if (*c == '^' && c[1]) { c++; continue; }
                if (*c == '"') q = !q;
                if (q) continue;
                if (*c == '(') pDepth++;
                else if (*c == ')' && --pDepth == 0) {
                    matchClose = c;
                    break;
                }
            }
            if (matchClose && trim(matchClose + 1)[0] == '\0') {
                *matchClose = '\0';
                group = trim(group + 1);
                return self->ExecuteLine(self, group);
            }
        }
        bool hasTopLevelNewline = false;
        {
            bool q = false;
            int pDepth = 0;
            for (char *c = group; *c; c++) {
                if (*c == '^' && c[1]) { c++; continue; }
                if (*c == '"') q = !q;
                if (!q) {
                    if (*c == '(') pDepth++;
                    else if (*c == ')' && pDepth > 0) pDepth--;
                    else if (*c == '\n' && pDepth == 0) {
                        hasTopLevelNewline = true;
                        break;
                    }
                }
            }
        }
        if (hasTopLevelNewline) {
            bool q = false;
            int pDepth = 0;
            char *stmtStart = group;
            int lastRes = 0;
            for (char *c = group;; c++) {
                if (*c == '^' && c[1] && *c != '\0') { c++; continue; }
                if (*c == '"') q = !q;
                if (!q) {
                    if (*c == '(') pDepth++;
                    else if (*c == ')' && pDepth > 0) pDepth--;
                }
                if (*c == '\0' || (!q && pDepth == 0 && *c == '\n')) {
                    bool atEnd = (*c == '\0');
                    *c = '\0';
                    char *stmt = trim(stmtStart);
                    if (stmt[0] == '@') stmt = trim(stmt + 1);
                    if (*stmt && stmt[0] != ':' && stmt[0] != ';' &&
                        _strnicmp(stmt, "rem ", 4) != 0 && _stricmp(stmt, "rem") != 0) {
                        lastRes = self->ExecuteLine(self, stmt);
                        if (self->batch && self->batch->jumped) return lastRes;
                    }
                    if (atEnd) break;
                    stmtStart = c + 1;
                }
            }
            return lastRes;
        }
    }
    if (self->mode == SHELL_MODE_POSIX) {
        char *first = trim(line);
        if (_strnicmp(first, "if ", 3) == 0) {
            char *then = strstr(first, "; then");
            char *fi = strstr(first, "; fi");
            if (then && fi) {
                *then = '\0';
                *fi = '\0';
                char *body = then + strlen("; then");
                char *elseBranch = strstr(body, "; else");
                if (elseBranch) {
                    *elseBranch = '\0';
                    elseBranch += strlen("; else");
                }
                if (self->ExecuteLine(self, trim(first + 3)) == 0)
                    return self->ExecuteLine(self, trim(body));
                char *elifBranch = strstr(body, "; elif ");
                while (elifBranch) {
                    *elifBranch = '\0';
                    char *elifThen = strstr(elifBranch + strlen("; elif "), "; then");
                    if (!elifThen) break;
                    *elifThen = '\0';
                    char *elifBody = elifThen + strlen("; then");
                    if (self->ExecuteLine(self, trim(elifBranch + strlen("; elif "))) == 0) {
                        char *next = strstr(elifBody, "; elif ");
                        if (next) *next = '\0';
                        return self->ExecuteLine(self, trim(elifBody));
                    }
                    elifBranch = strstr(elifBody, "; elif ");
                }
                return elseBranch ? self->ExecuteLine(self, trim(elseBranch)) : 0;
            }
        }
        if (_strnicmp(first, "for ((", 6) == 0) {
            char *close = strstr(first + 6, "))");
            char *done = strstr(first, "; done");
            if (close && done) {
                *close = '\0';
                *done = '\0';
                char *body = strstr(close + 2, "; do");
                if (body) {
                    body += strlen("; do");
                    char *parts[3] = {first + 6, NULL, NULL};
                    int count = 1;
                    for (char *cursor = parts[0]; *cursor && count < 3; cursor++)
                        if (*cursor == ';') {
                            *cursor = '\0';
                            parts[count++] = cursor + 1;
                        }
                    if (count == 3) {
                        char command[MAX_INPUT_BUFFER];
                        snprintf(command, sizeof(command), "let %s", trim(parts[0]));
                        self->ExecuteLine(self, command);
                        int result = 0;
                        for (;;) {
                            bool valid = false;
                            if (floatingArithmeticValue(trim(parts[1]), &valid) == 0.0 || !valid)
                                break;
                            result = self->ExecuteLine(self, trim(body));
                            snprintf(command, sizeof(command), "let %s", trim(parts[2]));
                            self->ExecuteLine(self, command);
                        }
                        return result;
                    }
                }
            }
        }
        if (*first == '{' || *first == '(') {
            char closing = *first == '{' ? '}' : ')';
            if (strncmp(first, "((", 2) != 0) {
                char *end = strrchr(first, closing);
                if (end) {
                    *end = '\0';
                    char *body = trim(first + 1);
                    if (closing == ')') {
                        int result = executePosixSubshell(self, body);
                        self->lastExitCode = result;
                        return result;
                    }
                    return self->ExecuteLine(self, body);
                }
            }
        }
        char hereStringRedirect[] = "<<<";
        char *hereString = strstr(line, hereStringRedirect);
        if (hereString) {
            char *start = hereString + 3;
            while (*start == ' ' || *start == '\t') start++;
            char tempDirectory[MAX_PATH], temporary[MAX_PATH];
            GetTempPathA(sizeof(tempDirectory), tempDirectory);
            if (GetTempFileNameA(tempDirectory, "xhs", 0, temporary)) {
                FILE *file = NULL;
                if (fopen_s(&file, temporary, "w") == 0) {
                    char value[MAX_INPUT_BUFFER] = "";
                    expandPosixLine(self, start, value, sizeof(value));
                    fprintf(file, "%s\n", stripQuotes(value));
                    fclose(file);
                    *hereString = '\0';
                    char redirected[MAX_INPUT_BUFFER];
                    snprintf(redirected, sizeof(redirected), "%s <%s", line, temporary);
                    int result = self->ExecuteLine(self, redirected);
                    DeleteFileA(temporary);
                    return result;
                }
            }
        }
        if (_strnicmp(trim(line), "function ", 9) == 0 || strstr(line, "()") != NULL) {
            char *opening = strchr(line, '{');
            if (opening) {
                int depth = 0;
                char *closing = NULL;
                for (char *cursor = opening; *cursor; cursor++) {
                    if (*cursor == '{') depth++;
                    else if (*cursor == '}' && --depth == 0) {
                        closing = cursor;
                        break;
                    }
                }
                if (closing) {
                    char definition[MAX_INPUT_BUFFER];
                    size_t length = (size_t)(closing - line + 1);
                    memcpy(definition, line, length);
                    definition[length] = '\0';
                    if (parseFunctionDefinition(self, definition)) {
                        char *tail = trim(closing + 1);
                        if (*tail == ';') tail = trim(tail + 1);
                        return *tail ? self->ExecuteLine(self, tail) : 0;
                    }
                }
            }
        }
        if (parseFunctionDefinition(self, line)) return 0;
        bool quoted = false;
        bool doubleQuoted = false;
        int parenDepth = 0;
        char *lastBackground = NULL;
        for (char *p = line; *p; p++) {
            if (*p == '\\' && !quoted && p[1]) {
                p++;
                continue;
            }
            if (*p == '\'' && !doubleQuoted) quoted = !quoted;
            else if (*p == '"' && !quoted) doubleQuoted = !doubleQuoted;
            else if (!quoted && !doubleQuoted) {
                if (*p == '(') parenDepth++;
                else if (*p == ')' && parenDepth > 0) parenDepth--;
                else if (parenDepth == 0 && *p == '&' &&
                         p[1] == '\0' && (p == line || p[-1] != '&')) lastBackground = p;
                else if (parenDepth == 0 && *p == ';') {
                    *p = '\0';
                    int firstResult = self->ExecuteLine(self, line);
                    char errexit[8] = "";
                    if (firstResult != 0 &&
                        getEnvironmentValue("XSH_SET_e", errexit, sizeof(errexit)))
                        return firstResult;
                    return self->ExecuteLine(self, p + 1);
                }
            }
        }
        if (lastBackground) {
            *lastBackground = '\0';
            trim(line);
            self->lastExitCode = spawnBackgroundJob(self, line) ? 0 : 127;
            return self->lastExitCode;
        }
    }
    if (self->mode == SHELL_MODE_POSIX) {
        int conditionalResult = executePosixAndOr(self, line);
        if (conditionalResult >= 0) return conditionalResult;
    }
    const char *operatorPosition = NULL;
    int operatorLength = 0;
    if (findConditionalOperator(line, &operatorPosition, &operatorLength)) {
        char left[MAX_INPUT_BUFFER], right[MAX_INPUT_BUFFER];
        size_t leftLength = (size_t)(operatorPosition - line);
        memcpy(left, line, leftLength);
        left[leftLength] = '\0';
        snprintf(right, sizeof(right), "%s", operatorPosition + operatorLength);
        if (operatorLength == 1 && operatorPosition[0] == '|') {
            unsetArray("PIPESTATUS");
            int pipelineResult = executeNativePipeline(self, left, right);
            if (pipelineResult < 0)
                pipelineResult = executeSequentialPipeline(self, left, right);
            if (pipelineResult >= 0) {
                for (int i = 0; i < self->pipeStatusCount; i++) {
                    char index[16], value[32];
                    snprintf(index, sizeof(index), "%d", i);
                    snprintf(value, sizeof(value), "%d", self->pipeStatuses[i]);
                    setArrayValue("PIPESTATUS", index, value);
                }
                self->lastExitCode = pipelineResult;
                return pipelineResult;
            }
            fprintf(stderr, "xsh: unsupported pipeline expression\n");
            return 2;
        }
        bool andOperator = operatorLength == 2 && operatorPosition[0] == '&';
        bool orOperator = operatorLength == 2 && operatorPosition[0] == '|';
        if (self->mode == SHELL_MODE_POSIX && operatorLength == 1 &&
            operatorPosition[0] == '&') {
            char expanded[MAX_INPUT_BUFFER];
            if (!expandPosixLine(self, trim(left), expanded, sizeof(expanded)))
                return 2;
            self->lastExitCode = spawnBackgroundJob(self, expanded) ? 0 : 127;
            return self->ExecuteLine(self, right);
        }
        int result = self->ExecuteLine(self, left);
        if (self->batch && self->batch->jumped) return result;
        if (!andOperator && !orOperator) return self->ExecuteLine(self, right);
        if (andOperator && result == 0) return self->ExecuteLine(self, right);
        if (orOperator && result != 0) return self->ExecuteLine(self, right);
        return result;
    }
    self->lastExitCode = redirectAndExecute(self, line);
    return self->lastExitCode;
}

int ExecuteLineImpl(ShellContext *self, char *line) {
    if (self->executionDepth >= MAX_RECURSION_DEPTH) {
        fprintf(stderr, "xsh: command nesting limit exceeded\n");
        return 126;
    }
    self->executionDepth++;
    int result = ExecuteLineImplBody(self, line);
    self->executionDepth--;
    return result;
}

