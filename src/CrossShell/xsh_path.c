#include "xsh_internal.h"
#include <ctype.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool resolveExistingFullPathUtf8(const char *candidate, char *resolved,
                                        size_t resolvedSize) {
    WCHAR wideCandidate[MAX_PATH * 2];
    WCHAR wideResolved[MAX_PATH * 2];
    if (!xshUtf8ToWide(candidate, wideCandidate,
                       (int)(sizeof(wideCandidate) / sizeof(wideCandidate[0]))))
        return false;
    DWORD attributes = GetFileAttributesW(wideCandidate);
    if (attributes == INVALID_FILE_ATTRIBUTES ||
        (attributes & FILE_ATTRIBUTE_DIRECTORY))
        return false;
    if (GetFullPathNameW(wideCandidate,
                         (DWORD)(sizeof(wideResolved) / sizeof(wideResolved[0])),
                         wideResolved, NULL) == 0)
        return false;
    return xshWideToUtf8(wideResolved, resolved, (int)resolvedSize);
}

bool resolveCmdExecutable(const char *command, char *resolved, size_t size) {
    resolved[0] = '\0';
    if (!command || !*command) return false;

    static const char defaultPathExt[] = ".COM;.EXE;.BAT;.CMD";
    const char *lastSlash = strrchr(command, '\\');
    const char *lastForwardSlash = strrchr(command, '/');
    if (lastForwardSlash && (!lastSlash || lastForwardSlash > lastSlash))
        lastSlash = lastForwardSlash;
    bool explicitPath = lastSlash != NULL ||
                        (command[0] && command[1] == ':');
    const char *extension = PathFindExtensionA(command);
    bool hasExtension = extension && *extension;
    if (explicitPath) {
        return resolveExistingFullPathUtf8(command, resolved, size);
    }

    char pathExt[MAX_ENV_VALUE] = "";
    if (!getEnvironmentValue("PATHEXT", pathExt, sizeof(pathExt)) || !pathExt[0])
        snprintf(pathExt, sizeof(pathExt), "%s", defaultPathExt);
    char pathValue[MAX_ENV_VALUE] = "";
    getEnvironmentValue("PATH", pathValue, sizeof(pathValue));
    char directories[MAX_ENV_VALUE];
    snprintf(directories, sizeof(directories), ".;%s", pathValue);
    char *directoryContext = NULL;
    for (char *directory = strtok_s(directories, ";", &directoryContext);
         directory; directory = strtok_s(NULL, ";", &directoryContext)) {
        char extensions[MAX_ENV_VALUE] = "";
        if (hasExtension)
            snprintf(extensions, sizeof(extensions), "%s", "");
        else
            snprintf(extensions, sizeof(extensions), "%s", pathExt);
        char *extensionContext = NULL;
        char *extensionInput = extensions;
        for (;;) {
            const char *suffix = hasExtension
                ? "" : strtok_s(extensionInput, ";", &extensionContext);
            extensionInput = NULL;
            if (!hasExtension && !suffix) break;
            char candidate[MAX_PATH] = "";
            makePath(candidate, sizeof(candidate), stripQuotes(directory), command);
            if (!hasExtension && !strcat_s(candidate, sizeof(candidate), suffix)) {
                /* Keep extension traversal deterministic. */
            } else if (!*candidate) {
                break;
            }
            if (resolveExistingFullPathUtf8(candidate, resolved, size)) {
                return true;
            }
            if (hasExtension) break;
        }
    }
    return false;
}


bool resolvePosixExecutable(const ShellContext *ctx, const char *command,
                                   char *resolved, size_t resolvedSize) {
    resolved[0] = '\0';
    if (strchr(command, '\\') || strchr(command, '/')) {
        char windowsPath[MAX_PATH] = "";
        if (!toWindowsPath(ctx, command, windowsPath, sizeof(windowsPath))) return false;
        return resolveExistingFullPathUtf8(windowsPath, resolved, resolvedSize);
    }

    char pathValue[MAX_ENV_VALUE] = "";
    if (!getEnvironmentValue("PATH", pathValue, sizeof(pathValue))) return false;
    char normalizedPath[MAX_ENV_VALUE] = "";
    snprintf(normalizedPath, sizeof(normalizedPath), "%s", pathValue);
    for (char *cursor = normalizedPath; *cursor; cursor++) {
        if (*cursor != ':') continue;
        char *element = cursor;
        while (element > normalizedPath && element[-1] != ';') element--;
        bool driveColon = cursor == element + 1 &&
                          isalpha((unsigned char)*element) &&
                          (cursor[1] == '\\' || cursor[1] == '/');
        if (!driveColon) *cursor = ';';
    }
    const char *cursor = normalizedPath;
    while (cursor) {
        const char *separator = strchr(cursor, ';');
        size_t directoryLength = separator
            ? (size_t)(separator - cursor) : strlen(cursor);
        char directory[MAX_ENV_VALUE] = ".";
        if (directoryLength >= sizeof(directory)) return false;
        if (directoryLength) {
            memcpy(directory, cursor, directoryLength);
            directory[directoryLength] = '\0';
        }
        char *trimmedDirectory = trim(directory);
        if (!*trimmedDirectory || strcmp(trimmedDirectory, ".") == 0) {
            cursor = separator ? separator + 1 : NULL;
            continue;
        }
        char windowsDirectory[MAX_PATH] = "";
        if (strchr(trimmedDirectory, '/') && !toWindowsPath(
                ctx, trimmedDirectory, windowsDirectory, sizeof(windowsDirectory))) {
            cursor = separator ? separator + 1 : NULL;
            continue;
        } else if (!strchr(trimmedDirectory, '/'))
            snprintf(windowsDirectory, sizeof(windowsDirectory), "%s",
                     trimmedDirectory);
        char expandedDirectory[MAX_PATH] = "";
        ExpandEnvironmentStringsA(windowsDirectory, expandedDirectory,
                                  sizeof(expandedDirectory));
        snprintf(windowsDirectory, sizeof(windowsDirectory), "%s",
                 expandedDirectory[0] ? expandedDirectory : windowsDirectory);
        char candidate[MAX_PATH] = "";
        makePath(candidate, sizeof(candidate), windowsDirectory, command);
        if (resolveExistingFullPathUtf8(candidate, resolved, resolvedSize))
            return true;
        char pathExtValue[MAX_ENV_VALUE] = "";
        if (!getEnvironmentValue("PATHEXT", pathExtValue, sizeof(pathExtValue)) ||
            !pathExtValue[0])
            snprintf(pathExtValue, sizeof(pathExtValue), ".EXE;.COM;.BAT;.CMD");
        char *extensionContext = NULL;
        for (char *extension = strtok_s(pathExtValue, ";", &extensionContext);
             extension; extension = strtok_s(NULL, ";", &extensionContext)) {
            char extended[MAX_PATH];
            snprintf(extended, sizeof(extended), "%s%s", candidate, extension);
            if (resolveExistingFullPathUtf8(extended, resolved, resolvedSize))
                return true;
        }
        cursor = separator ? separator + 1 : NULL;
    }
    return false;
}


bool getWildcardParts(const char *pattern, char *directory, size_t directorySize,
                             char *mask, size_t maskSize) {
    snprintf(directory, directorySize, "%s", pattern);
    char *slash = strrchr(directory, '\\');
    char *forward = strrchr(directory, '/');
    char *separator = slash > forward ? slash : forward;
    if (!separator) {
        snprintf(directory, directorySize, ".");
        snprintf(mask, maskSize, "%s", pattern);
        return true;
    }
    snprintf(mask, maskSize, "%s", separator + 1);
    *separator = '\0';
    if (directory[0] == '\0') snprintf(directory, directorySize, "\\");
    return true;
}

bool makePath(char *out, size_t outSize, const char *directory, const char *file) {
    size_t length = strlen(directory);
    bool slash = length > 0 && (directory[length - 1] == '\\' || directory[length - 1] == '/');
    int written = snprintf(out, outSize, "%s%s%s", directory, slash ? "" : "\\", file);
    return written >= 0 && (size_t)written < outSize;
}

void normalizeNativePath(char *path) {
    if (_strnicmp(path, "\\\\?\\", 4) == 0)
        memmove(path, path + 4, strlen(path + 4) + 1);
    else if (_strnicmp(path, "\\??\\", 4) == 0)
        memmove(path, path + 4, strlen(path + 4) + 1);
    for (char *cursor = path; *cursor; cursor++)
        if (*cursor == '/') *cursor = '\\';
    size_t length = strlen(path);
    while (length > 3 && path[length - 1] == '\\') path[--length] = '\0';
}

bool canonicalPath(const char *path, char *out, size_t outSize) {
    char full[MAX_PATH] = "";
    if (!GetFullPathNameA(path, sizeof(full), full, NULL)) return false;
    normalizeNativePath(full);
    if (strlen(full) >= outSize) return false;
    snprintf(out, outSize, "%s", full);
    return true;
}

bool handlePath(HANDLE handle, char *out, size_t outSize) {
    char path[MAX_PATH] = "";
    DWORD length = GetFinalPathNameByHandleA(handle, path, sizeof(path),
                                            FILE_NAME_NORMALIZED);
    if (!length || length >= sizeof(path)) return false;
    normalizeNativePath(path);
    if (strlen(path) >= outSize) return false;
    snprintf(out, outSize, "%s", path);
    return true;
}

bool pathInsideRoot(const char *path, const char *root) {
    size_t rootLength = strlen(root);
    if (_strnicmp(path, root, rootLength) != 0) return false;
    if (rootLength && root[rootLength - 1] == '\\') return true;
    return path[rootLength] == '\0' || path[rootLength] == '\\';
}

bool pathHasReparseComponent(const char *path) {
    char full[MAX_PATH] = "";
    if (!canonicalPath(path, full, sizeof(full))) return true;
    char *cursor = full + (full[1] == ':' ? 3 : 0);
    for (;;) {
        cursor = strchr(cursor, '\\');
        if (!cursor) {
            DWORD attributes = GetFileAttributesA(full);
            return attributes != INVALID_FILE_ATTRIBUTES &&
                   (attributes & FILE_ATTRIBUTE_REPARSE_POINT);
        }
        *cursor = '\0';
        DWORD attributes = GetFileAttributesA(full);
        *cursor = '\\';
        if (attributes != INVALID_FILE_ATTRIBUTES &&
            (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) return true;
        cursor++;
    }
}

bool secureDeletePath(const char *path, const char *root, bool force) {
    DWORD attributes = GetFileAttributesA(path);
    if (attributes == INVALID_FILE_ATTRIBUTES) return false;
    HANDLE object = CreateFileA(path, DELETE | (force ? FILE_WRITE_ATTRIBUTES : 0),
                                FILE_SHARE_READ | FILE_SHARE_WRITE,
                                NULL, OPEN_EXISTING,
                                FILE_FLAG_OPEN_REPARSE_POINT |
                                ((attributes & FILE_ATTRIBUTE_DIRECTORY)
                                     ? FILE_FLAG_BACKUP_SEMANTICS : 0),
                                NULL);
    if (object == INVALID_HANDLE_VALUE) return false;
    char actual[MAX_PATH] = "", rootPath[MAX_PATH] = "";
    bool valid = handlePath(object, actual, sizeof(actual)) &&
                 canonicalPath(root, rootPath, sizeof(rootPath)) &&
                 pathInsideRoot(actual, rootPath);
    BY_HANDLE_FILE_INFORMATION information = {0};
    if (valid && !GetFileInformationByHandle(object, &information)) valid = false;
    if (valid && force) {
        FILE_BASIC_INFO basic = {0};
        ULARGE_INTEGER creation = {.LowPart = information.ftCreationTime.dwLowDateTime,
                                  .HighPart = information.ftCreationTime.dwHighDateTime};
        ULARGE_INTEGER access = {.LowPart = information.ftLastAccessTime.dwLowDateTime,
                                .HighPart = information.ftLastAccessTime.dwHighDateTime};
        ULARGE_INTEGER write = {.LowPart = information.ftLastWriteTime.dwLowDateTime,
                               .HighPart = information.ftLastWriteTime.dwHighDateTime};
        basic.CreationTime.QuadPart = (LONGLONG)creation.QuadPart;
        basic.LastAccessTime.QuadPart = (LONGLONG)access.QuadPart;
        basic.LastWriteTime.QuadPart = (LONGLONG)write.QuadPart;
        basic.FileAttributes = information.dwFileAttributes & ~FILE_ATTRIBUTE_READONLY;
        if (!SetFileInformationByHandle(object, FileBasicInfo,
                                        &basic, sizeof(basic))) valid = false;
    }
    FILE_DISPOSITION_INFO disposition = {TRUE};
    if (valid)
        valid = SetFileInformationByHandle(object, FileDispositionInfo,
                                           &disposition, sizeof(disposition)) != 0;
    CloseHandle(object);
    return valid;
}

bool isDotEntry(const char *name) {
    return strcmp(name, ".") == 0 || strcmp(name, "..") == 0;
}

int enumerateWildcard(const char *pattern, int (*callback)(const WIN32_FIND_DATAA *, const char *, void *),
                             void *data) {
    char directory[MAX_PATH];
    char mask[MAX_PATH];
    getWildcardParts(pattern, directory, sizeof(directory), mask, sizeof(mask));
    char search[MAX_PATH];
    makePath(search, sizeof(search), directory, mask[0] ? mask : "*");
    WIN32_FIND_DATAA item;
    HANDLE find = FindFirstFileA(search, &item);
    if (find == INVALID_HANDLE_VALUE) return 0;
    int count = 0;
    do {
        char full[MAX_PATH];
        if (makePath(full, sizeof(full), directory, item.cFileName)) {
            count++;
            if (callback) callback(&item, full, data);
        }
    } while (FindNextFileA(find, &item));
    FindClose(find);
    return count;
}

void updateCurrentDirectory(ShellContext *ctx) {
    DWORD length = GetCurrentDirectoryA(sizeof(ctx->currentDirectory), ctx->currentDirectory);
    if (length == 0 || length >= sizeof(ctx->currentDirectory)) ctx->currentDirectory[0] = '\0';
}

bool normalizePosixMountName(const char *path, char *out, size_t outSize) {
    if (!path || path[0] != '/') return false;
    int written = snprintf(out, outSize, "%s", path);
    if (written < 0 || (size_t)written >= outSize) return false;
    size_t length = strlen(out);
    while (length > 1 && out[length - 1] == '/') out[--length] = '\0';
    return true;
}

void setPosixMount(ShellContext *ctx, const char *logical,
                          const char *native) {
    char normalized[MAX_PATH], expanded[MAX_ENV_VALUE] = "";
    if (!normalizePosixMountName(logical, normalized, sizeof(normalized))) return;
    ExpandEnvironmentStringsA(native, expanded, sizeof(expanded));
    char full[MAX_PATH] = "";
    if (!GetFullPathNameA(expanded, sizeof(full), full, NULL)) return;
    for (char *cursor = full; *cursor; cursor++)
        if (*cursor == '/') *cursor = '\\';
    size_t fullLength = strlen(full);
    while (fullLength > 3 && full[fullLength - 1] == '\\') full[--fullLength] = '\0';
    for (int i = 0; i < ctx->mountCount; i++) {
        if (_stricmp(ctx->mounts[i].logical, normalized) == 0) {
            snprintf(ctx->mounts[i].native, sizeof(ctx->mounts[i].native),
                     "%s", full);
            return;
        }
    }
    if (ctx->mountCount >= MAX_POSIX_MOUNTS) return;
    snprintf(ctx->mounts[ctx->mountCount].logical,
             sizeof(ctx->mounts[ctx->mountCount].logical), "%s", normalized);
    snprintf(ctx->mounts[ctx->mountCount].native,
             sizeof(ctx->mounts[ctx->mountCount].native), "%s", full);
    ctx->mountCount++;
}

void loadPosixMounts(ShellContext *ctx) {
    char root[] = {'C', ':', '\\', '\0'};
    if (ctx->currentDirectory[1] == ':') root[0] = ctx->currentDirectory[0];
    setPosixMount(ctx, "/", root);

    char homeParent[MAX_PATH] = "";
    snprintf(homeParent, sizeof(homeParent), "%s", ctx->homePath);
    char *slash = strrchr(homeParent, '\\');
    if (slash) *slash = '\0';
    setPosixMount(ctx, "/home", homeParent);

    char systemDirectory[MAX_PATH] = "";
    GetSystemDirectoryA(systemDirectory, sizeof(systemDirectory));
    setPosixMount(ctx, "/usr/bin", systemDirectory);
    setPosixMount(ctx, "/bin", systemDirectory);

    char executable[MAX_PATH] = "", executableDirectory[MAX_PATH] = "";
    if (GetModuleFileNameA(NULL, executable, sizeof(executable))) {
        snprintf(executableDirectory, sizeof(executableDirectory), "%s", executable);
        slash = strrchr(executableDirectory, '\\');
        if (slash) *slash = '\0';
        setPosixMount(ctx, "/usr/local/bin", executableDirectory);
    }

    FILE *file = NULL;
    if (fopen_s(&file, ctx->configPath, "r") != 0) return;
    char line[MAX_INPUT_BUFFER];
    bool mounts = false;
    while (fgets(line, sizeof(line), file)) {
        char *entry = trim(line);
        entry[strcspn(entry, "\r\n")] = '\0';
        if (!entry[0] || entry[0] == '#' || entry[0] == ';') continue;
        if (entry[0] == '[') {
            mounts = _stricmp(entry, "[posix-mounts]") == 0;
            continue;
        }
        if (!mounts) continue;
        char *equals = strchr(entry, '=');
        if (!equals) continue;
        *equals++ = '\0';
        setPosixMount(ctx, trim(entry), trim(equals));
    }
    fclose(file);
}

bool toWindowsPath(const ShellContext *ctx, const char *path, char *out, size_t outSize) {
    if (!path || !*path || !out || outSize == 0) return false;
    if (ctx->mode != SHELL_MODE_POSIX) {
        int written = snprintf(out, outSize, "%s", path);
        return written >= 0 && (size_t)written < outSize;
    }
    bool translated = false;
    bool uncPath = (path[0] == '/' && path[1] == '/') ||
                   (path[0] == '\\' && path[1] == '\\');
    const PosixMountEntry *best = NULL;
    if (uncPath) {
        int written = snprintf(out, outSize, "%s", path);
        if (written < 0 || (size_t)written >= outSize) return false;
        translated = true;
    } else if (path[0] == '/') {
        if (path[1] >= 'A' && path[1] <= 'Z' &&
            (path[2] == '/' || path[2] == '\0')) {
            int written = snprintf(out, outSize, "%c:%s", path[1], path + 2);
            if (written < 0 || (size_t)written >= outSize) return false;
            translated = true;
        } else if (path[1] >= 'a' && path[1] <= 'z' &&
                   (path[2] == '/' || path[2] == '\0')) {
            int written = snprintf(out, outSize, "%c:%s",
                                   (char)toupper((unsigned char)path[1]), path + 2);
            if (written < 0 || (size_t)written >= outSize) return false;
            translated = true;
        } else {
            size_t bestLength = 0;
            for (int i = 0; i < ctx->mountCount; i++) {
                size_t logicalLength = strlen(ctx->mounts[i].logical);
                if (logicalLength < bestLength ||
                    _strnicmp(path, ctx->mounts[i].logical,
                              logicalLength) != 0) continue;
                if (logicalLength > 1 && path[logicalLength] != '/' &&
                    path[logicalLength] != '\0') continue;
                best = &ctx->mounts[i];
                bestLength = logicalLength;
            }
            if (best) {
                const char *suffix = path + strlen(best->logical);
                if (*suffix == '/') suffix++;
                int written = snprintf(out, outSize, "%s%s%s",
                                       best->native,
                                       *suffix ? "\\" : "", suffix);
                if (written < 0 || (size_t)written >= outSize) return false;
                translated = true;
            }
        }
    }
    if (!translated) {
        int written = snprintf(out, outSize, "%s", path);
        if (written < 0 || (size_t)written >= outSize) return false;
    }
    for (char *p = out; *p; p++) if (*p == '/') *p = '\\';
    return true;
}

bool xshConvertPosixPathList(const ShellContext *ctx, const char *value,
                             char *out, size_t outSize) {
    if (!ctx || !value || !out || !outSize) return false;
    out[0] = '\0';
    const char *cursor = value;
    bool first = true;
    for (;;) {
        const char *end = cursor;
        while (*end && *end != ';') {
            if (*end == ':' &&
                !(end == cursor + 1 && isalpha((unsigned char)cursor[0])))
                break;
            end++;
        }

        size_t length = (size_t)(end - cursor);
        char entry[MAX_ENV_VALUE];
        char native[MAX_ENV_VALUE];
        if (length >= sizeof(entry)) return false;
        memcpy(entry, cursor, length);
        entry[length] = '\0';
        if (length && !toWindowsPath(ctx, entry, native, sizeof(native)))
            return false;
        if (!first && !appendText(out, outSize, ";")) return false;
        if (length && !appendText(out, outSize, native)) return false;
        first = false;
        if (!*end) break;
        cursor = end + 1;
    }
    return true;
}

bool toPosixPath(const ShellContext *ctx, const char *path, char *out, size_t outSize) {
    if (!path || !out || !outSize) return false;
    if (ctx->mode != SHELL_MODE_POSIX) {
        int written = snprintf(out, outSize, "%s", path);
        return written >= 0 && (size_t)written < outSize;
    }
    const PosixMountEntry *best = NULL;
    size_t bestLength = 0;
    for (int i = 0; i < ctx->mountCount; i++) {
        size_t nativeLength = strlen(ctx->mounts[i].native);
        if (nativeLength <= bestLength ||
            _strnicmp(path, ctx->mounts[i].native, nativeLength) != 0) continue;
        if (path[nativeLength] != '\\' && path[nativeLength] != '\0') continue;
        best = &ctx->mounts[i];
        bestLength = nativeLength;
    }
    if (best) {
        const char *suffix = path + strlen(best->native);
        if (*suffix == '\\') suffix++;
        int written = snprintf(out, outSize, "%s%s%s", best->logical,
                               *suffix ? "/" : "", suffix);
        if (written < 0 || (size_t)written >= outSize) return false;
        for (char *cursor = out; *cursor; cursor++)
            if (*cursor == '\\') *cursor = '/';
        return true;
    }
    if ((path[0] == '\\' && path[1] == '\\') ||
        (path[0] == '/' && path[1] == '/')) {
        int written = snprintf(out, outSize, "//%s", path + 2);
        if (written < 0 || (size_t)written >= outSize) return false;
        for (char *cursor = out; *cursor; cursor++)
            if (*cursor == '\\') *cursor = '/';
        return true;
    }
    if (isalpha((unsigned char)path[0]) && path[1] == ':' &&
        path[2] && path[2] != '\\' && path[2] != '/') {
        int written = snprintf(out, outSize, "%s", path);
        if (written < 0 || (size_t)written >= outSize) return false;
        for (char *cursor = out; *cursor; cursor++)
            if (*cursor == '\\') *cursor = '/';
        return true;
    }
    const char *start = path;
    if (path[0] && path[1] == ':') start = path + 2;
    int written = snprintf(out, outSize, "%s", start[0] == '\\' ? start : "/");
    if (written < 0 || (size_t)written >= outSize) return false;
    if (start[0] != '\\' && start[0]) appendText(out, outSize, start);
    for (char *p = out; *p; p++) if (*p == '\\') *p = '/';
    return true;
}


static bool removeDirectoryTreeDepth(const char *path, bool quiet, int depth,
                                     const char *root) {
    if (depth > MAX_RECURSION_DEPTH) return false;
    DWORD rootAttributes = GetFileAttributesA(path);
    if (rootAttributes == INVALID_FILE_ATTRIBUTES) return false;
    if (rootAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
        return secureDeletePath(path, root, true);
    char rootBoundary[MAX_PATH] = "";
    snprintf(rootBoundary, sizeof(rootBoundary), "%s", root);
    HANDLE directory = CreateFileA(path, DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                   NULL, OPEN_EXISTING,
                                   FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (directory == INVALID_HANDLE_VALUE) return false;
    char actual[MAX_PATH] = "";
    if (!handlePath(directory, actual, sizeof(actual)) ||
        !pathInsideRoot(actual, rootBoundary)) {
        CloseHandle(directory);
        return false;
    }
    char search[MAX_PATH];
    makePath(search, sizeof(search), path, "*");
    WIN32_FIND_DATAA item;
    HANDLE find = FindFirstFileA(search, &item);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            if (isDotEntry(item.cFileName)) continue;
            char child[MAX_PATH];
            makePath(child, sizeof(child), path, item.cFileName);
            if (item.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
                secureDeletePath(child, rootBoundary, true);
            } else if (item.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                removeDirectoryTreeDepth(child, quiet, depth + 1, rootBoundary);
            else {
                secureDeletePath(child, rootBoundary, true);
            }
        } while (FindNextFileA(find, &item));
        FindClose(find);
    }
    FILE_DISPOSITION_INFO disposition = {TRUE};
    bool removed = SetFileInformationByHandle(directory, FileDispositionInfo,
                                              &disposition, sizeof(disposition)) != 0;
    CloseHandle(directory);
    return removed;
}

bool removeDirectoryTree(const char *path, bool quiet) {
    char root[MAX_PATH] = "";
    if (!canonicalPath(path, root, sizeof(root)) ||
        pathHasReparseComponent(root)) return false;
    return removeDirectoryTreeDepth(path, quiet, 0, root);
}

