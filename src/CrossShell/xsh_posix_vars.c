#include "xsh_internal.h"
#include "xsh_posix.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int PosixExport(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    bool print = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-p") == 0 || strcmp(argv[i], "-x") == 0) {
            print = true;
            continue;
        }
        bool remove = false;
        if (strcmp(argv[i], "-n") == 0) {
            remove = true;
            i++;
        }
        if (i >= argc) return 2;
        char *equals = strchr(argv[i], '=');
        if (equals) {
            *equals++ = '\0';
            if (remove) {
                setPosixVar(ctx, argv[i], equals, 0);
            } else {
                setPosixVar(ctx, argv[i], equals, 1);
            }
        } else {
            char value[MAX_ENV_VALUE] = "";
            bool hasValue = getEnvironmentValue(argv[i], value, sizeof(value));
            if (remove) {
                setPosixVar(ctx, argv[i], hasValue ? value : NULL, 0);
            } else {
                setPosixVar(ctx, argv[i], hasValue ? value : NULL, 1);
            }
        }
    }
    if (print || argc == 1) {
        LPCH environment = GetEnvironmentStringsA();
        if (!environment) return 1;
        for (LPCH item = environment; *item; item += strlen(item) + 1)
            if (item[0] != '=') printf("export %s\n", item);
        FreeEnvironmentStringsA(environment);
    }
    return 0;
}

int PosixReadonly(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-p") == 0) continue;
        char *equals = strchr(argv[i], '=');
        if (equals) *equals++ = '\0';
        if (equals) SetEnvironmentVariableA(argv[i], equals);
        char marker[128];
        snprintf(marker, sizeof(marker), "XSH_READONLY_%s", argv[i]);
        SetEnvironmentVariableA(marker, "1");
    }
    return 0;
}

int PosixUnset(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    bool function = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-f") == 0) {
            function = true;
            continue;
        }
        if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--") == 0) continue;
        char marker[128];
        snprintf(marker, sizeof(marker), "XSH_READONLY_%s", argv[i]);
        char readonlyValue[8] = "";
        if (getEnvironmentValue(marker, readonlyValue, sizeof(readonlyValue))) {
            fprintf(stderr, "unset: %s: is read only\n", argv[i]);
            continue;
        }
        if (function) {
            snprintf(marker, sizeof(marker), "XSH_FUNCTION_%s", argv[i]);
            SetEnvironmentVariableA(marker, NULL);
        } else {
            char *arrayOpen = strchr(argv[i], '[');
            char *arrayClose = arrayOpen ? strchr(arrayOpen, ']') : NULL;
            if (arrayOpen && arrayClose && !arrayClose[1]) {
                *arrayOpen++ = '\0';
                *arrayClose = '\0';
                unsetArrayKey(argv[i], arrayOpen);
                continue;
            }
            unsetPosixVar(ctx, argv[i]);
            char emptyMarker[256];
            snprintf(emptyMarker, sizeof(emptyMarker), "XSH_EMPTY_%s", argv[i]);
            SetEnvironmentVariableA(emptyMarker, NULL);
            unsetArray(argv[i]);
        }
    }
    return 0;
}


int PosixLocal(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (!ctx->functionDepth) {
        fprintf(stderr, "local: can only be used in a function\n");
        return 1;
    }
    bool print = false, integer = false, floating = false;
    bool indexedArray = false, associativeArray = false, readonly = false;
    int start = 1;
    for (; start < argc && (argv[start][0] == '-' || argv[start][0] == '+'); start++) {
        for (const char *p = argv[start] + 1; *p; p++) {
            if (*p == 'p') print = true;
            else if (*p == 'i') integer = true;
            else if (*p == 'F' || *p == 'E') floating = true;
            else if (*p == 'a') indexedArray = true;
            else if (*p == 'A') associativeArray = true;
            else if (*p == 'r') readonly = true;
            else if (*p == 'x') (void)0;
            else if (strcmp(argv[start], "--") == 0) break;
        }
    }
    for (int i = start; i < argc; i++) {
        char declaration[MAX_INPUT_BUFFER];
        snprintf(declaration, sizeof(declaration), "%s", argv[i]);
        char *equals = strchr(declaration, '=');
        if (equals) *equals++ = '\0';
        char encodedDecl[256];
        encodeCaseKey(declaration, encodedDecl, sizeof(encodedDecl));
        char backupName[MAX_PATH];
        snprintf(backupName, sizeof(backupName), "XSH_LOCAL_%d_%s",
                 ctx->functionDepth, encodedDecl);
        char oldValue[MAX_ENV_VALUE] = "";
        if (getEnvironmentValue(declaration, oldValue, sizeof(oldValue)))
            SetEnvironmentVariableA(backupName, oldValue);
        else SetEnvironmentVariableA(backupName, "");
        char oldAttributeName[256], oldAttributes[128] = "";
        snprintf(oldAttributeName, sizeof(oldAttributeName), "XSH_ATTR_%s", declaration);
        getEnvironmentValue(oldAttributeName, oldAttributes, sizeof(oldAttributes));
        snprintf(backupName, sizeof(backupName), "XSH_LOCAL_ATTR_%d_%s",
                 ctx->functionDepth, encodedDecl);
        SetEnvironmentVariableA(backupName, oldAttributes);
        if (equals) setPosixScalar(declaration, equals);
        else unsetPosixVar(ctx, declaration);
        char attributes[64] = "";
        if (integer) appendText(attributes, sizeof(attributes), "i");
        if (floating) appendText(attributes, sizeof(attributes), "F");
        if (indexedArray) appendText(attributes, sizeof(attributes), "a");
        if (associativeArray) appendText(attributes, sizeof(attributes), "A");
        if (readonly) appendText(attributes, sizeof(attributes), "r");
        if (attributes[0]) {
            snprintf(backupName, sizeof(backupName), "XSH_ATTR_%s", declaration);
            SetEnvironmentVariableA(backupName, attributes);
        }
        if (print) {
            char value[MAX_ENV_VALUE] = "";
            getEnvironmentValue(declaration, value, sizeof(value));
            printf("%s=%s\n", declaration, value);
        }
    }
    return 0;
}


int PosixReadArray(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    bool overwrite = false, noTruncate = false, fromZero = false;
    int start = 0, count = INT_MAX, skip = 0;
    char delimiter = '\n';
    const char *array = argc > 1 ? "MAPFILE" : "MAPFILE";
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-t") == 0) overwrite = true;
        else if (strcmp(argv[i], "-O") == 0 && i + 1 < argc) start = atoi(argv[++i]);
        else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) skip = atoi(argv[++i]);
        else if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) count = atoi(argv[++i]);
        else if (strcmp(argv[i], "-d") == 0 && i + 1 < argc) delimiter = argv[++i][0];
        else if (strcmp(argv[i], "-u") == 0 && i + 1 < argc) i++;
        else if (strcmp(argv[i], "-C") == 0 || strcmp(argv[i], "-c") == 0) i++;
        else if (argv[i][0] != '-') array = argv[i];
    }
    (void)noTruncate; (void)fromZero; (void)ctx;
    if (!overwrite) unsetArray(array);
    char line[MAX_INPUT_BUFFER];
    int index = start, total = 0;
    while (total < skip && fgets(line, sizeof(line), stdin)) total++;
    while (total - skip < count && fgets(line, sizeof(line), stdin)) {
        if (delimiter == '\n') line[strcspn(line, "\r\n")] = '\0';
        char subscript[32];
        snprintf(subscript, sizeof(subscript), "%d", index++);
        setArrayValue(array, subscript, line);
        total++;
    }
    return 0;
}

int PosixShift(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (!ctx->batch) return 0;
    int count = argc > 1 ? atoi(argv[1]) : 1;
    BatchContext *batch = ctx->batch;
    if (count < 0 || count >= batch->argumentCount) return 1;
    for (int i = 0; i < count && batch->argumentCount > 1; i++) {
        free(batch->arguments[1]);
        memmove(batch->arguments + 1, batch->arguments + 2,
                (size_t)(batch->argumentCount - 2) * sizeof(char *));
        batch->argumentCount--;
    }
    for (int i = 0; i < 10; i++) {
        free(batch->parameters[i]);
        batch->parameters[i] = i < batch->argumentCount
            ? _strdup(batch->arguments[i]) : NULL;
    }
    free(batch->allParameters);
    size_t size = 1;
    for (int i = 1; i < batch->argumentCount; i++) size += strlen(batch->arguments[i]) + 1;
    batch->allParameters = calloc(size, 1);
    for (int i = 1; i < batch->argumentCount; i++) {
        if (i > 1) strcat_s(batch->allParameters, size, " ");
        strcat_s(batch->allParameters, size, batch->arguments[i]);
    }
    return 0;
}

int PosixGetopts(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (argc < 3) return 2;
    const char *options = argv[1], *name = argv[2];
    bool silentErrors = options[0] == ':';
    if (silentErrors) options++;
    char indexValue[32] = "1";
    GetEnvironmentVariableA("OPTIND", indexValue, sizeof(indexValue));
    int index = atoi(indexValue);
    if (index < 1) index = 1;
    char offsetName[128];
    snprintf(offsetName, sizeof(offsetName), "XSH_GETOPTS_%s_OFFSET", options);
    char offsetValue[32] = "1";
    if (!getEnvironmentValue(offsetName, offsetValue, sizeof(offsetValue)) || !offsetValue[0])
        snprintf(offsetValue, sizeof(offsetValue), "1");
    int optionOffset = atoi(offsetValue);
    const char *word = argc > 3 ? (index + 2 < argc ? argv[index + 2] : NULL)
        : (ctx->batch && index < 10
        ? ctx->batch->parameters[index] : NULL);
    if (!word || word[0] != '-' || strcmp(word, "--") == 0 ||
        word[1] == '\0') {
        if (word && strcmp(word, "--") == 0) {
            index++;
            snprintf(indexValue, sizeof(indexValue), "%d", index);
            SetEnvironmentVariableA("OPTIND", indexValue);
        }
        SetEnvironmentVariableA(offsetName, "1");
        return 1;
    }
    char option = word[optionOffset];
    if (!option) option = word[1], optionOffset = 1;
    const char *position = strchr(options, option);
    if (!position) {
        SetEnvironmentVariableA("OPTARG", word + optionOffset);
        SetEnvironmentVariableA(name, "?");
        snprintf(indexValue, sizeof(indexValue), "%d", index + 1);
        SetEnvironmentVariableA("OPTIND", indexValue);
        snprintf(offsetValue, sizeof(offsetValue), "%d", optionOffset);
        SetEnvironmentVariableA(offsetName, offsetValue);
        return 0;
    }
    char optionText[2] = {option, '\0'};
    SetEnvironmentVariableA(name, optionText);
    if (position[1] == ':') {
        const char *argument = word[optionOffset + 1] ? word + optionOffset + 1 :
            (argc > index + 3 ? argv[index + 3] : NULL);
        if (!argument && argc <= 3 && ctx->batch &&
            index + 1 < ctx->batch->argumentCount)
            argument = ctx->batch->parameters[index + 1];
        if (!argument) {
            SetEnvironmentVariableA(name, silentErrors ? ":" : "?");
            if (!silentErrors) fprintf(stderr, "%s: option requires an argument -- %c\n",
                                         argv[0], option);
            SetEnvironmentVariableA("OPTARG", optionText);
            index++;
        } else {
            SetEnvironmentVariableA("OPTARG", argument);
            index += word[optionOffset + 1] ? 1 : 2;
            optionOffset = 1;
        }
    } else {
        SetEnvironmentVariableA("OPTARG", "");
        if (word[optionOffset + 1]) optionOffset++;
        else {
            index++;
            optionOffset = 1;
        }
    }
    snprintf(indexValue, sizeof(indexValue), "%d", index);
    SetEnvironmentVariableA("OPTIND", indexValue);
    snprintf(offsetValue, sizeof(offsetValue), "%d", optionOffset);
    SetEnvironmentVariableA(offsetName, offsetValue);
    return 0;
}


int PosixLet(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    double value = 0.0;
    for (int i = 1; i < argc; i++) {
        char expression[MAX_INPUT_BUFFER];
        snprintf(expression, sizeof(expression), "%s", argv[i]);
        char *assignment = strchr(expression, '=');
        char *increment = strstr(expression, "++");
        char *decrement = strstr(expression, "--");
        char *destination = NULL;
        if (assignment && (assignment == expression || assignment[-1] != '=')) {
            *assignment++ = '\0';
            destination = trim(expression);
        }
        bool valid = false;
        if (increment || decrement) {
            char name[128];
            char *operator = increment ? increment : decrement;
            bool prefix = operator == expression;
            size_t length = prefix ? strlen(operator + 2) : (size_t)(operator - expression);
            if (length == 0 || length >= sizeof(name)) return 1;
            memcpy(name, prefix ? operator + 2 : expression, length);
            name[length] = '\0';
            char oldValue[128] = "0";
            getEnvironmentValue(name, oldValue, sizeof(oldValue));
            value = strtod(oldValue, NULL) + (increment ? 1 : -1);
            char formatted[128];
            formatArithmeticResult(formatted, sizeof(formatted), value);
            setPosixScalar(name, formatted);
            valid = true;
        } else value = floatingArithmeticValue(destination ? assignment : argv[i], &valid);
        if (!valid) return 1;
        if (destination) {
            char formatted[128];
            formatArithmeticResult(formatted, sizeof(formatted), value);
            if (!setPosixScalar(destination, formatted)) return 1;
        }
    }
    return value == 0 ? 1 : 0;
}

static int setPosixPositionalParameters(ShellContext *ctx, int count, char **values) {
    if (!ctx->batch) {
        ctx->batch = calloc(1, sizeof(BatchContext));
        if (!ctx->batch) return 1;
        snprintf(ctx->batch->path, sizeof(ctx->batch->path), "xsh");
    }
    BatchContext *batch = ctx->batch;
    for (int i = 0; i < 10; i++) {
        free(batch->parameters[i]);
        batch->parameters[i] = NULL;
    }
    for (int i = 0; i < batch->argumentCount; i++) free(batch->arguments[i]);
    int newCount = 1 + (count > 0 ? count : 0);
    char **newArgs = realloc(batch->arguments, (size_t)newCount * sizeof(char *));
    if (!newArgs) return 1;
    batch->arguments = newArgs;
    batch->argumentCount = newCount;
    const char *prog = batch->path[0] ? batch->path : "xsh";
    batch->parameters[0] = _strdup(prog);
    batch->arguments[0] = _strdup(prog);
    for (int i = 0; i < count; i++) {
        if (i + 1 < 10) batch->parameters[i + 1] = _strdup(values[i]);
        batch->arguments[i + 1] = _strdup(values[i]);
    }
    free(batch->allParameters);
    size_t size = 1;
    for (int i = 1; i < batch->argumentCount; i++)
        size += strlen(batch->arguments[i]) + 1;
    batch->allParameters = calloc(size, 1);
    if (batch->allParameters) {
        for (int i = 1; i < batch->argumentCount; i++) {
            if (i > 1) strcat_s(batch->allParameters, size, " ");
            strcat_s(batch->allParameters, size, batch->arguments[i]);
        }
    }
    return 0;
}

int PosixSet(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (argc == 1) return enumerateEnvironment(NULL);
    int positionalStart = -1;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--") == 0) {
            positionalStart = i + 1;
            break;
        }
        if (argv[i][0] != '-' && argv[i][0] != '+') {
            positionalStart = i;
            break;
        }
        bool enable = argv[i][0] == '-';
        for (const char *option = argv[i] + 1; *option; option++) {
            if (*option == 'o') {
                const char *optName = option[1] ? (option + 1) : (i + 1 < argc ? argv[++i] : NULL);
                if (!optName) return enumerateEnvironment("XSH_SET_OPTION_");
                char variable[128];
                snprintf(variable, sizeof(variable), "XSH_SET_OPTION_%s", optName);
                SetEnvironmentVariableA(variable, enable ? "1" : NULL);
                if (strcmp(optName, "errexit") == 0)
                    SetEnvironmentVariableA("XSH_SET_e", enable ? "1" : NULL);
                else if (strcmp(optName, "nounset") == 0)
                    SetEnvironmentVariableA("XSH_SET_u", enable ? "1" : NULL);
                else if (strcmp(optName, "noglob") == 0)
                    ctx->posixNoGlob = enable;
                else if (strcmp(optName, "xtrace") == 0)
                    SetEnvironmentVariableA("XSH_SET_x", enable ? "1" : NULL);
                else if (strcmp(optName, "noclobber") == 0)
                    SetEnvironmentVariableA("XSH_SET_C", enable ? "1" : NULL);
                break;
            }
            if (*option == 'f') {
                ctx->posixNoGlob = enable;
                continue;
            }
            char name[32];
            snprintf(name, sizeof(name), "XSH_SET_%c", *option);
            SetEnvironmentVariableA(name, enable ? "1" : NULL);
        }
    }
    if (positionalStart >= 0) {
        return setPosixPositionalParameters(ctx, argc - positionalStart,
                                            argv + positionalStart);
    }
    return 0;
}

int PosixTypeset(ShellContext *ctx, int argc, char **argv, const char *raw) {
    bool readonly = false, integer = false, floating = false, exported = false, global = false;
    bool indexedArray = false, associativeArray = false, lower = false, upper = false;
    bool nameref = false, traced = false, compound = false, function = false, print = false;
    bool zeroPad = false, binary = false, shortName = false;
    bool subtract = false;
    char specifiedAttributes[64] = "";
    int precision = 10, width = 0, integerBase = 0;
    int start = 1;
    for (; start < argc && (argv[start][0] == '-' || argv[start][0] == '+'); start++) {
        subtract = argv[start][0] == '+';
        if (strcmp(argv[start], "--") == 0) {
            start++;
            break;
        }
        for (const char *option = argv[start] + 1; *option; option++) {
            if (strchr("aACFEilunrtx", *option)) {
                char one[2] = {*option, '\0'};
                appendText(specifiedAttributes, sizeof(specifiedAttributes), one);
            }
            switch (*option) {
                case 'a': indexedArray = !subtract; break;
                case 'A': associativeArray = !subtract; break;
                case 'C': compound = !subtract; break;
                case 'E': case 'F':
                    floating = !subtract;
                    if (isdigit((unsigned char)option[1])) {
                        precision = (int)strtol(option + 1, (char **)&option, 10);
                        option--;
                    }
                    break;
                case 'i':
                    integer = !subtract;
                    if (isdigit((unsigned char)option[1])) {
                        integerBase = (int)strtol(option + 1, (char **)&option, 10);
                        option--;
                    }
                    break;
                case 'l': lower = !subtract; break;
                case 'u': upper = !subtract; break;
                case 'n': nameref = !subtract; break;
                case 'r': readonly = !subtract; break;
                case 't': traced = !subtract; break;
                case 'x': exported = !subtract; break;
                case 'f': function = !subtract; break;
                case 'g': global = true; break;
                case 'p': print = true; break;
                case 'L':
                    width = atoi(option + 1);
                    while (isdigit((unsigned char)option[1])) option++;
                    break;
                case 'R':
                    width = -atoi(option + 1);
                    while (isdigit((unsigned char)option[1])) option++;
                    break;
                case 'Z':
                    zeroPad = true;
                    if (isdigit((unsigned char)option[1])) {
                        width = (int)strtol(option + 1, (char **)&option, 10);
                        option--;
                    }
                    break;
                case 'I':
                case 'H':
                case 'S':
                case 'T':
                case 'X':
                case 'b':
                    if (*option == 'b') binary = true;
                    if (*option == 'S') shortName = true;
                    break;
                case 'm':
                    break;
                default:
                    return 2;
            }
        }
    }
    if (ctx->functionDepth && !global) {
        for (int requested = start; requested < argc; requested++) {
            char declaration[MAX_INPUT_BUFFER], *equals;
            snprintf(declaration, sizeof(declaration), "%s", argv[requested]);
            equals = strchr(declaration, '=');
            if (equals) *equals = '\0';
            char *opening = strstr(declaration, "=(");
            if (opening) *opening = '\0';
            if (!declaration[0]) continue;
            char backupName[MAX_PATH], oldValue[MAX_ENV_VALUE] = "";
            snprintf(backupName, sizeof(backupName), "XSH_LOCAL_%d_%s",
                     ctx->functionDepth, declaration);
            char backupExists[8] = "";
            if (!getEnvironmentValue(backupName, backupExists, sizeof(backupExists))) {
                bool existed = getEnvironmentValue(declaration, oldValue, sizeof(oldValue));
                SetEnvironmentVariableA(backupName, existed ? oldValue : "");
            }
            char attrName[256], oldAttributes[128] = "", attrBackup[256];
            snprintf(attrName, sizeof(attrName), "XSH_ATTR_%s", declaration);
            getEnvironmentValue(attrName, oldAttributes, sizeof(oldAttributes));
            snprintf(attrBackup, sizeof(attrBackup), "XSH_LOCAL_ATTR_%d_%s",
                     ctx->functionDepth, declaration);
            SetEnvironmentVariableA(attrBackup, oldAttributes);
        }
    }
    if (print || start == argc) {
        LPCH environment = GetEnvironmentStringsA();
        if (!environment) return 1;
        bool found = false;
        for (LPCH item = environment; *item; item += strlen(item) + 1) {
            if (_strnicmp(item, "XSH_ATTR_", 9) == 0) continue;
            if (function) {
                if (_strnicmp(item, "XSH_FUNCTION_", 13) != 0) continue;
            }
            for (int requested = start; requested == start || requested < argc; requested++) {
                if (start < argc && strncmp(item, argv[requested], strlen(argv[requested])) != 0)
                    continue;
                if (start < argc && item[strlen(argv[requested])] != '=') continue;
                char *equals = strchr(item, '=');
                char variable[128] = "";
                if (equals) {
                    size_t length = (size_t)(equals - item);
                    if (length < sizeof(variable)) memcpy(variable, item, length);
                    variable[length] = '\0';
                }
                char attributeName[256] = "", attributes[64] = "";
                snprintf(attributeName, sizeof(attributeName), "XSH_ATTR_%s", variable);
                getEnvironmentValue(attributeName, attributes, sizeof(attributes));
                printf("declare -%s %s\n", attributes[0] ? attributes : "-", item);
                found = true;
                break;
            }
            if (start == argc) break;
        }
        FreeEnvironmentStringsA(environment);
        for (int requested = start; requested < argc; requested++) {
            if (!arrayLength(argv[requested])) continue;
        char attrName[MAX_PATH], attrs[64] = "";
        snprintf(attrName, sizeof(attrName), "XSH_ATTR_%s", argv[requested]);
        getEnvironmentValue(attrName, attrs, sizeof(attrs));
            printf("declare -%c %s=(", strchr(attrs, 'A') ? 'A' : 'a', argv[requested]);
            ArrayEntry entries[MAX_ARGS];
            int entryCount = collectArrayEntries(argv[requested], entries, MAX_ARGS);
            for (int entry = 0; entry < entryCount; entry++) {
                if (entry) putchar(' ');
                printf("[%s]=%s", entries[entry].key, entries[entry].value);
            }
            printf(")\n");
            found = true;
        }
        return found || start == argc ? 0 : 1;
    }
    if ((indexedArray || associativeArray) && raw) {
        const char *arraySyntax = strstr(raw, "=(");
        if (arraySyntax) {
            char nameText[MAX_INPUT_BUFFER];
            const char *nameStart = raw + strlen(argv[0]);
            while (*nameStart && *nameStart != ' ' && *nameStart != '\t') nameStart++;
            while (*nameStart == ' ' || *nameStart == '\t') nameStart++;
            while (*nameStart == '-' || *nameStart == '+') {
                while (*nameStart && !isspace((unsigned char)*nameStart)) nameStart++;
                while (*nameStart == ' ' || *nameStart == '\t') nameStart++;
            }
            size_t nameLength = (size_t)(arraySyntax - nameStart);
            if (nameLength >= sizeof(nameText)) return 2;
            memcpy(nameText, nameStart, nameLength);
            nameText[nameLength] = '\0';
            char *arrayName = trim(nameText);
            const char *valueStart = arraySyntax + 2;
            const char *valueEnd = strrchr(valueStart, ')');
            if (!valueEnd) return 2;
            unsetArray(arrayName);
            char values[MAX_INPUT_BUFFER];
            size_t valueLength = (size_t)(valueEnd - valueStart);
            if (valueLength >= sizeof(values)) return 2;
            memcpy(values, valueStart, valueLength);
            values[valueLength] = '\0';
            char *items[MAX_ARGS];
            int itemCount = parseArguments(values, items);
            for (int item = 0; item < itemCount; item++) {
                char index[128];
                char *value = items[item];
                char *elementEnd = value[0] == '[' ? strchr(value, ']') : NULL;
                char *elementEquals = elementEnd ? strchr(elementEnd, '=') : NULL;
                if (elementEnd && elementEquals) {
                    *elementEnd = '\0';
                    *elementEquals++ = '\0';
                    snprintf(index, sizeof(index), "%s", value + 1);
                    value = elementEquals;
                } else snprintf(index, sizeof(index), "%d", item);
                setArrayValue(arrayName, index, value);
            }
            char marker[256];
            snprintf(marker, sizeof(marker), "XSH_ATTR_%s", arrayName);
            SetEnvironmentVariableA(marker, associativeArray ? "A" : "a");
            return 0;
        }

    }
    for (int i = start; i < argc; i++) {
        char declaration[MAX_INPUT_BUFFER];
        snprintf(declaration, sizeof(declaration), "%s", argv[i]);
        char *opening = strstr(declaration, "=(");
        if (opening && (indexedArray || associativeArray)) {
            *opening = '\0';
            unsetArray(declaration);
            char values[MAX_INPUT_BUFFER];
            snprintf(values, sizeof(values), "%s", opening + 2);
            char *closing = strrchr(values, ')');
            if (closing) *closing = '\0';
            char *items[MAX_ARGS];
            int itemCount = parseArguments(values, items);
            for (int item = 0; item < itemCount; item++) {
                char index[128];
                char *value = items[item];
                char *elementEnd = value[0] == '[' ? strchr(value, ']') : NULL;
                char *elementEquals = elementEnd ? strchr(elementEnd, '=') : NULL;
                if (elementEnd && elementEquals) {
                    *elementEnd = '\0';
                    *elementEquals++ = '\0';
                    snprintf(index, sizeof(index), "%s", value + 1);
                    value = elementEquals;
                } else snprintf(index, sizeof(index), "%d", item);
                setArrayValue(declaration, index, value);
            }
            continue;
        }
        char *equals = strchr(declaration, '=');
        if (equals) *equals++ = '\0';
        if (equals) {
            char marker[128];
            snprintf(marker, sizeof(marker), "XSH_READONLY_%s", declaration);
            char old[8] = "";
            if (getEnvironmentValue(marker, old, sizeof(old))) {
                fprintf(stderr, "typeset: %s: readonly variable\n", declaration);
                continue;
            }
            if (integer || floating) {
                bool valid = false;
                double value = floatingArithmeticValue(equals, &valid);
                if (!valid) return 1;
                char result[128];
                if (floating) snprintf(result, sizeof(result), "%.*g", precision, value);
                else if (zeroPad && width > 0)
                    snprintf(result, sizeof(result), "%0*lld", width, (long long)value);
                else if (binary)
                    snprintf(result, sizeof(result), "%016llX", (unsigned long long)value);
                else if (integerBase >= 2 && integerBase <= 36) {
                    long long number = (long long)value;
                    _i64toa_s(number, result, sizeof(result), integerBase);
                    number = strtoll(result, NULL, integerBase);
                    snprintf(result, sizeof(result), "%lld", number);
                }
                else formatArithmeticResult(result, sizeof(result), value);
                if (!setPosixScalar(declaration, result)) return 1;
            } else {
                char paddedZero[MAX_INPUT_BUFFER];
                if (zeroPad && width > 0) {
                    snprintf(paddedZero, sizeof(paddedZero), "%s", equals);
                    while ((int)strlen(paddedZero) < width) {
                        memmove(paddedZero + 1, paddedZero, strlen(paddedZero) + 1);
                        paddedZero[0] = '0';
                    }
                    equals = paddedZero;
                }
                if (lower) _strlwr_s(equals, strlen(equals) + 1);
                if (upper) _strupr_s(equals, strlen(equals) + 1);
                if (width > 0 && (int)strlen(equals) < width) {
                    char padded[MAX_INPUT_BUFFER] = "";
                    while ((int)(strlen(padded) + strlen(equals)) < width) appendText(padded, sizeof(padded), " ");
                    appendText(padded, sizeof(padded), equals);
                    equals = padded;
                } else if (width < 0 && (int)strlen(equals) < -width) {
                    char padded[MAX_INPUT_BUFFER] = "";
                    snprintf(padded, sizeof(padded), "%s", equals);
                    while ((int)strlen(padded) < -width) appendText(padded, sizeof(padded), " ");
                    equals = padded;
                }
                if (!setPosixScalar(declaration, equals)) return 1;
            }
        }
        if (compound && raw) {
            const char *open = strstr(raw, "=(");
            if (open) {
                char *nameStart = (char *)raw + strlen(argv[0]);
                while (*nameStart && isspace((unsigned char)*nameStart)) nameStart++;
                while (*nameStart == '-' || *nameStart == '+') {
                    while (*nameStart && !isspace((unsigned char)*nameStart)) nameStart++;
                    while (*nameStart && isspace((unsigned char)*nameStart)) nameStart++;
                }
                char compoundName[128] = "";
                size_t nameLength = (size_t)(open - nameStart);
                if (nameLength >= sizeof(compoundName)) return 2;
                memcpy(compoundName, nameStart, nameLength);
                compoundName[nameLength] = '\0';
                char values[MAX_INPUT_BUFFER] = "";
                snprintf(values, sizeof(values), "%s", open + 2);
                char *close = strrchr(values, ')');
                if (close) *close = '\0';
                char *members[MAX_ARGS];
                int memberCount = parseArguments(values, members);
                for (int memberIndex = 0; memberIndex < memberCount; memberIndex++) {
                    char *memberEquals = strchr(members[memberIndex], '=');
                    if (!memberEquals) continue;
                    *memberEquals++ = '\0';
                    char storage[512];
                    snprintf(storage, sizeof(storage), "XSH_COMPOUND_%s_%s",
                             trim(compoundName), members[memberIndex]);
                    SetEnvironmentVariableA(storage, memberEquals);
                }
                char marker[256];
                snprintf(marker, sizeof(marker), "XSH_ATTR_%s", trim(compoundName));
                SetEnvironmentVariableA(marker, "C");
                return 0;
            }
        }
        char attributes[128] = "";
        if (readonly) appendText(attributes, sizeof(attributes), "r");
        if (integer) appendText(attributes, sizeof(attributes), "i");
        if (floating) appendText(attributes, sizeof(attributes), "F");
        if (exported) appendText(attributes, sizeof(attributes), "x");
        if (indexedArray) appendText(attributes, sizeof(attributes), "a");
        if (associativeArray) appendText(attributes, sizeof(attributes), "A");
        if (lower) appendText(attributes, sizeof(attributes), "l");
        if (upper) appendText(attributes, sizeof(attributes), "u");
        if (nameref) appendText(attributes, sizeof(attributes), "n");
        if (traced) appendText(attributes, sizeof(attributes), "t");
        if (compound) appendText(attributes, sizeof(attributes), "C");
        if (zeroPad) appendText(attributes, sizeof(attributes), "Z");
        if (binary) appendText(attributes, sizeof(attributes), "b");
        if (shortName) appendText(attributes, sizeof(attributes), "S");
        if (attributes[0]) {
            char marker[128];
            snprintf(marker, sizeof(marker), "XSH_ATTR_%s", declaration);
            char merged[128] = "";
            char existing[128] = "";
            getEnvironmentValue(marker, existing, sizeof(existing));
            if (subtract) {
                for (const char *value = existing; *value; value++) {
                    if (!strchr(specifiedAttributes, *value)) {
                        char one[2] = {*value, '\0'};
                        appendText(merged, sizeof(merged), one);
                    }
                }
            } else {
                snprintf(merged, sizeof(merged), "%s", existing);
                for (const char *value = attributes; *value; value++) {
                    if (!strchr(merged, *value)) {
                        char one[2] = {*value, '\0'};
                        appendText(merged, sizeof(merged), one);
                    }
                }
            }
            SetEnvironmentVariableA(marker, merged[0] ? merged : NULL);
        } else if (subtract && specifiedAttributes[0]) {
            char marker[128];
            snprintf(marker, sizeof(marker), "XSH_ATTR_%s", declaration);
            char existing[128] = "", merged[128] = "";
            getEnvironmentValue(marker, existing, sizeof(existing));
            for (const char *value = existing; *value; value++) {
                if (!strchr(specifiedAttributes, *value)) {
                    char one[2] = {*value, '\0'};
                    appendText(merged, sizeof(merged), one);
                }
            }
            SetEnvironmentVariableA(marker, merged[0] ? merged : NULL);
        }
        if (readonly) {
            char marker[128];
            snprintf(marker, sizeof(marker), "XSH_READONLY_%s", declaration);
            if (subtract && strchr(specifiedAttributes, 'r')) SetEnvironmentVariableA(marker, NULL);
            else if (readonly) SetEnvironmentVariableA(marker, "1");
        }
        if (exported) {
            char value[MAX_ENV_VALUE] = "";
            getEnvironmentValue(declaration, value, sizeof(value));
            SetEnvironmentVariableA(declaration, value);
        }
        if (global) (void)ctx;
    }
    (void)raw;
    return 0;
}

int PosixInteger(ShellContext *ctx, int argc, char **argv, const char *raw) {
    char *arguments[MAX_ARGS];
    arguments[0] = argv[0];
    arguments[1] = (char *)"-i";
    for (int i = 1; i < argc && i + 2 < MAX_ARGS; i++) arguments[i + 1] = argv[i];
    arguments[argc + 1] = NULL;
    return PosixTypeset(ctx, argc + 1, arguments, raw);
}

int PosixFloat(ShellContext *ctx, int argc, char **argv, const char *raw) {
    char *arguments[MAX_ARGS];
    arguments[0] = argv[0];
    arguments[1] = (char *)"-F";
    for (int i = 1; i < argc && i + 2 < MAX_ARGS; i++) arguments[i + 1] = argv[i];
    arguments[argc + 1] = NULL;
    return PosixTypeset(ctx, argc + 1, arguments, raw);
}

int PosixNameref(ShellContext *ctx, int argc, char **argv, const char *raw) {
    char *arguments[MAX_ARGS];
    arguments[0] = argv[0];
    arguments[1] = (char *)"-n";
    for (int i = 1; i < argc && i + 2 < MAX_ARGS; i++) arguments[i + 1] = argv[i];
    arguments[argc + 1] = NULL;
    return PosixTypeset(ctx, argc + 1, arguments, raw);
}

int PosixCompound(ShellContext *ctx, int argc, char **argv, const char *raw) {
    char *arguments[MAX_ARGS];
    arguments[0] = argv[0];
    arguments[1] = (char *)"-C";
    for (int i = 1; i < argc && i + 2 < MAX_ARGS; i++) arguments[i + 1] = argv[i];
    arguments[argc + 1] = NULL;
    return PosixTypeset(ctx, argc + 1, arguments, raw);
}

