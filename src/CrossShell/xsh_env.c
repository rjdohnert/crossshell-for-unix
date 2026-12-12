#include "xsh_internal.h"
#include "xsh_expansion.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void encodeCaseKey(const char *src, char *dst, size_t dstSize) {
    size_t out = 0;
    for (size_t i = 0; src && src[i] && out + 1 < dstSize; i++) {
        unsigned char ch = (unsigned char)src[i];
        if (ch == '~') {
            if (out + 2 >= dstSize) break;
            dst[out++] = '~';
            dst[out++] = '~';
        } else if (ch >= 'A' && ch <= 'Z') {
            if (out + 2 >= dstSize) break;
            dst[out++] = '~';
            dst[out++] = (char)(ch - 'A' + 'a');
        } else {
            dst[out++] = (char)ch;
        }
    }
    dst[out] = '\0';
}

void decodeCaseKey(const char *src, char *dst, size_t dstSize) {
    size_t out = 0;
    for (size_t i = 0; src && src[i] && out + 1 < dstSize; i++) {
        if (src[i] == '~' && src[i + 1]) {
            i++;
            if (src[i] == '~') dst[out++] = '~';
            else if (src[i] >= 'a' && src[i] <= 'z') dst[out++] = (char)(src[i] - 'a' + 'A');
            else dst[out++] = src[i];
        } else {
            dst[out++] = src[i];
        }
    }
    dst[out] = '\0';
}

void setArrayValue(const char *name, const char *index, const char *value) {
    char encoded[256];
    encodeCaseKey(name, encoded, sizeof(encoded));
    char variable[MAX_PATH];
    snprintf(variable, sizeof(variable), "XSH_ARRAY_%s_%s", encoded, index);
    SetEnvironmentVariableA(variable, value);
}

bool getArrayValue(const char *name, const char *index, char *out, size_t outSize) {
    char encoded[256];
    encodeCaseKey(name, encoded, sizeof(encoded));
    char variable[MAX_PATH];
    snprintf(variable, sizeof(variable), "XSH_ARRAY_%s_%s", encoded, index);
    return getEnvironmentValue(variable, out, outSize);
}

void unsetArrayKey(const char *name, const char *index) {
    char encoded[256];
    encodeCaseKey(name, encoded, sizeof(encoded));
    char variable[MAX_PATH];
    snprintf(variable, sizeof(variable), "XSH_ARRAY_%s_%s", encoded, index);
    SetEnvironmentVariableA(variable, NULL);
}

static int compareArrayEntries(const void *left, const void *right) {
    const ArrayEntry *a = left;
    const ArrayEntry *b = right;
    char *aEnd = NULL, *bEnd = NULL;
    long long aIndex = strtoll(a->key, &aEnd, 10);
    long long bIndex = strtoll(b->key, &bEnd, 10);
    if (!*aEnd && !*bEnd && aIndex != bIndex)
        return aIndex < bIndex ? -1 : 1;
    return _stricmp(a->key, b->key);
}

int collectArrayEntries(const char *name, ArrayEntry *entries, int maximum) {
    char encoded[256];
    encodeCaseKey(name, encoded, sizeof(encoded));
    char prefix[MAX_PATH];
    snprintf(prefix, sizeof(prefix), "XSH_ARRAY_%s_", encoded);
    size_t prefixLength = strlen(prefix);
    int count = 0;
    LPCH environment = GetEnvironmentStringsA();
    if (!environment) return 0;
    for (LPCH item = environment; *item && count < maximum; item += strlen(item) + 1) {
        if (_strnicmp(item, prefix, prefixLength) != 0) continue;
        char *equals = strchr(item, '=');
        if (!equals) continue;
        size_t keyLength = (size_t)(equals - (item + prefixLength));
        if (keyLength >= sizeof(entries[count].key)) continue;
        memcpy(entries[count].key, item + prefixLength, keyLength);
        entries[count].key[keyLength] = '\0';
        snprintf(entries[count].value, sizeof(entries[count].value), "%s", equals + 1);
        count++;
    }
    FreeEnvironmentStringsA(environment);
    qsort(entries, (size_t)count, sizeof(entries[0]), compareArrayEntries);
    return count;
}

int arrayLength(const char *name) {
    char encoded[256];
    encodeCaseKey(name, encoded, sizeof(encoded));
    char prefix[MAX_PATH];
    snprintf(prefix, sizeof(prefix), "XSH_ARRAY_%s_", encoded);
    size_t prefixLength = strlen(prefix);
    int count = 0;
    LPCH environment = GetEnvironmentStringsA();
    if (!environment) return 0;
    for (LPCH item = environment; *item; item += strlen(item) + 1)
        if (_strnicmp(item, prefix, prefixLength) == 0) count++;
    FreeEnvironmentStringsA(environment);
    return count;
}

void unsetArray(const char *name) {
    char encoded[256];
    encodeCaseKey(name, encoded, sizeof(encoded));
    char prefix[MAX_PATH];
    snprintf(prefix, sizeof(prefix), "XSH_ARRAY_%s_", encoded);
    size_t prefixLength = strlen(prefix);
    char variables[MAX_ARGS][MAX_PATH];
    int count = 0;
    LPCH environment = GetEnvironmentStringsA();
    if (!environment) return;
    for (LPCH item = environment; *item && count < MAX_ARGS; item += strlen(item) + 1) {
        if (_strnicmp(item, prefix, prefixLength) == 0) {
            char *equals = strchr(item, '=');
            if (!equals) continue;
            size_t length = equals ? (size_t)(equals - item) : strlen(item);
            if (length >= sizeof(variables[0])) continue;
            memcpy(variables[count], item, length);
            variables[count][length] = '\0';
            count++;
        }
    }
    FreeEnvironmentStringsA(environment);
    for (int i = 0; i < count; i++) SetEnvironmentVariableA(variables[i], NULL);
}

extern Command g_Commands[];

static PosixVar *findPosixVar(const ShellContext *ctx, const char *name) {
    if (!ctx || !name) return NULL;
    for (int i = 0; i < ctx->posixVarCount; i++) {
        if (strcmp(ctx->posixVars[i].name, name) == 0)
            return &ctx->posixVars[i];
    }
    return NULL;
}

static void normalizeWin32EnvName(char *name, size_t nameSize) {
    static const char *const canonical[] = {
        "PATH", "PATHEXT", "COMSPEC", "SYSTEMROOT",
        "TEMP", "TMP", "USERPROFILE", "HOME", "HOMEDRIVE", "HOMEPATH"
    };
    for (size_t i = 0; i < sizeof(canonical) / sizeof(canonical[0]); i++) {
        if (_stricmp(name, canonical[i]) == 0) {
            snprintf(name, nameSize, "%s", canonical[i]);
            return;
        }
    }
}

static bool isCaseInsensitiveWin32Var(const char *name) {
    static const char *const canonical[] = {
        "PATH", "PATHEXT", "COMSPEC", "SYSTEMROOT",
        "TEMP", "TMP", "USERPROFILE", "HOME", "HOMEDRIVE", "HOMEPATH"
    };
    for (size_t i = 0; i < sizeof(canonical) / sizeof(canonical[0]); i++) {
        if (_stricmp(name, canonical[i]) == 0) return true;
    }
    return false;
}

static bool hasExactWin32EnvName(const char *name) {
    LPCH env = GetEnvironmentStringsA();
    if (!env) return false;
    size_t len = strlen(name);
    bool ignoreCase = isCaseInsensitiveWin32Var(name);
    bool found = false;
    for (LPCH item = env; *item; item += strlen(item) + 1) {
        bool match = ignoreCase
            ? (_strnicmp(item, name, len) == 0)
            : (strncmp(item, name, len) == 0);
        if (match && item[len] == '=') {
            found = true;
            break;
        }
    }
    FreeEnvironmentStringsA(env);
    return found;
}

void setPosixVar(ShellContext *ctx, const char *name, const char *value, int exportedFlag) {
    if (!ctx || !name || !*name) return;
    PosixVar *var = findPosixVar(ctx, name);
    if (!var) {
        if (ctx->posixVarCount == ctx->posixVarCapacity) {
            int nextCap = ctx->posixVarCapacity ? ctx->posixVarCapacity * 2 : 32;
            PosixVar *next = realloc(ctx->posixVars, (size_t)nextCap * sizeof(PosixVar));
            if (!next) return;
            ctx->posixVars = next;
            ctx->posixVarCapacity = nextCap;
        }
        var = &ctx->posixVars[ctx->posixVarCount++];
        var->name = _strdup(name);
        var->value = NULL;
        var->exported = hasExactWin32EnvName(name);
    }
    if (exportedFlag >= 0) var->exported = (exportedFlag != 0);
    if (value) {
        free(var->value);
        var->value = _strdup(value);
        if (var->exported) {
            SetEnvironmentVariableA(name, value[0] ? value : NULL);
        }
    } else if (exportedFlag == 1 && var->value) {
        SetEnvironmentVariableA(name, var->value[0] ? var->value : NULL);
    } else if (exportedFlag == 0) {
        SetEnvironmentVariableA(name, NULL);
    }
}

void unsetPosixVar(ShellContext *ctx, const char *name) {
    if (!ctx || !name || !*name) return;
    PosixVar *var = findPosixVar(ctx, name);
    if (var) {
        free(var->value);
        var->value = NULL;
        if (var->exported) SetEnvironmentVariableA(name, NULL);
        var->exported = false;
    } else {
        if (ctx->posixVarCount == ctx->posixVarCapacity) {
            int nextCap = ctx->posixVarCapacity ? ctx->posixVarCapacity * 2 : 32;
            PosixVar *next = realloc(ctx->posixVars, (size_t)nextCap * sizeof(PosixVar));
            if (!next) return;
            ctx->posixVars = next;
            ctx->posixVarCapacity = nextCap;
        }
        var = &ctx->posixVars[ctx->posixVarCount++];
        var->name = _strdup(name);
        var->value = NULL;
        var->exported = false;
        if (hasExactWin32EnvName(name)) SetEnvironmentVariableA(name, NULL);
    }
}

void clonePosixVars(const ShellContext *src, ShellContext *dst) {
    dst->posixVars = NULL;
    dst->posixVarCount = 0;
    dst->posixVarCapacity = 0;
    if (!src || src->posixVarCount <= 0) return;
    dst->posixVars = calloc((size_t)src->posixVarCount, sizeof(PosixVar));
    if (!dst->posixVars) return;
    dst->posixVarCapacity = src->posixVarCount;
    for (int i = 0; i < src->posixVarCount; i++) {
        dst->posixVars[i].name = _strdup(src->posixVars[i].name);
        dst->posixVars[i].value = src->posixVars[i].value ? _strdup(src->posixVars[i].value) : NULL;
        dst->posixVars[i].exported = src->posixVars[i].exported;
    }
    dst->posixVarCount = src->posixVarCount;
}

void freePosixVars(ShellContext *ctx) {
    if (!ctx || !ctx->posixVars) return;
    for (int i = 0; i < ctx->posixVarCount; i++) {
        free(ctx->posixVars[i].name);
        free(ctx->posixVars[i].value);
    }
    free(ctx->posixVars);
    ctx->posixVars = NULL;
    ctx->posixVarCount = 0;
    ctx->posixVarCapacity = 0;
}

void xshSeedPosixVarsFromEnvironment(ShellContext *ctx) {
    if (!ctx) return;
    LPCH env = GetEnvironmentStringsA();
    if (!env) return;
    for (LPCH item = env; *item; item += strlen(item) + 1) {
        if (_strnicmp(item, "XSH_PVAR_", 9) == 0) {
            const char *eq = strchr(item + 9, '=');
            if (!eq || eq == item + 9) continue;
            char encoded[512];
            size_t elen = (size_t)(eq - (item + 9));
            if (elen >= sizeof(encoded)) continue;
            memcpy(encoded, item + 9, elen);
            encoded[elen] = '\0';
            char decoded[256];
            decodeCaseKey(encoded, decoded, sizeof(decoded));
            setPosixVar(ctx, decoded, eq + 1, 1);
            continue;
        }
        if (item[0] == '=' || _strnicmp(item, "XSH_", 4) == 0) continue;
        const char *eq = strchr(item, '=');
        if (!eq || eq == item) continue;
        char name[256];
        size_t nlen = (size_t)(eq - item);
        if (nlen >= sizeof(name)) continue;
        memcpy(name, item, nlen);
        name[nlen] = '\0';
        normalizeWin32EnvName(name, sizeof(name));
        if (!findPosixVar(ctx, name)) {
            if (ctx->posixVarCount == ctx->posixVarCapacity) {
                int nextCap = ctx->posixVarCapacity ? ctx->posixVarCapacity * 2 : 64;
                PosixVar *next = realloc(ctx->posixVars, (size_t)nextCap * sizeof(PosixVar));
                if (!next) break;
                ctx->posixVars = next;
                ctx->posixVarCapacity = nextCap;
            }
            PosixVar *var = &ctx->posixVars[ctx->posixVarCount++];
            var->name = _strdup(name);
            var->value = _strdup(eq + 1);
            var->exported = true;
        }
    }
    FreeEnvironmentStringsA(env);
}

static bool appendEnvironmentEntry(char **block, size_t *capacity,
                                   size_t *used, const char *entry,
                                   size_t length) {
    size_t maximum = (size_t)-1;
    if (length > maximum - *used - 2) return false;
    size_t required = *used + length + 2;
    while (required > *capacity) {
        if (*capacity > maximum / 2) return false;
        size_t nextCapacity = *capacity * 2;
        char *next = realloc(*block, nextCapacity);
        if (!next) return false;
        *block = next;
        *capacity = nextCapacity;
    }
    memcpy(*block + *used, entry, length);
    *used += length;
    (*block)[(*used)++] = '\0';
    return true;
}

static bool isOverriddenInChildEnv(const ShellContext *ctx, const char *name) {
    if (findPosixVar(ctx, name)) return true;
    for (int i = 0; i < ctx->posixVarCount; i++) {
        if (ctx->posixVars[i].exported &&
            _stricmp(ctx->posixVars[i].name, name) == 0) {
            return true;
        }
    }
    return false;
}

bool xshBuildPosixEnvironmentBlock(const ShellContext *ctx, char **result) {
    if (!ctx || !result) return false;
    *result = NULL;
    LPCH env = GetEnvironmentStringsA();
    if (!env) return false;
    size_t capacity = 4096;
    char *block = malloc(capacity);
    if (!block) {
        FreeEnvironmentStringsA(env);
        return false;
    }
    size_t used = 0;
    for (LPCH item = env; *item; item += strlen(item) + 1) {
        size_t itemLength = strlen(item);
        if (_strnicmp(item, "XSH_POSIX_CHILD_ENV=", 20) == 0 ||
            _strnicmp(item, "XSH_TERMINAL_MODE=", 18) == 0)
            continue;
        const char *equals = strchr(item, '=');
        if (equals && equals > item) {
            char name[256];
            size_t nameLength = (size_t)(equals - item);
            if (nameLength < sizeof(name)) {
                memcpy(name, item, nameLength);
                name[nameLength] = '\0';
                if (isOverriddenInChildEnv(ctx, name)) continue;
            }
        }
        if (!appendEnvironmentEntry(&block, &capacity, &used,
                                    item, itemLength)) {
            FreeEnvironmentStringsA(env);
            free(block);
            return false;
        }
    }
    FreeEnvironmentStringsA(env);

    for (int i = 0; i < ctx->posixVarCount; i++) {
        const PosixVar *variable = &ctx->posixVars[i];
        if (!variable->exported || !variable->value) continue;
        const char *childValue = variable->value;
        char nativePath[MAX_ENV_VALUE];
        if (ctx->posixChildEnvironmentMode == POSIX_CHILD_ENV_WINDOWS &&
            _stricmp(variable->name, "PATH") == 0) {
            if (!xshConvertPosixPathList(ctx, variable->value, nativePath,
                                         sizeof(nativePath))) {
                fprintf(stderr, "xsh: unable to convert PATH for Windows child environment\n");
                free(block);
                return false;
            }
            childValue = nativePath;
        }
        char entry[MAX_ENV_VALUE + 512];
        size_t nameLength = strlen(variable->name);
        size_t valueLength = strlen(childValue);
        if (nameLength + valueLength + 1 >= sizeof(entry)) {
            free(block);
            return false;
        }
        memcpy(entry, variable->name, nameLength);
        entry[nameLength] = '=';
        memcpy(entry + nameLength + 1, childValue, valueLength);
        if (!appendEnvironmentEntry(&block, &capacity, &used, entry,
                                    nameLength + valueLength + 1)) {
            free(block);
            return false;
        }
        if (_strnicmp(variable->name, "XSH_", 4) != 0) {
            char encoded[512];
            char privateEntry[MAX_ENV_VALUE + 512];
            encodeCaseKey(variable->name, encoded, sizeof(encoded));
            size_t encodedLength = strlen(encoded);
            size_t privateLength = 9 + encodedLength + 1 +
                                   strlen(variable->value);
            if (privateLength >= sizeof(privateEntry)) {
                free(block);
                return false;
            }
            memcpy(privateEntry, "XSH_PVAR_", 9);
            memcpy(privateEntry + 9, encoded, encodedLength);
            privateEntry[9 + encodedLength] = '=';
            memcpy(privateEntry + 10 + encodedLength, variable->value,
                   strlen(variable->value));
            if (!appendEnvironmentEntry(&block, &capacity, &used,
                                        privateEntry, privateLength)) {
                free(block);
                return false;
            }
        }
    }

    const char *childEnvironment =
        ctx->posixChildEnvironmentMode == POSIX_CHILD_ENV_WINDOWS
            ? "XSH_POSIX_CHILD_ENV=windows"
            : "XSH_POSIX_CHILD_ENV=preserve";
    const char *terminalMode = ctx->terminalMode == XSH_TERMINAL_ANSI
        ? "XSH_TERMINAL_MODE=ansi"
        : ctx->terminalMode == XSH_TERMINAL_WINDOWS
            ? "XSH_TERMINAL_MODE=windows"
            : "XSH_TERMINAL_MODE=auto";
    if (!appendEnvironmentEntry(&block, &capacity, &used,
                                childEnvironment, strlen(childEnvironment)) ||
        !appendEnvironmentEntry(&block, &capacity, &used,
                                terminalMode, strlen(terminalMode))) {
        free(block);
        return false;
    }
    block[used] = '\0';
    *result = block;
    return true;
}

bool getEnvironmentValue(const char *name, char *value, size_t valueSize) {
    const char *member = strchr(name, '.');
    if (member) {
        char compoundName[256];
        size_t length = (size_t)(member - name);
        if (length >= sizeof(compoundName)) return false;
        memcpy(compoundName, name, length);
        compoundName[length] = '\0';
        char storage[512];
        snprintf(storage, sizeof(storage), "XSH_COMPOUND_%s_%s",
                 compoundName, member + 1);
        return GetEnvironmentVariableA(storage, value, (DWORD)valueSize) != 0;
    }
    char attributeName[256];
    snprintf(attributeName, sizeof(attributeName), "XSH_ATTR_%s", name);
    char attributes[64] = "";
    DWORD attributeLength = GetEnvironmentVariableA(attributeName, attributes, sizeof(attributes));
    if (attributeLength > 0 && strchr(attributes, 'n')) {
        char reference[256] = "";
        DWORD referenceLength = GetEnvironmentVariableA(name, reference, sizeof(reference));
        if (referenceLength > 0 && _stricmp(reference, name) != 0) {
            return GetEnvironmentVariableA(reference, value, (DWORD)valueSize) != 0;
        }
    }
    if (g_ConsoleShell && g_ConsoleShell->mode == SHELL_MODE_POSIX &&
        strncmp(name, "XSH_", 4) != 0) {
        PosixVar *var = findPosixVar(g_ConsoleShell, name);
        if (var) {
            if (!var->value) {
                value[0] = '\0';
                return false;
            }
            snprintf(value, valueSize, "%s", var->value);
            return true;
        }
    }
    DWORD copied = GetEnvironmentVariableA(name, value, (DWORD)valueSize);
    if (copied == 0 && GetLastError() == ERROR_ENVVAR_NOT_FOUND) {
        char emptyMarker[256];
        snprintf(emptyMarker, sizeof(emptyMarker), "XSH_EMPTY_%s", name);
        char markerValue[8] = "";
        if (GetEnvironmentVariableA(emptyMarker, markerValue,
                                    sizeof(markerValue)) != 0) {
            value[0] = '\0';
            return true;
        }
        value[0] = '\0';
        return false;
    }

    return copied < valueSize;
}

bool setPosixScalar(const char *name, const char *value) {
    const char *member = strchr(name, '.');
    if (member) {
        char compoundName[256], storage[512];
        size_t length = (size_t)(member - name);
        size_t memberLength = strlen(member + 1);
        if (length == 0 || length >= sizeof(compoundName) ||
            memberLength == 0 ||
            14 + length + memberLength >= sizeof(storage)) return false;
        memcpy(compoundName, name, length);
        compoundName[length] = '\0';
        snprintf(storage, sizeof(storage), "XSH_COMPOUND_%s_%s",
                 compoundName, member + 1);
        return SetEnvironmentVariableA(storage, value) != 0;
    }
    if (!name || !*name || strchr(name, '=') || strlen(name) > 200) return false;
    char attributeName[256], attributes[128] = "";
    snprintf(attributeName, sizeof(attributeName), "XSH_ATTR_%s", name);
    getEnvironmentValue(attributeName, attributes, sizeof(attributes));
    if (strchr(attributes, 'r')) return false;
    char transformed[MAX_ENV_VALUE];
    snprintf(transformed, sizeof(transformed), "%s", value);
    if (strchr(attributes, 'i') || strchr(attributes, 'E') || strchr(attributes, 'F')) {
        bool valid = false;
        double numeric = floatingArithmeticValue(transformed, &valid);
        if (!valid) return false;
        formatArithmeticResult(transformed, sizeof(transformed), numeric);
    }
    if (strchr(attributes, 'l')) _strlwr_s(transformed, sizeof(transformed));
    if (strchr(attributes, 'u')) _strupr_s(transformed, sizeof(transformed));
    if (strchr(attributes, 't')) fprintf(stderr, "+ %s=%s\n", name, transformed);
    char disciplineName[512], discipline[512] = "";
    snprintf(disciplineName, sizeof(disciplineName), "XSH_DISCIPLINE_%s_set", name);
    if (getEnvironmentValue(disciplineName, discipline, sizeof(discipline)) &&
        discipline[0]) {
        ShellFunction *callback = findFunction(g_ConsoleShell, discipline);
        if (callback && g_ConsoleShell) {
            char *arguments[] = {(char *)discipline, (char *)name, transformed, NULL};
            int result = executeFunction(g_ConsoleShell, callback, 3, arguments);
            if (result != 0) return false;
        }
    }
    if (strchr(attributes, 'n')) {
        char reference[MAX_PATH] = "";
        if (GetEnvironmentVariableA(name, reference, sizeof(reference)) > 0)
            return SetEnvironmentVariableA(reference, transformed) != 0;
    }
    if (g_ConsoleShell && g_ConsoleShell->mode == SHELL_MODE_POSIX &&
        strncmp(name, "XSH_", 4) != 0) {
        setPosixVar(g_ConsoleShell, name, transformed, -1);
        char emptyMarker[256];
        snprintf(emptyMarker, sizeof(emptyMarker), "XSH_EMPTY_%s", name);
        if (!transformed[0]) SetEnvironmentVariableA(emptyMarker, "1");
        else SetEnvironmentVariableA(emptyMarker, NULL);
        return true;
    }
    char emptyMarker[256];
    snprintf(emptyMarker, sizeof(emptyMarker), "XSH_EMPTY_%s", name);
    if (!transformed[0]) {
        if (!SetEnvironmentVariableA(emptyMarker, "1")) return false;
        return SetEnvironmentVariableA(name, NULL) != 0;
    }
    SetEnvironmentVariableA(emptyMarker, NULL);
    return SetEnvironmentVariableA(name, transformed) != 0;
}

bool expandVariableName(ShellContext *ctx, const char *name, char *out, size_t outSize) {
    char expression[MAX_ENV_VALUE];
    snprintf(expression, sizeof(expression), "%s", name);
    char *colon = strchr(expression, ':');
    char variable[MAX_PATH] = {0};
    if (colon) *colon++ = '\0';
    else colon = NULL;
    snprintf(variable, sizeof(variable), "%s", expression);

    char value[MAX_ENV_VALUE] = {0};
    bool exists = false;
    if (_stricmp(variable, "ERRORLEVEL") == 0 && ctx) {
        snprintf(out, outSize, "%d", ctx->lastExitCode);
        return true;
    }
    if (_stricmp(variable, "CMDEXTVERSION") == 0) {
        snprintf(out, outSize, "2");
        return true;
    }
    if (_stricmp(variable, "CD") == 0 && ctx) {
        snprintf(out, outSize, "%s", ctx->currentDirectory);
        return true;
    }
    if (_stricmp(variable, "RANDOM") == 0) {
        snprintf(out, outSize, "%d", rand() % 32768);
        return true;
    }
    if (_stricmp(variable, "DATE") == 0 || _stricmp(variable, "TIME") == 0) {
        SYSTEMTIME now;
        GetLocalTime(&now);
        if (_stricmp(variable, "DATE") == 0)
            snprintf(out, outSize, "%02u/%02u/%04u", now.wMonth, now.wDay, now.wYear);
        else
            snprintf(out, outSize, "%02u:%02u:%02u.%02u", now.wHour, now.wMinute,
                     now.wSecond, now.wMilliseconds / 10);
        return true;
    }
    if (ctx && ctx->batch && variable[0] == '~' && variable[1]) {
        bool pathSearch = variable[1] == '$';
        const char *modifierStart = variable + 1;
        const char *indexStart = variable + 1;
        if (pathSearch) {
            const char *pathColon = strchr(name + 2, ':');
            if (!pathColon || !isdigit((unsigned char)pathColon[1])) {
                snprintf(out, outSize, "");
                return true;
            }
            size_t pathNameLength = (size_t)(pathColon - (name + 2));
            char pathName[MAX_PATH] = "";
            if (pathNameLength >= sizeof(pathName)) return false;
            memcpy(pathName, name + 2, pathNameLength);
            char targetPath[MAX_ENV_VALUE] = "";
            getEnvironmentValue(pathName, targetPath, sizeof(targetPath));
            indexStart = pathColon + 1;
            int index = *indexStart - '0';
            const char *parameter = index >= 0 && index < 10
                ? ctx->batch->parameters[index] : NULL;
            if (parameter && *parameter) {
                char *context = NULL, *directories = _strdup(targetPath);
                for (char *directory = strtok_s(directories, ";", &context); directory;
                     directory = strtok_s(NULL, ";", &context)) {
                    char candidate[MAX_PATH], quotedDirectory[MAX_PATH];
                    snprintf(quotedDirectory, sizeof(quotedDirectory), "%s",
                             stripQuotes(directory));
                    makePath(candidate, sizeof(candidate), quotedDirectory, parameter);
                    if (GetFileAttributesA(candidate) != INVALID_FILE_ATTRIBUTES) {
                        GetFullPathNameA(candidate, (DWORD)outSize, out, NULL);
                        free(directories);
                        return true;
                    }
                }
                free(directories);
            }
            out[0] = '\0';
            return true;
        }
        while (*indexStart && !isdigit((unsigned char)*indexStart)) indexStart++;
        int index = *indexStart ? atoi(indexStart) : 0;
        const char *parameter = index >= 0 && index < 10
            ? ctx->batch->parameters[index] : NULL;
        if (!parameter) parameter = "";
        char expanded[MAX_PATH] = "";
        if (index == 0 && ctx->batch->path[0])
            GetFullPathNameA(ctx->batch->path, sizeof(expanded), expanded, NULL);
        else GetFullPathNameA(parameter, sizeof(expanded), expanded, NULL);
        const char *source = expanded;
        char drive[MAX_PATH] = "", directory[MAX_PATH] = "";
        char filename[MAX_PATH] = "", extension[MAX_PATH] = "";
        _splitpath_s(source, drive, sizeof(drive), directory, sizeof(directory),
                     filename, sizeof(filename), extension, sizeof(extension));
        if (!variable[2]) {
            snprintf(out, outSize, "%s", parameter);
            return true;
        }
        out[0] = '\0';
        for (const char *modifier = modifierStart;
             modifier < indexStart; modifier++) {
            const char *piece = NULL;
            switch (tolower((unsigned char)*modifier)) {
                case 'f': piece = source; break;
                case 'd': piece = drive; break;
                case 'p': piece = directory; break;
                case 'n': piece = filename; break;
                case 'x': piece = extension; break;
                case 's': piece = parameter; break;
                case '$': piece = parameter; break;
                default: continue;
            }
            appendText(out, outSize, piece);
        }
        return true;
    }
    if (ctx && ctx->batch && isdigit((unsigned char)variable[0]) && variable[1] == '\0') {
        int index = variable[0] - '0';
        if (index <= 9 && ctx->batch->parameters[index]) {
            snprintf(value, sizeof(value), "%s", ctx->batch->parameters[index]);
            exists = true;
        } else if (index == 0 && ctx->batch->path[0]) {
            snprintf(value, sizeof(value), "%s", ctx->batch->path);
            exists = true;
        }
    } else if (ctx && ctx->batch && _stricmp(variable, "*") == 0) {
        snprintf(value, sizeof(value), "%s", ctx->batch->allParameters);
        exists = true;
    } else {
        exists = getEnvironmentValue(variable, value, sizeof(value));
    }

    if (!colon) {
        snprintf(out, outSize, "%s", exists ? value : "");
        return true;
    }

    if (colon[0] == '~') {
        char *positionEnd = NULL;
        long start = strtol(colon + 1, &positionEnd, 10);
        long length = LONG_MAX;
        if (*positionEnd == ',') {
            errno = 0;
            char *lengthEnd = NULL;
            length = strtol(positionEnd + 1, &lengthEnd, 10);
            if (errno) length = LONG_MAX;
        }
        size_t valueLength = strlen(value);
        size_t base = 0;
        if (start < 0) {
            long absolute = -start;
            base = absolute > (long)valueLength ? 0 : valueLength - (size_t)absolute;
        } else {
            base = start > (long)valueLength ? valueLength : (size_t)start;
        }
        size_t available = valueLength - base;
        size_t copyLength = length == LONG_MAX ? available : (size_t)(length < 0 ? 0 : length);
        if (copyLength > available) copyLength = available;
        if (copyLength >= outSize) copyLength = outSize - 1;
        memcpy(out, value + base, copyLength);
        out[copyLength] = '\0';
        return true;
    }

    char *equals = strchr(colon, '=');
    if (!equals) {
        snprintf(out, outSize, "%s", exists ? value : "");
        return true;
    }
    *equals++ = '\0';
    const char *needle = colon;
    const char *replacement = equals;
    out[0] = '\0';
    const char *cursor = value;
    while (*cursor) {
        if (_strnicmp(cursor, needle, strlen(needle)) == 0) {
            appendText(out, outSize, replacement);
            cursor += strlen(needle);
        } else {
            char one[2] = {*cursor++, '\0'};
            appendText(out, outSize, one);
        }
    }
    return true;
}


char *scopeEnvironmentCopy(void) {
    LPCH environment = GetEnvironmentStringsA();
    if (!environment) return NULL;
    size_t length = 0;
    while (environment[length] || environment[length + 1]) length++;
    length += 2;
    char *copy = malloc(length);
    memcpy(copy, environment, length);
    FreeEnvironmentStringsA(environment);
    return copy;
}

void restoreEnvironment(char *snapshot) {
    LPCH environment = GetEnvironmentStringsA();
    if (environment) {
        for (LPCH item = environment; *item; item += strlen(item) + 1) {
            if (item[0] == '=') continue;
            char *copy = _strdup(item);
            char *equals = strchr(copy, '=');
            if (equals) {
                *equals = '\0';
                SetEnvironmentVariableA(copy, NULL);
            }
            free(copy);
        }
        FreeEnvironmentStringsA(environment);
    }
    for (char *item = snapshot; item && *item; item += strlen(item) + 1) {
        if (item[0] == '=') continue;
        char *copy = _strdup(item);
        char *equals = strchr(copy, '=');
        if (equals) {
            *equals = '\0';
            SetEnvironmentVariableA(copy, equals + 1);
        }
        free(copy);
    }
}

#define XSH_SUBSHELL_MAGIC 0x53485358u /* 'XSHS' */
#define XSH_SUBSHELL_VERSION 1u

typedef struct SubshellBuffer {
    BYTE *data;
    size_t used;
    size_t capacity;
} SubshellBuffer;

static bool subshellBufferAppend(SubshellBuffer *buf, const void *src, size_t size) {
    if (buf->used + size > buf->capacity) {
        size_t next = buf->capacity ? buf->capacity * 2 : 4096;
        while (next < buf->used + size) next *= 2;
        BYTE *grown = realloc(buf->data, next);
        if (!grown) return false;
        buf->data = grown;
        buf->capacity = next;
    }
    if (size > 0) {
        memcpy(buf->data + buf->used, src, size);
        buf->used += size;
    }
    return true;
}

static bool subshellBufferAppendU32(SubshellBuffer *buf, DWORD value) {
    return subshellBufferAppend(buf, &value, sizeof(value));
}

static bool subshellBufferAppendString(SubshellBuffer *buf, const char *text) {
    DWORD len = text ? (DWORD)strlen(text) : 0;
    return subshellBufferAppendU32(buf, len) &&
           (len == 0 || subshellBufferAppend(buf, text, len));
}

static bool subshellReadU32(const BYTE **cursor, const BYTE *end, DWORD *out) {
    if ((size_t)(end - *cursor) < sizeof(DWORD)) return false;
    memcpy(out, *cursor, sizeof(DWORD));
    *cursor += sizeof(DWORD);
    return true;
}

static bool subshellReadString(const BYTE **cursor, const BYTE *end, char **out) {
    DWORD len = 0;
    if (!subshellReadU32(cursor, end, &len)) return false;
    if ((size_t)(end - *cursor) < len) return false;
    char *copy = malloc((size_t)len + 1);
    if (!copy) return false;
    if (len > 0) memcpy(copy, *cursor, len);
    copy[len] = '\0';
    *cursor += len;
    *out = copy;
    return true;
}

static bool subshellReadFixed(const BYTE **cursor, const BYTE *end,
                              char *out, size_t outSize) {
    char *tmp = NULL;
    if (!subshellReadString(cursor, end, &tmp)) return false;
    snprintf(out, outSize, "%s", tmp);
    free(tmp);
    return true;
}

HANDLE xshCreateSubshellSnapshot(const ShellContext *ctx) {
    if (!ctx) return NULL;
    SubshellBuffer buf = {0};
    DWORD rootPid = ctx->rootPid ? ctx->rootPid : GetCurrentProcessId();
    bool ok = subshellBufferAppendU32(&buf, XSH_SUBSHELL_MAGIC) &&
              subshellBufferAppendU32(&buf, XSH_SUBSHELL_VERSION) &&
              subshellBufferAppendU32(&buf, rootPid) &&
              subshellBufferAppendU32(&buf, (DWORD)ctx->lastExitCode) &&
              subshellBufferAppendU32(&buf, ctx->subshellDepth + 1) &&
              subshellBufferAppendU32(&buf, ctx->posixNoGlob ? 1u : 0u) &&
              subshellBufferAppendU32(&buf, (DWORD)ctx->posixChildEnvironmentMode) &&
              subshellBufferAppendU32(&buf, (DWORD)ctx->terminalMode) &&
              subshellBufferAppendString(&buf, ctx->currentDirectory);
    if (ok) {
        DWORD fdMask = 0;
        for (int fd = 0; fd < 10; fd++) {
            if (ctx->fdOpen[fd]) fdMask |= (1u << fd);
        }
        ok = subshellBufferAppendU32(&buf, fdMask);
    }
    if (ok) {
        ok = subshellBufferAppendU32(&buf, (DWORD)ctx->posixVarCount);
        for (int i = 0; ok && i < ctx->posixVarCount; i++) {
            ok = subshellBufferAppendString(&buf, ctx->posixVars[i].name) &&
                 subshellBufferAppendString(&buf, ctx->posixVars[i].value) &&
                 subshellBufferAppendU32(&buf, ctx->posixVars[i].exported ? 1u : 0u);
        }
    }
    if (ok) {
        ok = subshellBufferAppendU32(&buf, (DWORD)ctx->functionCount);
        for (int i = 0; ok && i < ctx->functionCount; i++) {
            ok = subshellBufferAppendString(&buf, ctx->functions[i].name) &&
                 subshellBufferAppendString(&buf, ctx->functions[i].body) &&
                 subshellBufferAppendU32(&buf, ctx->functions[i].exported ? 1u : 0u) &&
                 subshellBufferAppendU32(&buf, ctx->functions[i].autoload ? 1u : 0u);
        }
    }
    if (ok) {
        DWORD trapCount = 0;
        for (int i = 0; i < 32; i++) {
            if (ctx->trapCommands[i][0]) trapCount++;
        }
        ok = subshellBufferAppendU32(&buf, trapCount);
        for (int i = 0; ok && i < 32; i++) {
            if (!ctx->trapCommands[i][0]) continue;
            ok = subshellBufferAppendU32(&buf, (DWORD)i) &&
                 subshellBufferAppendString(&buf, ctx->trapCommands[i]);
        }
    }
    if (ok) {
        ok = subshellBufferAppendU32(&buf, (DWORD)ctx->mountCount);
        for (int i = 0; ok && i < ctx->mountCount; i++) {
            ok = subshellBufferAppendString(&buf, ctx->mounts[i].logical) &&
                 subshellBufferAppendString(&buf, ctx->mounts[i].native);
        }
    }
    if (ok) {
        DWORD argCount = (ctx->batch && ctx->batch->argumentCount > 0)
            ? (DWORD)ctx->batch->argumentCount : 0u;
        ok = subshellBufferAppendU32(&buf, argCount);
        for (DWORD i = 0; ok && i < argCount; i++) {
            ok = subshellBufferAppendString(&buf, ctx->batch->arguments[i]);
        }
    }
    if (!ok || buf.used == 0 || buf.used > (64u * 1024u * 1024u)) {
        free(buf.data);
        return NULL;
    }

    SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, TRUE};
    HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE,
                                        0, (DWORD)(sizeof(DWORD) + buf.used), NULL);
    if (!mapping) {
        free(buf.data);
        return NULL;
    }
    BYTE *view = (BYTE *)MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0,
                                       sizeof(DWORD) + buf.used);
    if (!view) {
        CloseHandle(mapping);
        free(buf.data);
        return NULL;
    }
    DWORD payloadSize = (DWORD)buf.used;
    memcpy(view, &payloadSize, sizeof(DWORD));
    memcpy(view + sizeof(DWORD), buf.data, buf.used);
    UnmapViewOfFile(view);
    free(buf.data);
    return mapping;
}

bool xshLoadSubshellSnapshot(ShellContext *ctx, HANDLE mappingHandle) {
    if (!ctx || !mappingHandle) return false;
    BYTE *view = (BYTE *)MapViewOfFile(mappingHandle, FILE_MAP_READ, 0, 0, 0);
    if (!view) {
        CloseHandle(mappingHandle);
        return false;
    }
    DWORD payloadSize = 0;
    memcpy(&payloadSize, view, sizeof(DWORD));
    const BYTE *cursor = view + sizeof(DWORD);
    const BYTE *end = cursor + payloadSize;

    DWORD magic = 0, version = 0, rootPid = 0, lastExit = 0, depth = 0;
    DWORD noGlob = 0, childEnvMode = 0, termMode = 0, fdMask = 0;
    bool ok = subshellReadU32(&cursor, end, &magic) &&
              magic == XSH_SUBSHELL_MAGIC &&
              subshellReadU32(&cursor, end, &version) &&
              version == XSH_SUBSHELL_VERSION &&
              subshellReadU32(&cursor, end, &rootPid) &&
              subshellReadU32(&cursor, end, &lastExit) &&
              subshellReadU32(&cursor, end, &depth) &&
              subshellReadU32(&cursor, end, &noGlob) &&
              subshellReadU32(&cursor, end, &childEnvMode) &&
              subshellReadU32(&cursor, end, &termMode) &&
              subshellReadFixed(&cursor, end, ctx->currentDirectory,
                                sizeof(ctx->currentDirectory)) &&
              subshellReadU32(&cursor, end, &fdMask);
    if (ok) {
        ctx->rootPid = rootPid ? rootPid : GetCurrentProcessId();
        ctx->lastExitCode = (int)lastExit;
        ctx->subshellDepth = depth;
        ctx->posixNoGlob = noGlob != 0;
        ctx->posixChildEnvironmentMode = (PosixChildEnvironmentMode)childEnvMode;
        ctx->terminalMode = (XshTerminalMode)termMode;
        for (int fd = 0; fd < 10; fd++) {
            ctx->fdOpen[fd] = (fdMask & (1u << fd)) != 0;
        }
        if (ctx->currentDirectory[0]) {
            WCHAR wideDir[MAX_PATH * 2];
            if (xshUtf8ToWide(ctx->currentDirectory, wideDir,
                              (int)(sizeof(wideDir) / sizeof(wideDir[0])))) {
                SetCurrentDirectoryW(wideDir);
            }
        }
    }

    DWORD varCount = 0;
    if (ok) ok = subshellReadU32(&cursor, end, &varCount);
    for (DWORD i = 0; ok && i < varCount; i++) {
        char *name = NULL, *value = NULL;
        DWORD exported = 0;
        ok = subshellReadString(&cursor, end, &name) &&
             subshellReadString(&cursor, end, &value) &&
             subshellReadU32(&cursor, end, &exported);
        if (ok && name && name[0]) {
            setPosixVar(ctx, name, value, exported ? 1 : 0);
        }
        free(name);
        free(value);
    }

    DWORD funcCount = 0;
    if (ok) ok = subshellReadU32(&cursor, end, &funcCount);
    for (DWORD i = 0; ok && i < funcCount; i++) {
        char name[128] = "";
        char *body = NULL;
        DWORD exported = 0, autoload = 0;
        ok = subshellReadFixed(&cursor, end, name, sizeof(name)) &&
             subshellReadString(&cursor, end, &body) &&
             subshellReadU32(&cursor, end, &exported) &&
             subshellReadU32(&cursor, end, &autoload);
        if (ok && name[0] && body) {
            installFunction(ctx, name, body, exported != 0);
            if (ctx->functionCount > 0 &&
                strcmp(ctx->functions[ctx->functionCount - 1].name, name) == 0) {
                ctx->functions[ctx->functionCount - 1].autoload = autoload != 0;
            }
        }
        free(body);
    }

    DWORD trapCount = 0;
    if (ok) ok = subshellReadU32(&cursor, end, &trapCount);
    for (DWORD i = 0; ok && i < trapCount; i++) {
        DWORD idx = 0;
        char trapText[MAX_INPUT_BUFFER] = "";
        ok = subshellReadU32(&cursor, end, &idx) &&
             subshellReadFixed(&cursor, end, trapText, sizeof(trapText));
        if (ok && idx < 32) {
            snprintf(ctx->trapCommands[idx], sizeof(ctx->trapCommands[idx]),
                     "%s", trapText);
        }
    }

    DWORD mountCount = 0;
    if (ok) ok = subshellReadU32(&cursor, end, &mountCount);
    if (ok && mountCount <= MAX_POSIX_MOUNTS) {
        ctx->mountCount = (int)mountCount;
        for (DWORD i = 0; ok && i < mountCount; i++) {
            ok = subshellReadFixed(&cursor, end, ctx->mounts[i].logical,
                                   sizeof(ctx->mounts[i].logical)) &&
                 subshellReadFixed(&cursor, end, ctx->mounts[i].native,
                                   sizeof(ctx->mounts[i].native));
        }
    }

    DWORD argCount = 0;
    if (ok) ok = subshellReadU32(&cursor, end, &argCount);
    if (ok && argCount > 0 && argCount <= MAX_ARGS) {
        BatchContext *batch = calloc(1, sizeof(BatchContext));
        char **args = calloc(argCount, sizeof(char *));
        if (batch && args) {
            batch->arguments = args;
            batch->argumentCount = (int)argCount;
            batch->allParameters = calloc(1, MAX_INPUT_BUFFER);
            for (DWORD i = 0; ok && i < argCount; i++) {
                ok = subshellReadString(&cursor, end, &args[i]);
                if (ok && i < 10) batch->parameters[i] = _strdup(args[i]);
                if (ok && i > 0 && batch->allParameters) {
                    if (batch->allParameters[0])
                        appendText(batch->allParameters, MAX_INPUT_BUFFER, " ");
                    appendText(batch->allParameters, MAX_INPUT_BUFFER, args[i]);
                }
            }
            if (ok && args[0]) {
                snprintf(batch->path, sizeof(batch->path), "%s", args[0]);
                ctx->batch = batch;
            }
        }
    }

    UnmapViewOfFile(view);
    CloseHandle(mappingHandle);
    return ok;
}

