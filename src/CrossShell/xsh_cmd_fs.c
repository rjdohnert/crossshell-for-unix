#include "xsh_internal.h"
#include <aclapi.h>
#include <ctype.h>
#include <direct.h>
#include <fcntl.h>
#include <io.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <winioctl.h>

SecureCopyResult secureCopyFileBounded(
    const char *source, const char *destination, const char *sourceRoot,
    const char *destinationRoot, bool overwrite, bool deleteSource,
    bool resetSourceArchive, bool preserveOwnerAcl, bool preserveAudit);

typedef struct DirItem {
    WIN32_FIND_DATAA data;
} DirItem;

static char g_DirectorySort[32] = "n";
static bool g_DirectoryReverse;
static char g_DirectoryTime = 'W';
static bool g_DirectoryThousands;

static bool copyPrompt(ShellContext *ctx, const char *path) {
    (void)ctx;
    printf("Overwrite %s? (Yes/No/All): ", path);
    fflush(stdout);
    char response[128];
    if (!fgets(response, sizeof(response), stdin)) return false;
    return response[0] == 'y' || response[0] == 'Y' || response[0] == 'a' || response[0] == 'A';
}

typedef struct FileOperation {
    const char *destination;
    bool force;
    bool noCopy;
    bool ascii;
    bool verify;
    bool quiet;
    int copied;
} FileOperation;

static int copyOne(const WIN32_FIND_DATAA *item, const char *source, void *opaque) {
    FileOperation *operation = (FileOperation *)opaque;
    if (item->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return 0;
    char destination[MAX_PATH];
    DWORD attributes = GetFileAttributesA(operation->destination);
    if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY))
        makePath(destination, sizeof(destination), operation->destination, item->cFileName);
    else snprintf(destination, sizeof(destination), "%s", operation->destination);
    if (!operation->noCopy) {
        if (GetFileAttributesA(destination) != INVALID_FILE_ATTRIBUTES && !operation->force &&
            !copyPrompt(NULL, destination)) return 0;
        char sourceDirectory[MAX_PATH], sourceMask[MAX_PATH];
        char destinationDirectory[MAX_PATH], destinationMask[MAX_PATH];
        char sourceRoot[MAX_PATH], destinationRoot[MAX_PATH];
        getWildcardParts(source, sourceDirectory, sizeof(sourceDirectory),
                         sourceMask, sizeof(sourceMask));
        getWildcardParts(destination, destinationDirectory, sizeof(destinationDirectory),
                         destinationMask, sizeof(destinationMask));
        if (!canonicalPath(sourceDirectory, sourceRoot, sizeof(sourceRoot)) ||
            !canonicalPath(destinationDirectory, destinationRoot,
                           sizeof(destinationRoot))) return 1;
        SecureCopyResult copied = secureCopyFileBounded(
            source, destination, sourceRoot, destinationRoot, operation->force,
            false, false, false, false);
        if (copied == SECURE_COPY_SKIPPED) {
            fprintf(stderr, "Copy skipped because the source or destination is a reparse point.\n");
            return 0;
        }
        if (copied != SECURE_COPY_OK)
            return printWin32Error(NULL, source, GetLastError());
        if (operation->verify) {
            FILE *a = NULL, *b = NULL;
            if (fopen_s(&a, source, "rb") != 0 || fopen_s(&b, destination, "rb") != 0) return 1;
            bool same = true;
            char left[4096], right[4096];
            size_t leftLength;
            while ((leftLength = fread(left, 1, sizeof(left), a)) > 0) {
                size_t rightLength = fread(right, 1, sizeof(right), b);
                if (leftLength != rightLength || memcmp(left, right, leftLength) != 0) {
                    same = false;
                    break;
                }
            }
            if (fgetc(b) != EOF) same = false;
            fclose(a);
            fclose(b);
            if (!same) {
                fprintf(stderr, "Verify failed.\n");
                return 1;
            }
        }
    }
    printf("%s\n", source);
    operation->copied++;
    return 0;
}

int CmdCopy(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Copies one or more files to another location.\n\n"
               "COPY [/D] [/V] [/N] [/Y | /-Y] [/Z] [/L] [/A | /B] source [/A | /B]\n"
               "     [+ source [/A | /B] ...] [destination [/A | /B]]\n");
        return 0;
    }
    bool force = false, noCopy = false, verify = false, ascii = false;
    const char *sources[MAX_ARGS] = {0};
    char *operands[MAX_ARGS] = {0};
    int operandCount = 0;
    for (int i = 1; i < argc; i++) {
        if (_stricmp(argv[i], "/Y") == 0) force = true;
        else if (_stricmp(argv[i], "/-Y") == 0) force = false;
        else if (_stricmp(argv[i], "/L") == 0) noCopy = true;
        else if (_stricmp(argv[i], "/V") == 0) verify = true;
        else if (_stricmp(argv[i], "/A") == 0) ascii = true;
        else if (_stricmp(argv[i], "/B") == 0) ascii = false;
        else if (_stricmp(argv[i], "/D") == 0 || _stricmp(argv[i], "/N") == 0 ||
                 _stricmp(argv[i], "/Z") == 0) continue;
        else if (_stricmp(argv[i], "+") != 0 && operandCount < MAX_ARGS)
            operands[operandCount++] = argv[i];
    }
    if (!operandCount) return printSyntaxError("COPY");
    const char *destination = operandCount > 1 ? operands[--operandCount] : ".";
    int sourceCount = 0;
    for (int i = 0; i < operandCount; i++) {
        char *part = operands[i];
        while (part && sourceCount < MAX_ARGS) {
            char *plus = strchr(part, '+');
            if (plus) *plus = '\0';
            if (*part) sources[sourceCount++] = part;
            part = plus ? plus + 1 : NULL;
        }
    }
    FileOperation operation = {destination, force, noCopy, ascii, verify, false, 0};
    bool concatenate = sourceCount > 1;
    if (concatenate) {
        if (noCopy) {
            for (int i = 0; i < sourceCount; i++) printf("%s\n", sources[i]);
            printf("        %d file(s) copied.\n", sourceCount);
            return 0;
        }
        FILE *output = NULL;
        if (fopen_s(&output, destination, "wb") != 0 || !output) return 1;
        for (int i = 0; i < sourceCount; i++) {
            FILE *input = NULL;
            if (fopen_s(&input, sources[i], "rb") != 0 || !input) continue;
            char buffer[8192];
            size_t size;
            while ((size = fread(buffer, 1, sizeof(buffer), input)) > 0) {
                if (ascii) {
                    char *eof = memchr(buffer, 0x1A, size);
                    if (eof) size = (size_t)(eof - buffer);
                }
                fwrite(buffer, 1, size, output);
            }
            fclose(input);
            operation.copied++;
        }
        fclose(output);
    } else enumerateWildcard(sources[0], copyOne, &operation);
    printf("        %d file(s) copied.\n", operation.copied);
    return operation.copied ? 0 : 1;
}


    typedef struct CopyOptions {
        const char *destinationRoot;
        const char *sourceRoot;
        char sourceBoundary[MAX_PATH];
        char destinationBoundary[MAX_PATH];
        bool recursive;
        bool copyEmptyDirs;
        bool hidden;
        bool verify;
        bool dryRun;
        bool quiet;
        bool fullPaths;
        bool prompt;
        bool overwrite;
        bool overwriteSpecified;
        bool structureOnly;
        bool continueErrors;
        bool newerOnly;
        bool existingOnly;
        bool preserveOwnerAcl;
        bool preserveAudit;
        ULONGLONG newerThan;
        bool archiveOnly;
        bool resetArchive;
        bool purgeExtra;
        bool mirror;
        bool moveFiles;
        bool moveAll;
        long maxRetries;
        long retryWait;
        DWORD minimumDays;
        DWORD maxAge;
        DWORD minAge;
        DWORD maxSize;
        DWORD minSize;
        long long maxDepth;
        char excludes[MAX_INPUT_BUFFER];
        char includeMask[MAX_INPUT_BUFFER];
        int copiedFiles;
        int copiedDirectories;
        int skippedFiles;
        int failedFiles;
        long long copiedBytes;
    } CopyOptions;

    static bool initializeCopyBoundaries(CopyOptions *options,
                                         const char *source, const char *destination) {
        char sourceDirectory[MAX_PATH], sourceMask[MAX_PATH];
        getWildcardParts(source, sourceDirectory, sizeof(sourceDirectory),
                         sourceMask, sizeof(sourceMask));
        if (pathHasReparseComponent(sourceDirectory) ||
            pathHasReparseComponent(destination)) return false;
        if (!canonicalPath(sourceDirectory, options->sourceBoundary,
                           sizeof(options->sourceBoundary)) ||
            !canonicalPath(destination, options->destinationBoundary,
                           sizeof(options->destinationBoundary))) return false;
        return true;
    }

    SecureCopyResult secureCopyFileBounded(const char *source, const char *destination,
                                                 const char *sourceRoot,
                                                 const char *destinationRoot,
                                                 bool overwrite, bool deleteSource,
                                                 bool resetSourceArchive,
                                                 bool preserveOwnerAcl,
                                                 bool preserveAudit) {
        WCHAR wideSource[MAX_PATH * 2], wideDest[MAX_PATH * 2];
        if (!xshUtf8ToWide(source, wideSource, (int)(sizeof(wideSource) / sizeof(wideSource[0]))) ||
            !xshUtf8ToWide(destination, wideDest, (int)(sizeof(wideDest) / sizeof(wideDest[0])))) {
            return SECURE_COPY_FAILED;
        }
        HANDLE input = CreateFileW(wideSource,
                                   GENERIC_READ | (deleteSource ? DELETE : 0) |
                                   (resetSourceArchive ? FILE_WRITE_ATTRIBUTES : 0),
                                   FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                   OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        if (input == INVALID_HANDLE_VALUE) return SECURE_COPY_FAILED;
        BY_HANDLE_FILE_INFORMATION sourceInformation = {0};
        char actualSource[MAX_PATH] = "";
        if (!GetFileInformationByHandle(input, &sourceInformation) ||
            (sourceInformation.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
            !handlePath(input, actualSource, sizeof(actualSource)) ||
            !pathInsideRoot(actualSource, sourceRoot)) {
            CloseHandle(input);
            return SECURE_COPY_SKIPPED;
        }
        DWORD destinationAttributes = GetFileAttributesW(wideDest);
        bool existed = destinationAttributes != INVALID_FILE_ATTRIBUTES;
        if (existed && (destinationAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
            CloseHandle(input);
            return SECURE_COPY_SKIPPED;
        }
        if (existed && !overwrite) {
            CloseHandle(input);
            return SECURE_COPY_FAILED;
        }
        HANDLE output = CreateFileW(wideDest, GENERIC_WRITE | DELETE,
                                    0, NULL, existed ? OPEN_EXISTING : CREATE_NEW,
                                    FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        if (output == INVALID_HANDLE_VALUE) {
            CloseHandle(input);
            return SECURE_COPY_FAILED;
        }
        char actualDestination[MAX_PATH] = "";
        BY_HANDLE_FILE_INFORMATION destinationInformation = {0};
        bool valid = GetFileInformationByHandle(output, &destinationInformation) &&
            !(destinationInformation.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
            handlePath(output, actualDestination, sizeof(actualDestination)) &&
            pathInsideRoot(actualDestination, destinationRoot);
        if (valid &&
            sourceInformation.dwVolumeSerialNumber ==
                destinationInformation.dwVolumeSerialNumber &&
            sourceInformation.nFileIndexHigh ==
                destinationInformation.nFileIndexHigh &&
            sourceInformation.nFileIndexLow ==
                destinationInformation.nFileIndexLow) {
            SetLastError(ERROR_SAME_DRIVE);
            valid = false;
        }
        if (!valid) {
            FILE_DISPOSITION_INFO disposition = {TRUE};
            if (!existed)
                SetFileInformationByHandle(output, FileDispositionInfo,
                                           &disposition, sizeof(disposition));
            CloseHandle(output);
            CloseHandle(input);
            return SECURE_COPY_FAILED;
        }
        if (SetFilePointer(output, 0, NULL, FILE_BEGIN) == INVALID_SET_FILE_POINTER &&
            GetLastError() != NO_ERROR) {
            CloseHandle(output);
            CloseHandle(input);
            return SECURE_COPY_FAILED;
        }
        if (!SetEndOfFile(output)) {
            CloseHandle(output);
            CloseHandle(input);
            return SECURE_COPY_FAILED;
        }
        char buffer[65536];
        DWORD read = 0, written = 0;
        bool success = true;
        for (;;) {
            if (!ReadFile(input, buffer, sizeof(buffer), &read, NULL)) {
                success = false;
                break;
            }
            if (!read) break;
            DWORD offset = 0;
            while (offset < read) {
                if (!WriteFile(output, buffer + offset, read - offset,
                               &written, NULL) || !written) {
                    success = false;
                    break;
                }
                offset += written;
            }
            if (!success) break;
        }
        if (success) {
            FlushFileBuffers(output);
            FILE_BASIC_INFO basic = {0};
            ULARGE_INTEGER creation = {.LowPart = sourceInformation.ftCreationTime.dwLowDateTime,
                                      .HighPart = sourceInformation.ftCreationTime.dwHighDateTime};
            ULARGE_INTEGER access = {.LowPart = sourceInformation.ftLastAccessTime.dwLowDateTime,
                                    .HighPart = sourceInformation.ftLastAccessTime.dwHighDateTime};
            ULARGE_INTEGER write = {.LowPart = sourceInformation.ftLastWriteTime.dwLowDateTime,
                                   .HighPart = sourceInformation.ftLastWriteTime.dwHighDateTime};
            basic.CreationTime.QuadPart = (LONGLONG)creation.QuadPart;
            basic.LastAccessTime.QuadPart = (LONGLONG)access.QuadPart;
            basic.LastWriteTime.QuadPart = (LONGLONG)write.QuadPart;
            basic.FileAttributes = sourceInformation.dwFileAttributes &
                                   ~FILE_ATTRIBUTE_REPARSE_POINT;
            SetFileInformationByHandle(output, FileBasicInfo,
                                       &basic, sizeof(basic));
            if (deleteSource) {
                FILE_DISPOSITION_INFO disposition = {TRUE};
                if (!SetFileInformationByHandle(input, FileDispositionInfo,
                                                &disposition, sizeof(disposition)))
                    success = false;
            }
            if (!deleteSource && resetSourceArchive) {
                FILE_BASIC_INFO sourceBasic = {0};
                sourceBasic.CreationTime.QuadPart = (LONGLONG)creation.QuadPart;
                sourceBasic.LastAccessTime.QuadPart = (LONGLONG)access.QuadPart;
                sourceBasic.LastWriteTime.QuadPart = (LONGLONG)write.QuadPart;
                sourceBasic.FileAttributes = sourceInformation.dwFileAttributes &
                                              ~FILE_ATTRIBUTE_ARCHIVE;
                SetFileInformationByHandle(input, FileBasicInfo,
                                           &sourceBasic, sizeof(sourceBasic));
            }
            if (preserveOwnerAcl || preserveAudit) {
                SECURITY_INFORMATION security = 0;
                if (preserveOwnerAcl)
                    security |= OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION |
                                DACL_SECURITY_INFORMATION;
                if (preserveAudit) security |= SACL_SECURITY_INFORMATION;
                PSECURITY_DESCRIPTOR descriptor = NULL;
                PSID owner = NULL, group = NULL;
                PACL dacl = NULL, sacl = NULL;
                if (GetSecurityInfo(input, SE_FILE_OBJECT, security,
                                    &owner, &group, &dacl, &sacl,
                                    &descriptor) == ERROR_SUCCESS) {
                    SetSecurityInfo(output, SE_FILE_OBJECT, security,
                                    owner, group, dacl, sacl);
                    LocalFree(descriptor);
                }
            }
        } else if (!existed) {
            FILE_DISPOSITION_INFO disposition = {TRUE};
            SetFileInformationByHandle(output, FileDispositionInfo,
                                       &disposition, sizeof(disposition));
        }
        CloseHandle(output);
        CloseHandle(input);
        return success ? SECURE_COPY_OK : SECURE_COPY_FAILED;
    }

    static bool matchFileNamePattern(const char *name, const char *list);

    static bool copySourceExcluded(CopyOptions *options, const char *path) {
        char exclusions[MAX_INPUT_BUFFER];
        snprintf(exclusions, sizeof(exclusions), "%s", options->excludes);
        char *context = NULL;
        for (char *pattern = strtok_s(exclusions, "|", &context); pattern;
             pattern = strtok_s(NULL, "|", &context)) {
            if (StrStrIA(path, pattern) || PathMatchSpecA(path, pattern)) return true;
        }
        return false;
    }

    static bool copyConfirm(CopyOptions *options, const char *source, const char *destination) {
        if (!options->prompt) return true;
        printf("Copy %s to %s? (Y/N): ", source, destination);
        fflush(stdout);
        char response[64];
        if (!fgets(response, sizeof(response), stdin)) return false;
        return response[0] == 'Y' || response[0] == 'y';
    }

    static bool filePassesDateOptions(const WIN32_FIND_DATAA *file, const CopyOptions *options) {
        FILETIME fileTime = file->ftLastWriteTime;
        ULARGE_INTEGER now = {0}, changed = {0};
        FILETIME nowTime;
        GetSystemTimeAsFileTime(&nowTime);
        now.LowPart = nowTime.dwLowDateTime;
        now.HighPart = nowTime.dwHighDateTime;
        changed.LowPart = fileTime.dwLowDateTime;
        changed.HighPart = fileTime.dwHighDateTime;
        if (options->newerThan && changed.QuadPart < options->newerThan) return false;
        DWORD age = (DWORD)((now.QuadPart - changed.QuadPart) / 864000000000ULL);
        if (options->maxAge && age > options->maxAge) return false;
        if (options->minAge && age < options->minAge) return false;
        return true;
    }

    static int copyTreeLevel(CopyOptions *options, const char *sourceDirectory,
                             const char *destinationDirectory, long long level) {
        if (options->maxDepth >= 0 && level > options->maxDepth) return 0;
        if (level > MAX_RECURSION_DEPTH) {
            options->failedFiles++;
            return 1;
        }
        DWORD rootAttributes = GetFileAttributesA(sourceDirectory);
        if (rootAttributes != INVALID_FILE_ATTRIBUTES &&
            (rootAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
            options->skippedFiles++;
            return 0;
        }
        if (pathHasReparseComponent(sourceDirectory) ||
            pathHasReparseComponent(destinationDirectory)) {
            options->skippedFiles++;
            return 0;
        }
        WIN32_FIND_DATAA item;
        char search[MAX_PATH], destination[MAX_PATH], source[MAX_PATH];
        makePath(search, sizeof(search), sourceDirectory, "*");
        HANDLE find = FindFirstFileA(search, &item);
        if (find == INVALID_HANDLE_VALUE) {
            options->failedFiles++;
            return 1;
        }
        bool createDirectory = options->copyEmptyDirs || options->recursive || options->mirror ||
                               options->moveAll;
        if (!options->dryRun && createDirectory &&
            GetFileAttributesA(destinationDirectory) == INVALID_FILE_ATTRIBUTES)
            CreateDirectoryA(destinationDirectory, NULL);
        do {
            if (isDotEntry(item.cFileName)) continue;
            makePath(source, sizeof(source), sourceDirectory, item.cFileName);
            makePath(destination, sizeof(destination), destinationDirectory, item.cFileName);
            if (!(item.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
                options->includeMask[0] && !matchFileNamePattern(item.cFileName, options->includeMask))
                continue;
            if (copySourceExcluded(options, source)) continue;
            if (item.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (!options->recursive && !options->moveAll) continue;
                if (item.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
                    options->skippedFiles++;
                    continue;
                }
                copyTreeLevel(options, source, destination, level + 1);
                options->copiedDirectories++;
                if (options->moveAll || options->mirror) RemoveDirectoryA(source);
                continue;
            }
            if (!options->hidden &&
                (item.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) {
                options->skippedFiles++;
                continue;
            }
            if (options->archiveOnly && !(item.dwFileAttributes & FILE_ATTRIBUTE_ARCHIVE)) {
                options->skippedFiles++;
                continue;
            }
            if (!filePassesDateOptions(&item, options)) {
                options->skippedFiles++;
                continue;
            }
            ULONGLONG size = ((ULONGLONG)item.nFileSizeHigh << 32) | item.nFileSizeLow;
            if ((options->maxSize && size > options->maxSize) ||
                (options->minSize && size < options->minSize)) {
                options->skippedFiles++;
                continue;
            }
            DWORD destinationAttributes = GetFileAttributesA(destination);
            bool exists = destinationAttributes != INVALID_FILE_ATTRIBUTES;
            bool shouldCopy = true;
            if (options->existingOnly && !exists) {
                options->skippedFiles++;
                continue;
            }
            if (options->structureOnly || options->dryRun) shouldCopy = false;
            if (options->newerOnly && exists) {
                WIN32_FILE_ATTRIBUTE_DATA destinationData;
                if (GetFileAttributesExA(destination, GetFileExInfoStandard, &destinationData) &&
                    CompareFileTime(&item.ftLastWriteTime, &destinationData.ftLastWriteTime) <= 0)
                    shouldCopy = false;
            }
            if (exists && options->overwriteSpecified && !options->overwrite) shouldCopy = false;
            if (options->fullPaths) printf("%s -> %s\n", source, destination);
            else if (!options->quiet) printf("%s\n", source);
            if (!shouldCopy || !copyConfirm(options, source, destination)) {
                if (shouldCopy) options->skippedFiles++;
                continue;
            }
            SecureCopyResult copyResult = SECURE_COPY_FAILED;
            long retry = 0;
            do {
                copyResult = secureCopyFileBounded(
                    source, destination, options->sourceBoundary,
                    options->destinationBoundary, options->overwrite,
                    options->moveFiles || options->moveAll,
                    options->resetArchive,
                    options->preserveOwnerAcl,
                    options->preserveAudit);
                if (copyResult == SECURE_COPY_FAILED && retry < options->maxRetries)
                    Sleep((DWORD)options->retryWait * 1000);
            } while (copyResult == SECURE_COPY_FAILED &&
                     ++retry <= options->maxRetries);
            if (copyResult == SECURE_COPY_OK) {
                options->copiedFiles++;
                options->copiedBytes += (long long)size;
                if (options->verify) {
                    HANDLE file = CreateFileA(destination, GENERIC_READ, FILE_SHARE_READ,
                                              NULL, OPEN_EXISTING, 0, NULL);
                    if (file == INVALID_HANDLE_VALUE) {
                        copyResult = SECURE_COPY_FAILED;
                        options->failedFiles++;
                    } else CloseHandle(file);
                }
            } else if (copyResult == SECURE_COPY_SKIPPED) {
                options->skippedFiles++;
            } else {
                options->failedFiles++;
                if (!options->continueErrors) {
                    FindClose(find);
                    return 1;
                }
            }
        } while (FindNextFileA(find, &item));
        FindClose(find);
        return 0;
    }

    static int copySpecifiedFiles(CopyOptions *options, const char *sourcePattern,
                                  const char *destinationArgument) {
        char sourceDirectory[MAX_PATH], mask[MAX_PATH], destination[MAX_PATH];
        getWildcardParts(sourcePattern, sourceDirectory, sizeof(sourceDirectory),
                         mask, sizeof(mask));
        snprintf(destination, sizeof(destination), "%s", destinationArgument);
        DWORD destinationAttributes = GetFileAttributesA(destination);
        bool destinationDirectory = destinationAttributes != INVALID_FILE_ATTRIBUTES &&
                                     (destinationAttributes & FILE_ATTRIBUTE_DIRECTORY);
        if (destination[strlen(destination) ? strlen(destination) - 1 : 0] == '\\')
            destinationDirectory = true;
        if (options->recursive || options->copyEmptyDirs || options->mirror || options->moveAll ||
            destination[strlen(destination) ? strlen(destination) - 1 : 0] == '\\') {
            if (!destinationDirectory && CreateDirectoryA(destination, NULL))
                destinationDirectory = true;
        }
        if (destinationDirectory || options->recursive || options->copyEmptyDirs) {
            return copyTreeLevel(options, sourceDirectory, destination, 0);
        }
        options->recursive = false;
        char singleSource[MAX_PATH];
        makePath(singleSource, sizeof(singleSource), sourceDirectory, mask);
        FileOperation operation = {
            destination, options->overwrite, false, false, options->verify, options->quiet, 0
        };
        int found = enumerateWildcard(singleSource, copyOne, &operation);
        options->copiedFiles = operation.copied;
        return found ? 0 : 1;
    }

    int CmdXcopy(ShellContext *ctx, int argc, char **argv, const char *raw) {
        (void)ctx; (void)raw;
        if (commandNeedsHelp(argc, argv)) {
            printf("Copies files and directory trees.\n\n"
                   "XCOPY source [destination] [/A | /M] [/D[:date]] [/P] [/S [/E]] [/V] [/W]\n"
                   "      [/C] [/I] [/Q] [/F] [/L] [/G] [/H] [/R] [/T] [/U] [/K] [/N] [/O] [/X]\n"
                   "      [/Y] [/-Y] [/Z] [/J] [/B] [/EXCLUDE:file]\n");
            return 0;
        }
        if (argc < 2) return printSyntaxError("XCOPY");
        CopyOptions options = {0};
        options.maxDepth = LLONG_MAX;
        options.maxRetries = 3;
        const char *source = NULL, *destination = ".";
        for (int i = 1; i < argc; i++) {
            if (_stricmp(argv[i], "/A") == 0) options.archiveOnly = true;
            else if (_stricmp(argv[i], "/M") == 0) {
                options.archiveOnly = true; options.resetArchive = true;
            } else if (_stricmp(argv[i], "/S") == 0) options.recursive = true;
            else if (_stricmp(argv[i], "/E") == 0) {
                options.recursive = true; options.copyEmptyDirs = true;
            } else if (_stricmp(argv[i], "/C") == 0) options.continueErrors = true;
            else if (_stricmp(argv[i], "/H") == 0) options.hidden = true;
            else if (_stricmp(argv[i], "/I") == 0) options.copyEmptyDirs = true;
            else if (_stricmp(argv[i], "/L") == 0) options.dryRun = true;
            else if (_stricmp(argv[i], "/F") == 0) options.fullPaths = true;
            else if (_stricmp(argv[i], "/Q") == 0) options.quiet = true;
            else if (_stricmp(argv[i], "/P") == 0) options.prompt = true;
            else if (_stricmp(argv[i], "/R") == 0) options.overwrite = true;
            else if (_stricmp(argv[i], "/T") == 0) options.structureOnly = true;
            else if (_stricmp(argv[i], "/U") == 0) options.existingOnly = true;
            else if (_stricmp(argv[i], "/V") == 0) options.verify = true;
            else if (_stricmp(argv[i], "/Y") == 0) {
                options.overwrite = true; options.overwriteSpecified = true;
            } else if (_stricmp(argv[i], "/-Y") == 0) {
                options.overwrite = false; options.overwriteSpecified = true;
            } else if (_stricmp(argv[i], "/O") == 0) options.preserveOwnerAcl = true;
            else if (_stricmp(argv[i], "/X") == 0) {
                options.preserveOwnerAcl = true; options.preserveAudit = true;
            } else if (_stricmp(argv[i], "/K") == 0 || _stricmp(argv[i], "/G") == 0 ||
                       _stricmp(argv[i], "/N") == 0 || _stricmp(argv[i], "/J") == 0 ||
                       _stricmp(argv[i], "/B") == 0 || _stricmp(argv[i], "/W") == 0) {
                if (_stricmp(argv[i], "/W") == 0) Sleep(1000);
            } else if (_strnicmp(argv[i], "/D", 2) == 0) {
                options.newerOnly = true;
                if (argv[i][2] == ':') {
                    SYSTEMTIME cutoff = {0};
                    int first, second, third;
                    if (sscanf_s(argv[i] + 3, "%d-%d-%d", &first, &second, &third) == 3 ||
                        sscanf_s(argv[i] + 3, "%d/%d/%d", &first, &second, &third) == 3) {
                        cutoff.wMonth = (WORD)first;
                        cutoff.wDay = (WORD)second;
                        cutoff.wYear = (WORD)(third < 100 ? third + 2000 : third);
                        FILETIME cutoffFile = {0};
                        if (SystemTimeToFileTime(&cutoff, &cutoffFile)) {
                            ULARGE_INTEGER cutoffValue = {
                                .LowPart = cutoffFile.dwLowDateTime,
                                .HighPart = cutoffFile.dwHighDateTime
                            };
                            options.newerThan = cutoffValue.QuadPart;
                        }
                    }
                }
            }
            else if (_strnicmp(argv[i], "/EXCLUDE:", 9) == 0) {
                FILE *excludeFile = NULL;
                if (fopen_s(&excludeFile, argv[i] + 9, "r") == 0) {
                    char line[MAX_PATH];
                    while (fgets(line, sizeof(line), excludeFile)) {
                        line[strcspn(line, "\r\n")] = '\0';
                        if (options.excludes[0]) appendText(options.excludes, sizeof(options.excludes), "|");
                        appendText(options.excludes, sizeof(options.excludes), line);
                    }
                    fclose(excludeFile);
                }
            } else if (!source) source = argv[i];
            else destination = argv[i];
        }
        if (!source) return printSyntaxError("XCOPY");
        options.sourceRoot = source;
        options.destinationRoot = destination;
        if (!initializeCopyBoundaries(&options, source, destination))
            return 1;
        char sourceMask[MAX_PATH];
        getWildcardParts(source, sourceMask, sizeof(sourceMask), options.includeMask,
                         sizeof(options.includeMask));
        int result = copySpecifiedFiles(&options, source, destination);
        if (!options.quiet)
            printf("%d File(s) copied\n", options.copiedFiles);
        return result || options.failedFiles ? (options.continueErrors ? 4 : 1) : 0;
    }

    static bool matchFileNamePattern(const char *name, const char *list) {
        char patterns[MAX_INPUT_BUFFER];
        snprintf(patterns, sizeof(patterns), "%s", list);
        char *context = NULL;
        for (char *pattern = strtok_s(patterns, " ", &context); pattern;
             pattern = strtok_s(NULL, " ", &context)) {
            if (PathMatchSpecA(name, pattern)) return true;
        }
        return false;
    }

    static int robocopyTree(CopyOptions *options, const char *source, const char *destination,
                            int level) {
        (void)level;
        return copyTreeLevel(options, source, destination, 0);
    }

    int CmdRobocopy(ShellContext *ctx, int argc, char **argv, const char *raw) {
        (void)ctx; (void)raw;
        if (commandNeedsHelp(argc, argv)) {
            printf("ROBOCOPY :: Robust File Copy for Windows\n\n"
                   "ROBOCOPY source destination [file [file] ...] [options]\n\n"
                   "Copy options: /S /E /LEV:n /Z /B /ZB /J /EFSRAW /COPY:copyflag[s] /DCOPY:flag[s]\n"
                   "              /SEC /COPYALL /NOCOPY /A /M /TBD /MOVE /MOV /PURGE /MIR\n"
                   "              /CREATE /FAT /256 /MON:n /MOT:n /RH:hhmm-hhmm /PF /IPG:n\n"
                   "Selection:    /A /M /IA:RASHCNETO /XA:RASHCNETO /XF files /XD dirs\n"
                   "              /XC /XN /XO /XX /XL /IS /IT /MAX:n /MIN:n /MAXAGE:n /MINAGE:n /XJ /XJD /XJF\n"
                   "Retry:        /R:n /W:n /REG /TBD\n"
                   "Logging:      /L /X /V /TS /FP /BYTES /NS /NC /NFL /NDL /NP /ETA\n"
                   "              /LOG:file /LOG+:file /UNILOG:file /UNILOG+:file /TEE /NJH /NJS /UNICODE\n"
                   "Jobs:         /JOB:name /SAVE:name /QUIT /NOSD /NODD /IF\n");
            return 0;
        }

        if (argc < 3) {
            fprintf(stderr, "ERROR : Invalid Parameter\n");
            return 16;
        }
        CopyOptions options = {0};
        options.recursive = true;
        options.overwrite = true;
        options.continueErrors = true;
        options.maxDepth = LLONG_MAX;
        options.maxRetries = 1000000;
        options.retryWait = 30;
        char source[MAX_PATH], destination[MAX_PATH], includeFiles[MAX_INPUT_BUFFER] = "";
        snprintf(source, sizeof(source), "%s", argv[1]);
        snprintf(destination, sizeof(destination), "%s", argv[2]);
        bool purge = false, mirror = false, listOnly = false, createTree = false;
        bool jobSave = false, jobQuit = false, noSourceDir = false, noDestinationDir = false;
        bool logAppend = false, logTee = false, noHeader = false, noSummary = false;
        bool includeOlder = true, includeSame = true, includeNewer = true;
        char logFile[MAX_PATH] = "", jobName[MAX_PATH] = "";
        char includeAttributes[32] = "", excludeAttributes[32] = "";
        for (int i = 3; i < argc; i++) {
            const char *option = argv[i];
            if (option[0] != '/') {
                if (includeFiles[0]) appendText(includeFiles, sizeof(includeFiles), " ");
                appendText(includeFiles, sizeof(includeFiles), option);
            } else if (_stricmp(option, "/S") == 0) options.recursive = true;
            else if (_stricmp(option, "/E") == 0) {
                options.recursive = true; options.copyEmptyDirs = true;
            } else if (_strnicmp(option, "/LEV:", 5) == 0)
                options.maxDepth = atoll(option + 5);
            else if (_stricmp(option, "/MIR") == 0) {
                options.mirror = true; options.purgeExtra = true; options.copyEmptyDirs = true;
            } else if (_stricmp(option, "/PURGE") == 0) purge = options.purgeExtra = true;
            else if (_stricmp(option, "/MOVE") == 0) options.moveAll = true;
            else if (_stricmp(option, "/MOV") == 0) options.moveFiles = true;
            else if (_stricmp(option, "/CREATE") == 0) {
                createTree = true; options.structureOnly = true;
            } else if (_stricmp(option, "/A") == 0) options.archiveOnly = true;
            else if (_stricmp(option, "/M") == 0) {
                options.archiveOnly = true; options.resetArchive = true;
            } else if (_stricmp(option, "/L") == 0) listOnly = options.dryRun = true;
            else if (_stricmp(option, "/V") == 0) options.fullPaths = true;
            else if (_stricmp(option, "/NP") == 0 || _stricmp(option, "/ETA") == 0 ||
                     _stricmp(option, "/BYTES") == 0 || _stricmp(option, "/NS") == 0 ||
                     _stricmp(option, "/NC") == 0 || _stricmp(option, "/NFL") == 0 ||
                     _stricmp(option, "/NDL") == 0) {
            } else if (_stricmp(option, "/NJH") == 0) noHeader = true;
            else if (_stricmp(option, "/NJS") == 0) noSummary = true;
            else if (_stricmp(option, "/TEE") == 0) logTee = true;
            else if (_strnicmp(option, "/R:", 3) == 0) options.maxRetries = strtol(option + 3, NULL, 10);
            else if (_strnicmp(option, "/W:", 3) == 0) options.retryWait = strtol(option + 3, NULL, 10);
            else if (_strnicmp(option, "/MAXAGE:", 8) == 0)
                options.maxAge = (DWORD)strtoul(option + 8, NULL, 10);
            else if (_strnicmp(option, "/MINAGE:", 8) == 0)
                options.minAge = (DWORD)strtoul(option + 8, NULL, 10);
            else if (_strnicmp(option, "/MAX:", 5) == 0)
                options.maxSize = (DWORD)strtoul(option + 5, NULL, 10);
            else if (_strnicmp(option, "/MIN:", 5) == 0)
                options.minSize = (DWORD)strtoul(option + 5, NULL, 10);
            else if (_strnicmp(option, "/IA:", 4) == 0)
                snprintf(includeAttributes, sizeof(includeAttributes), "%s", option + 4);
            else if (_strnicmp(option, "/XA:", 4) == 0)
                snprintf(excludeAttributes, sizeof(excludeAttributes), "%s", option + 4);
            else if (_strnicmp(option, "/XF", 3) == 0) {
                while (i + 1 < argc && argv[i + 1][0] != '/') {
                    if (options.excludes[0]) appendText(options.excludes, sizeof(options.excludes), "|");
                    appendText(options.excludes, sizeof(options.excludes), argv[++i]);
                }
            } else if (_strnicmp(option, "/XD", 3) == 0) {
                while (i + 1 < argc && argv[i + 1][0] != '/') {
                    if (options.excludes[0]) appendText(options.excludes, sizeof(options.excludes), "|");
                    appendText(options.excludes, sizeof(options.excludes), argv[++i]);
                }
            } else if (_stricmp(option, "/XO") == 0) includeOlder = false;
            else if (_stricmp(option, "/XN") == 0) includeNewer = false;
            else if (_stricmp(option, "/XC") == 0) includeOlder = true;
            else if (_stricmp(option, "/IS") == 0) includeSame = true;
            else if (_stricmp(option, "/IT") == 0) includeSame = true;
            else if (_stricmp(option, "/XX") == 0 || _stricmp(option, "/XL") == 0) {
                purge = false;
            } else if (_stricmp(option, "/NOSD") == 0) noSourceDir = true;
            else if (_stricmp(option, "/NODD") == 0) noDestinationDir = true;
            else if (_stricmp(option, "/QUIT") == 0) jobQuit = true;
            else if (_stricmp(option, "/SAVE") == 0 && i + 1 < argc) {
                jobSave = true; snprintf(jobName, sizeof(jobName), "%s", argv[++i]);
            } else if (_stricmp(option, "/JOB") == 0 && i + 1 < argc) {
                snprintf(jobName, sizeof(jobName), "%s", argv[++i]);
            } else if (_strnicmp(option, "/LOG+:", 6) == 0) {
                logAppend = true; snprintf(logFile, sizeof(logFile), "%s", option + 6);
            } else if (_strnicmp(option, "/LOG:", 5) == 0)
                snprintf(logFile, sizeof(logFile), "%s", option + 5);
            else if (_strnicmp(option, "/UNILOG+:", 9) == 0) {
                logAppend = true; snprintf(logFile, sizeof(logFile), "%s", option + 9);
            } else if (_strnicmp(option, "/UNILOG:", 8) == 0)
                snprintf(logFile, sizeof(logFile), "%s", option + 8);
            else if (_stricmp(option, "/Z") == 0 || _stricmp(option, "/B") == 0 ||
                     _stricmp(option, "/ZB") == 0 || _stricmp(option, "/J") == 0 ||
                     _stricmp(option, "/EFSRAW") == 0 || _stricmp(option, "/TBD") == 0 ||
                     _stricmp(option, "/REG") == 0 || _stricmp(option, "/PF") == 0 ||
                     _stricmp(option, "/FAT") == 0 || _stricmp(option, "/256") == 0 ||
                     _stricmp(option, "/SEC") == 0 || _stricmp(option, "/COPYALL") == 0 ||
                     _stricmp(option, "/NOCOPY") == 0 || _stricmp(option, "/XJ") == 0 ||
                     _stricmp(option, "/XJD") == 0 || _stricmp(option, "/XJF") == 0 ||
                     _stricmp(option, "/FFT") == 0 || _stricmp(option, "/DST") == 0 ||
                     _stricmp(option, "/IF") == 0 || _strnicmp(option, "/COPY:", 6) == 0 ||
                     _strnicmp(option, "/DCOPY:", 7) == 0 || _strnicmp(option, "/IPG:", 5) == 0 ||
                     _strnicmp(option, "/MON:", 5) == 0 || _strnicmp(option, "/MOT:", 5) == 0 ||
                     _strnicmp(option, "/RH:", 4) == 0 || _strnicmp(option, "/SL", 3) == 0 ||
                     _stricmp(option, "/UNICODE") == 0 || _stricmp(option, "/TIMFIX") == 0 ||
                     _stricmp(option, "/COMPRESS") == 0) {
                continue;
            } else {
                fprintf(stderr, "ERROR : Invalid Parameter #%d : \"%s\"\n", i + 1, option);
                return 16;
            }
        }
        if (!includeFiles[0]) snprintf(options.includeMask, sizeof(options.includeMask), "*.*");
        else snprintf(options.includeMask, sizeof(options.includeMask), "%s", includeFiles);
        (void)mirror; (void)createTree; (void)jobSave; (void)jobQuit;
        (void)noSourceDir; (void)noDestinationDir; (void)includeOlder;
        (void)includeNewer; (void)includeSame; (void)includeAttributes;
        (void)excludeAttributes; (void)listOnly;
        int savedOutput = -1;
        if (logFile[0]) {
            int flags = _O_WRONLY | _O_CREAT | (logAppend ? _O_APPEND : _O_TRUNC);
            int logFd = -1;
            if (_sopen_s(&logFd, logFile, flags | _O_TEXT, _SH_DENYNO, _S_IWRITE) == 0) {
                fflush(stdout);
                savedOutput = _dup(_fileno(stdout));
                _dup2(logFd, _fileno(stdout));
                _close(logFd);
            }
        }
        if (!noHeader) {
            printf("\n-------------------------------------------------------------------------------\n");
            printf("   ROBOCOPY     ::     Robust File Copy for Windows\n");
            printf("-------------------------------------------------------------------------------\n\n");
            printf("  Started : %s\n", source);
            printf("   Source : %s\n     Dest : %s\n", source, destination);
            if (includeFiles[0]) printf("    Files : %s\n", includeFiles);
            else printf("    Files : *.*\n");
            printf("  Options : /R:%ld /W:%ld\n\n", options.maxRetries, options.retryWait);
        }
        if (!initializeCopyBoundaries(&options, source, destination) ||
            GetFileAttributesA(source) == INVALID_FILE_ATTRIBUTES) {
            fprintf(stderr, "ERROR 3 (0x00000003) Accessing Source Directory %s\n", source);
            if (savedOutput >= 0) {
                fflush(stdout); _dup2(savedOutput, _fileno(stdout)); _close(savedOutput);
            }
            return 16;
        }
        if (!options.dryRun) CreateDirectoryA(destination, NULL);
        if (includeFiles[0] && !matchFileNamePattern("*", includeFiles)) (void)0;
        if (robocopyTree(&options, source, destination, 0) != 0 && !options.continueErrors)
            options.failedFiles++;
        if ((purge || options.purgeExtra) && !options.dryRun) {
            char extraSearch[MAX_PATH], extraSource[MAX_PATH];
            makePath(extraSearch, sizeof(extraSearch), destination, "*");
            WIN32_FIND_DATAA extra;
            HANDLE find = FindFirstFileA(extraSearch, &extra);
            if (find != INVALID_HANDLE_VALUE) {
                do {
                    if (isDotEntry(extra.cFileName)) continue;
                    char original[MAX_PATH];
                    makePath(original, sizeof(original), source, extra.cFileName);
                    if (GetFileAttributesA(original) == INVALID_FILE_ATTRIBUTES) {
                        makePath(extraSource, sizeof(extraSource), destination, extra.cFileName);
                        if (extra.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                            removeDirectoryTree(extraSource, true);
                        else DeleteFileA(extraSource);
                    }
                } while (FindNextFileA(find, &extra));
                FindClose(find);
            }
        }
        if (!noSummary) {
            printf("\n                Total    Copied   Skipped  Mismatch    FAILED\n");
            printf("    Files : %9d %9d %9d %9d %9d\n",
                   options.copiedFiles + options.skippedFiles + options.failedFiles,
                   options.copiedFiles, options.skippedFiles, 0, options.failedFiles);
            printf("   Dirs : %10d\n", options.copiedDirectories);
            printf("   Bytes : %9lld\n", options.copiedBytes);
        }
        if (logTee && savedOutput >= 0) {
            fflush(stdout); _dup2(savedOutput, _fileno(stdout)); _close(savedOutput);
        } else if (savedOutput >= 0) {
            fflush(stdout); _dup2(savedOutput, _fileno(stdout)); _close(savedOutput);
        }
        return options.failedFiles ? 16 : (options.copiedFiles || options.copiedDirectories) ? 1 : 0;
    }


static int treeDirectory(const char *root, const char *prefix, bool files, bool ascii,
                         int depth) {
    if (depth > MAX_RECURSION_DEPTH) return 0;
    char search[MAX_PATH];
    makePath(search, sizeof(search), root, "*");
    WIN32_FIND_DATAA data;
    HANDLE find = FindFirstFileA(search, &data);
    if (find == INVALID_HANDLE_VALUE) return 0;
    char children[1024][MAX_PATH];
    int childCount = 0;
    do {
        if (isDotEntry(data.cFileName)) continue;
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
            !(data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
            childCount < 1024)
            makePath(children[childCount++], sizeof(children[0]), root, data.cFileName);
        else if (files) printf("%s%s%s\n", prefix, ascii ? "|   " : "|   ", data.cFileName);
    } while (FindNextFileA(find, &data));
    FindClose(find);
    for (int i = 0; i < childCount; i++) {
        const char *name = strrchr(children[i], '\\');
        name = name ? name + 1 : children[i];
        bool last = i == childCount - 1;
        printf("%s%s---%s\n", prefix, ascii ? (last ? "`" : "|") : (last ? "`" : "|"), name);
        char nextPrefix[MAX_PATH];
        snprintf(nextPrefix, sizeof(nextPrefix), "%s%s   ", prefix, last ? " " : "|");
        treeDirectory(children[i], nextPrefix, files, ascii, depth + 1);
    }
    return 0;
}

int CmdTree(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Displays a directory structure.\n\nTREE [drive:][path] [/F] [/A]\n");
        return 0;
    }
    bool files = false, ascii = false;
    const char *root = ".";
    for (int i = 1; i < argc; i++) {
        if (_stricmp(argv[i], "/F") == 0) files = true;
        else if (_stricmp(argv[i], "/A") == 0) ascii = true;
        else if (argv[i][0] == '/') return printSyntaxError("TREE");
        else root = argv[i];
    }
    char full[MAX_PATH];
    GetFullPathNameA(root, sizeof(full), full, NULL);
    printf("Folder PATH listing\nVolume serial number is 0000-0000\n%s\n", full);
    return treeDirectory(full, "", files, ascii, 0);
}

int CmdAttrib(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Displays or changes file attributes.\n\n"
               "ATTRIB [+R|-R] [+A|-A] [+S|-S] [+H|-H] [+I|-I] [[drive:][path]filename] [/S] [/D]\n");
        return 0;
    }
    DWORD set = 0, clear = 0;
    bool recurse = false, directories = false;
    const char *path = "*";
    for (int i = 1; i < argc; i++) {
        if (_stricmp(argv[i], "/S") == 0) recurse = true;
        else if (_stricmp(argv[i], "/D") == 0) directories = true;
        else if (argv[i][0] == '+' || argv[i][0] == '-') {
            DWORD *target = argv[i][0] == '+' ? &set : &clear;
            for (char *attribute = argv[i] + 1; *attribute; attribute++) {
                switch (toupper((unsigned char)*attribute)) {
                    case 'R': *target |= FILE_ATTRIBUTE_READONLY; break;
                    case 'A': *target |= FILE_ATTRIBUTE_ARCHIVE; break;
                    case 'S': *target |= FILE_ATTRIBUTE_SYSTEM; break;
                    case 'H': *target |= FILE_ATTRIBUTE_HIDDEN; break;
                    case 'I': *target |= FILE_ATTRIBUTE_NOT_CONTENT_INDEXED; break;
                    default: return printSyntaxError("ATTRIB");
                }
            }
        }         else if (argv[i][0] == '/') return printSyntaxError("ATTRIB");
        else path = argv[i];
    }
    char directoriesToVisit[512][MAX_PATH];
    int count = 1;
    snprintf(directoriesToVisit[0], sizeof(directoriesToVisit[0]), "%s", path);
    for (int i = 0; i < count; i++) {
        char directory[MAX_PATH], mask[MAX_PATH], search[MAX_PATH];
        getWildcardParts(directoriesToVisit[i], directory, sizeof(directory),
                         mask, sizeof(mask));
        makePath(search, sizeof(search), directory, mask[0] ? mask : "*");
        WIN32_FIND_DATAA data;
        HANDLE find = FindFirstFileA(search, &data);
        if (find == INVALID_HANDLE_VALUE) continue;
        do {
            if (isDotEntry(data.cFileName)) continue;
            char full[MAX_PATH];
            makePath(full, sizeof(full), directory, data.cFileName);
            DWORD attributes = data.dwFileAttributes;
            bool canProcess = !(attributes & FILE_ATTRIBUTE_DIRECTORY) || directories;
            if (canProcess) {
                if (set || clear) {
                    attributes |= set;
                    attributes &= ~clear;
                    SetFileAttributesA(full, attributes);
                } else printf(" %c%c%c%c%c  %s\n",
                              attributes & FILE_ATTRIBUTE_ARCHIVE ? 'A' : ' ',
                              attributes & FILE_ATTRIBUTE_SYSTEM ? 'S' : ' ',
                              attributes & FILE_ATTRIBUTE_HIDDEN ? 'H' : ' ',
                              attributes & FILE_ATTRIBUTE_READONLY ? 'R' : ' ',
                              attributes & FILE_ATTRIBUTE_NOT_CONTENT_INDEXED ? 'I' : ' ',
                              full);
            }
            if (recurse && (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
                !(data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
                count < 512)
                snprintf(directoriesToVisit[count++], MAX_PATH, "%s\\*", full);
        } while (FindNextFileA(find, &data));
        FindClose(find);
    }
    return 0;
}

int CmdSubst(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Associates a path with a drive letter.\n\nSUBST drive: path\nSUBST drive: /D\nSUBST\n");
        return 0;
    }
    if (argc == 1) {
        for (char drive = 'A'; drive <= 'Z'; drive++) {
            char target[MAX_PATH] = "";
            DWORD length = QueryDosDeviceA((char[]){drive, ':', '\0'}, target, sizeof(target));
            if (length && _strnicmp(target, "\\??\\", 4) == 0)
                printf("%c:\\: => %s\n", drive, target + 4);
        }
        return 0;
    }
    if (argc >= 3 && _stricmp(argv[2], "/D") == 0 && argv[1][1] == ':') {
        char drive[] = {argv[1][0], ':', '\0'};
        if (!DefineDosDeviceA(DDD_REMOVE_DEFINITION, drive, NULL)) return 1;
        return 0;
    }
    if (argc < 2 || argv[1][1] != ':') return printSyntaxError("SUBST");
    if (argc > 3) return printSyntaxError("SUBST");
    char path[MAX_PATH];
    if (argc < 3) return printSyntaxError("SUBST");
    GetFullPathNameA(argv[2], sizeof(path), path, NULL);
    char drive[] = {argv[1][0], ':', '\0'};
    if (!DefineDosDeviceA(DDD_RAW_TARGET_PATH, drive, path)) return 1;
    return 0;
}

int CmdLabel(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Creates, changes, or deletes a volume label.\n\nLABEL [drive:][label]\n");
        return 0;
    }
    char drive = argc > 1 && argv[1][1] == ':' ? argv[1][0] : ctx->currentDirectory[0];
    char label[MAX_PATH] = "";
    const char *newLabel = argc > 1
        ? (argv[1][1] == ':' ? (argc > 2 ? argv[2] : NULL) : argv[1])
        : NULL;
    char root[] = {drive, ':', '\\', '\0'};
    DWORD serial = 0;
    GetVolumeInformationA(root, label, sizeof(label), &serial, NULL, NULL, NULL, 0);
    printf("Volume in drive %c is %s\n", drive, label[0] ? label : "has no label");
    printf("Volume Serial Number is %04X-%04X\n", HIWORD(serial), LOWORD(serial));
    if (!newLabel) {
        printf("Volume label (32 characters, ENTER for none)? ");
        fflush(stdout);
        if (!fgets(label, sizeof(label), stdin)) return 1;
        label[strcspn(label, "\r\n")] = '\0';
        newLabel = label;
    }
    if (!SetVolumeLabelA(root, newLabel)) return 1;
    return 0;
}

int CmdCd(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Displays the name of or changes the current directory.\n\nCHDIR [/D] [drive:][path]\nCHDIR [..]\nCD [/D] [drive:][path]\nCD [..]\n\n  /D  Changes the current drive in addition to the current directory.\n");
        return 0;
    }
    if (argc == 1) {
        printf("%s\n", ctx->currentDirectory);
        return 0;
    }
    bool driveAllowed = false;
    int argument = 1;
    if (_stricmp(argv[1], "/D") == 0) {
        driveAllowed = true;
        argument++;
    }
    if (argument >= argc) return printSyntaxError("CD");
    const char *target = argv[argument];
    char quoted[MAX_PATH];
    snprintf(quoted, sizeof(quoted), "%s", stripQuotes((char *)target));
    char drive = (char)toupper((unsigned char)quoted[0]);
    if (quoted[1] == ':' && drive != toupper((unsigned char)ctx->currentDirectory[0]) && !driveAllowed) {
        char driveDirectory[MAX_PATH];
        snprintf(driveDirectory, sizeof(driveDirectory), "=%c:", drive);
        if (!getEnvironmentValue(driveDirectory, driveDirectory, sizeof(driveDirectory))) {
            if (!SetCurrentDirectoryA(quoted)) return printWin32Error(NULL, quoted, GetLastError());
        } else {
            char full[MAX_PATH];
            snprintf(full, sizeof(full), "%s%s", driveDirectory, quoted + 2);
            if (!SetCurrentDirectoryA(full)) return printWin32Error(NULL, full, GetLastError());
        }
    } else if (!SetCurrentDirectoryA(quoted)) {
        return printWin32Error(NULL, quoted, GetLastError());
    }
    updateCurrentDirectory(ctx);
    return 0;
}

typedef struct DeleteOperation {
    bool prompt;
    bool force;
    bool quiet;
    bool recurse;
    const char *attributes;
    char root[MAX_PATH];
    int deleted;
} DeleteOperation;

static bool directoryAttributeMatches(DWORD attributes, const char *selection);

static int deleteOne(const WIN32_FIND_DATAA *item, const char *path, void *opaque) {
    DeleteOperation *operation = (DeleteOperation *)opaque;
    if (item->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return 0;
    if (!directoryAttributeMatches(item->dwFileAttributes, operation->attributes)) return 0;
    if (operation->prompt) {
        printf("Delete %s? (Yes/No/All): ", path);
        fflush(stdout);
        char response[128];
        if (!fgets(response, sizeof(response), stdin)) return 0;
        if (response[0] != 'Y' && response[0] != 'y' && response[0] != 'A' && response[0] != 'a') return 0;
    }
    if (secureDeletePath(path, operation->root, operation->force)) operation->deleted++;
    else return printWin32Error(NULL, path, GetLastError());
    return 0;
}

static bool deleteMatching(ShellContext *ctx, const char *pattern, bool recurse, bool force,
                           bool prompt, bool quiet, const char *attributes, int *deleted,
                           int depth, const char *boundary) {
    (void)ctx;
    if (depth > MAX_RECURSION_DEPTH) return false;
    DeleteOperation operation = {prompt, force, quiet, recurse, attributes, "", 0};
    char parentRoot[MAX_PATH], ignoredMask[MAX_PATH];
    getWildcardParts(pattern, parentRoot, sizeof(parentRoot), ignoredMask,
                     sizeof(ignoredMask));
    if (boundary) snprintf(operation.root, sizeof(operation.root), "%s", boundary);
    else if (!canonicalPath(parentRoot, operation.root, sizeof(operation.root))) return false;
    if (!operation.root[0] ||
        pathHasReparseComponent(operation.root)) return false;
    enumerateWildcard(pattern, deleteOne, &operation);
    *deleted += operation.deleted;
    if (recurse) {
        char parent[MAX_PATH], mask[MAX_PATH];
        getWildcardParts(pattern, parent, sizeof(parent), mask, sizeof(mask));
        char search[MAX_PATH];
        makePath(search, sizeof(search), parent, "*");
        WIN32_FIND_DATAA directoryEntry;
        HANDLE find = FindFirstFileA(search, &directoryEntry);
        if (find != INVALID_HANDLE_VALUE) {
            do {
                if ((directoryEntry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
                    !(directoryEntry.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
                    !isDotEntry(directoryEntry.cFileName)) {
                    char child[MAX_PATH];
                    makePath(child, sizeof(child), parent, directoryEntry.cFileName);
                    char childPattern[MAX_PATH];
                    makePath(childPattern, sizeof(childPattern), child, mask);
                    deleteMatching(ctx, childPattern, true, force, prompt, quiet,
                                   attributes, deleted, depth + 1, operation.root);
                }
            } while (FindNextFileA(find, &directoryEntry));
            FindClose(find);
        }
    }
    return true;
}

int CmdDelete(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Deletes one or more files.\n\nDEL [/P] [/F] [/S] [/Q] [/A[[:]attributes]] names\nERASE [/P] [/F] [/S] [/Q] [/A[[:]attributes]] names\n");
        return 0;
    }
    bool prompt = false, force = false, quiet = false, recurse = false;
    const char *attributes = NULL;
    int deleted = 0;
    for (int i = 1; i < argc; i++) {
        if (_stricmp(argv[i], "/P") == 0) prompt = true;
        else if (_stricmp(argv[i], "/F") == 0) force = true;
        else if (_stricmp(argv[i], "/Q") == 0) quiet = true;
        else if (_stricmp(argv[i], "/S") == 0) recurse = true;
        else if (_strnicmp(argv[i], "/A", 2) == 0) {
            const char *value = argv[i] + 2;
            if (*value == ':') value++;
            attributes = *value ? value : "RASH";
        } else deleteMatching(ctx, argv[i], recurse, force, prompt, quiet,
                              attributes, &deleted, 0, NULL);
    }
    if (!deleted) printf("Could Not Find %s\n", argc > 1 ? argv[argc - 1] : "*");
    else if (!quiet) printf("Deleted %d file(s).\n", deleted);
    return deleted ? 0 : 1;
}


int CmdMkdir(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Creates a directory.\n\nMKDIR [drive:]path\nMD [drive:]path\n");
        return 0;
    }
    if (argc < 2) return printSyntaxError("MD");
    int result = 0;
    for (int i = 1; i < argc; i++) {
        char path[MAX_PATH];
        snprintf(path, sizeof(path), "%s", argv[i]);
        char *cursor = path;
        if (cursor[1] == ':') cursor += 3;
        for (; *cursor; cursor++) {
            if (*cursor == '\\' || *cursor == '/') {
                char saved = *cursor;
                *cursor = '\0';
                WCHAR widePart[MAX_PATH * 2];
                if (path[0] &&
                    xshUtf8ToWide(path, widePart, (int)(sizeof(widePart) / sizeof(widePart[0]))) &&
                    GetFileAttributesW(widePart) == INVALID_FILE_ATTRIBUTES)
                    CreateDirectoryW(widePart, NULL);
                *cursor = saved;
            }
        }
        WCHAR wideFinal[MAX_PATH * 2];
        if (xshUtf8ToWide(path, wideFinal, (int)(sizeof(wideFinal) / sizeof(wideFinal[0]))) &&
            (CreateDirectoryW(wideFinal, NULL) || GetLastError() == ERROR_ALREADY_EXISTS)) continue;
        result = printWin32Error(NULL, path, GetLastError());
    }
    return result;
}

static bool confirmDirectory(const char *path) {
    printf("%s, Are you sure (Y/N)? ", path);
    fflush(stdout);
    char answer[64];
    if (!fgets(answer, sizeof(answer), stdin)) return false;
    return answer[0] == 'Y' || answer[0] == 'y';
}

int CmdRmdir(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Removes (deletes) a directory.\n\nRMDIR [/S] [/Q] [drive:]path\nRD [/S] [/Q] [drive:]path\n");
        return 0;
    }
    bool recursive = false, quiet = false;
    int result = 0;
    for (int i = 1; i < argc; i++) {
        if (_stricmp(argv[i], "/S") == 0) recursive = true;
        else if (_stricmp(argv[i], "/Q") == 0) quiet = true;
        else {
            bool okay = true;
            if (recursive && !quiet) okay = confirmDirectory(argv[i]);
            if (!okay) continue;
            WCHAR wideDir[MAX_PATH * 2];
            bool removed = recursive
                ? removeDirectoryTree(argv[i], quiet)
                : (xshUtf8ToWide(argv[i], wideDir, (int)(sizeof(wideDir) / sizeof(wideDir[0]))) &&
                   RemoveDirectoryW(wideDir));
            if (!removed)
                result = printWin32Error(NULL, argv[i], GetLastError());
        }
    }
    return result;
}

int CmdRename(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Renames a file or files.\n\nRENAME [drive:][path]filename1 filename2\nREN [drive:][path]filename1 filename2\n");
        return 0;
    }
    if (argc != 3) return printSyntaxError("REN");
    char destination[MAX_PATH];
    char *separator = strrchr(argv[1], '\\');
    const char *forward = strrchr(argv[1], '/');
    if (forward > separator) separator = (char *)forward;
    if (separator) {
        size_t directoryLength = (size_t)(separator - argv[1] + 1);
        if (directoryLength >= sizeof(destination)) return 1;
        memcpy(destination, argv[1], directoryLength);
        destination[directoryLength] = '\0';
        appendText(destination, sizeof(destination), argv[2]);
    } else snprintf(destination, sizeof(destination), "%s", argv[2]);
    if (!MoveFileExA(argv[1], destination, MOVEFILE_REPLACE_EXISTING))
        return printWin32Error(NULL, argv[1], GetLastError());
    return 0;
}

int CmdMove(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Moves files and renames files and directories.\n\nMOVE [/Y | /-Y] [drive:][path]filename1[,...] destination\n");
        return 0;
    }
    const char *source = NULL, *destination = NULL;
    DWORD flags = MOVEFILE_COPY_ALLOWED;
    for (int i = 1; i < argc; i++) {
        if (_stricmp(argv[i], "/Y") == 0) flags |= MOVEFILE_REPLACE_EXISTING;
        else if (_stricmp(argv[i], "/-Y") == 0) flags &= ~MOVEFILE_REPLACE_EXISTING;
        else if (!source) source = argv[i];
        else destination = argv[i];
    }
    if (!source || !destination) return printSyntaxError("MOVE");
    if (pathHasReparseComponent(destination)) {
        fprintf(stderr, "MOVE: destination traverses a reparse point\n");
        return 1;
    }
    int moved = 0, failed = 0;
    char sourceDirectory[MAX_PATH], mask[MAX_PATH];
    getWildcardParts(source, sourceDirectory, sizeof(sourceDirectory),
                     mask, sizeof(mask));
    char search[MAX_PATH], finalDestination[MAX_PATH];
    makePath(search, sizeof(search), sourceDirectory, mask[0] ? mask : "*");
    WIN32_FIND_DATAA item;
    HANDLE find = FindFirstFileA(search, &item);
    if (find == INVALID_HANDLE_VALUE)
        return printWin32Error(NULL, source, GetLastError());
    do {
        if (isDotEntry(item.cFileName)) continue;
        char fullSource[MAX_PATH];
        makePath(fullSource, sizeof(fullSource), sourceDirectory, item.cFileName);
        DWORD attributes = GetFileAttributesA(destination);
        if ((attributes != INVALID_FILE_ATTRIBUTES &&
             (attributes & FILE_ATTRIBUTE_DIRECTORY)) ||
            strchr(mask, '*') || strchr(mask, '?'))
            makePath(finalDestination, sizeof(finalDestination), destination,
                     item.cFileName);
        else snprintf(finalDestination, sizeof(finalDestination), "%s", destination);
        if (GetFileAttributesA(finalDestination) != INVALID_FILE_ATTRIBUTES &&
            !(flags & MOVEFILE_REPLACE_EXISTING) && !copyPrompt(NULL, finalDestination))
            continue;
        if (MoveFileExA(fullSource, finalDestination, flags)) moved++;
        else {
            failed = printWin32Error(NULL, fullSource, GetLastError());
        }
    } while (FindNextFileA(find, &item));
    FindClose(find);
    printf("        %d file(s) moved.\n", moved);
    return failed;
}

int CmdMklink(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Creates a symbolic link.\n\nMKLINK [[/D] | [/H] | [/J]] Link Target\n\n"
               "  /D  Creates a directory symbolic link.\n"
               "  /H  Creates a hard link instead of a symbolic link.\n"
               "  /J  Creates a directory junction.\n");
        return 0;
    }
    bool directory = false, hard = false, junction = false;
    const char *link = NULL, *target = NULL;
    for (int i = 1; i < argc; i++) {
        if (_stricmp(argv[i], "/D") == 0) directory = true;
        else if (_stricmp(argv[i], "/H") == 0) hard = true;
        else if (_stricmp(argv[i], "/J") == 0) junction = true;
        else if (!link) link = argv[i];
        else target = argv[i];
    }
    if (!link || !target) return printSyntaxError("MKLINK");
    BOOL result = false;
    if (hard) result = CreateHardLinkA(link, target, NULL);
    else if (junction) {
        WCHAR targetWide[MAX_PATH], fullWide[MAX_PATH], linkWide[MAX_PATH];
        MultiByteToWideChar(CP_ACP, 0, target, -1, targetWide, MAX_PATH);
        MultiByteToWideChar(CP_ACP, 0, link, -1, linkWide, MAX_PATH);
        if (!GetFullPathNameW(targetWide, MAX_PATH, fullWide, NULL)) return 1;
        WCHAR substitute[MAX_PATH + 8];
        swprintf_s(substitute, MAX_PATH + 8, L"\\??\\%s", fullWide);
        size_t substituteLength = wcslen(substitute) * sizeof(WCHAR);
        size_t printLength = wcslen(fullWide) * sizeof(WCHAR);
        size_t dataSize = offsetof(MountPointReparseData, PathBuffer) +
                          substituteLength + sizeof(WCHAR) + printLength + sizeof(WCHAR);
        MountPointReparseData *buffer = calloc(1, dataSize);
        if (!buffer) return 1;
        buffer->ReparseTag = IO_REPARSE_TAG_MOUNT_POINT;
        buffer->ReparseDataLength = (USHORT)(dataSize - 8);
        buffer->SubstituteNameOffset = 0;
        buffer->SubstituteNameLength = (USHORT)substituteLength;
        buffer->PrintNameOffset = (USHORT)(substituteLength + sizeof(WCHAR));
        buffer->PrintNameLength = (USHORT)printLength;
        memcpy(buffer->PathBuffer, substitute, substituteLength);
        memcpy(buffer->PathBuffer + wcslen(substitute) + 1,
               fullWide, printLength);
        if (CreateDirectoryW(linkWide, NULL)) {
            HANDLE handle = CreateFileW(linkWide, GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                                        FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS,
                                        NULL);
            if (handle != INVALID_HANDLE_VALUE) {
                DWORD written = 0;
                result = DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, buffer,
                                         (DWORD)dataSize, NULL, 0, &written, NULL);
                CloseHandle(handle);
                if (!result) RemoveDirectoryW(linkWide);
            }
        }
        free(buffer);
    } else result = CreateSymbolicLinkA(link, target, directory ? SYMBOLIC_LINK_FLAG_DIRECTORY : 0);
    if (!result) return printWin32Error(NULL, link, GetLastError());
    printf("symbolic link created for %s <<===>> %s\n", link, target);
    return 0;
}


static ULONGLONG fileSize(const WIN32_FIND_DATAA *data) {
    return ((ULONGLONG)data->nFileSizeHigh << 32) | data->nFileSizeLow;
}

static void formatFileSize(char *out, size_t outSize, ULONGLONG value, bool commas) {
    char plain[32];
    snprintf(plain, sizeof(plain), "%llu", (unsigned long long)value);
    if (!commas) {
        snprintf(out, outSize, "%s", plain);
        return;
    }
    out[0] = '\0';
    size_t length = strlen(plain);
    for (size_t i = 0; i < length; i++) {
        if (i && (length - i) % 3 == 0) appendText(out, outSize, ",");
        char one[2] = {plain[i], '\0'};
        appendText(out, outSize, one);
    }
}

static int compareDirItems(const void *left, const void *right) {
    const WIN32_FIND_DATAA *a = &((const DirItem *)left)->data;
    const WIN32_FIND_DATAA *b = &((const DirItem *)right)->data;
    int result = 0;
    bool directories = false;
    for (const char *option = g_DirectorySort; *option && !result; option++) {
        switch (toupper((unsigned char)*option)) {
            case 'D': {
                bool aDirectory = (a->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                bool bDirectory = (b->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                result = bDirectory - aDirectory;
                directories = true;
                break;
            }
            case 'E':
                result = _stricmp(strrchr(a->cFileName, '.') ? strrchr(a->cFileName, '.') + 1 : "",
                                  strrchr(b->cFileName, '.') ? strrchr(b->cFileName, '.') + 1 : "");
                break;
            case 'S': {
                ULONGLONG aSize = fileSize(a), bSize = fileSize(b);
                result = aSize < bSize ? -1 : aSize != bSize;
                break;
            }
            case 'T': {
                const FILETIME *leftTime = g_DirectoryTime == 'C' ? &a->ftCreationTime :
                    g_DirectoryTime == 'A' ? &a->ftLastAccessTime : &a->ftLastWriteTime;
                const FILETIME *rightTime = g_DirectoryTime == 'C' ? &b->ftCreationTime :
                    g_DirectoryTime == 'A' ? &b->ftLastAccessTime : &b->ftLastWriteTime;
                result = CompareFileTime(leftTime, rightTime);
                break;
            }
            default:
                result = _stricmp(a->cFileName, b->cFileName);
                break;
        }
    }
    (void)directories;
    return g_DirectoryReverse ? -result : result;
}

static bool directoryAttributeMatches(DWORD attributes, const char *selection) {
    if (!selection || !*selection) return true;
    for (const char *p = selection; *p; p++) {
        bool negate = *p == '-';
        if (negate) p++;
        DWORD required = 0;
        switch (toupper((unsigned char)*p)) {
            case 'D': required = FILE_ATTRIBUTE_DIRECTORY; break;
            case 'R': required = FILE_ATTRIBUTE_READONLY; break;
            case 'H': required = FILE_ATTRIBUTE_HIDDEN; break;
            case 'A': required = FILE_ATTRIBUTE_ARCHIVE; break;
            case 'S': required = FILE_ATTRIBUTE_SYSTEM; break;
            case 'L': required = FILE_ATTRIBUTE_REPARSE_POINT; break;
            case 'I': required = FILE_ATTRIBUTE_NOT_CONTENT_INDEXED; break;
            default: continue;
        }
        bool present = (attributes & required) != 0;
        if (negate ? present : !present) return false;
    }
    return true;
}

static int printDirectory(ShellContext *ctx, const char *target, bool bare, bool wide,
                          bool recursive, bool lower, bool hidden, bool showOwner,
                          bool shortNames, bool paging, const char *attributeSelection,
                          int depth) {
    if (depth > MAX_RECURSION_DEPTH) return 0;
    char directory[MAX_PATH], absolute[MAX_PATH], mask[MAX_PATH], search[MAX_PATH];
    snprintf(directory, sizeof(directory), "%s", target);
    DWORD attributes = GetFileAttributesA(directory);
    if (attributes != INVALID_FILE_ATTRIBUTES && attributes & FILE_ATTRIBUTE_DIRECTORY) {
        snprintf(mask, sizeof(mask), "*");
    } else {
        getWildcardParts(directory, directory, sizeof(directory), mask, sizeof(mask));
    }
    if (!GetFullPathNameA(directory, sizeof(absolute), absolute, NULL))
        snprintf(absolute, sizeof(absolute), "%s", directory);
    makePath(search, sizeof(search), absolute, mask[0] ? mask : "*");
    WIN32_FIND_DATAA found;
    HANDLE handle = FindFirstFileA(search, &found);
    if (handle == INVALID_HANDLE_VALUE) {
        fprintf(stderr, "File Not Found\n");
        return 1;
    }
    int capacity = 128, count = 0;
    DirItem *items = calloc((size_t)capacity, sizeof(DirItem));
    do {
        if (isDotEntry(found.cFileName)) continue;
        if (!hidden && (found.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) continue;
        if (attributeSelection && *attributeSelection &&
            !directoryAttributeMatches(found.dwFileAttributes, attributeSelection)) continue;
        if (count == capacity) {
            capacity *= 2;
            items = realloc(items, (size_t)capacity * sizeof(DirItem));
        }
        items[count++].data = found;
    } while (FindNextFileA(handle, &found));
    FindClose(handle);
    qsort(items, (size_t)count, sizeof(DirItem), compareDirItems);
    if (!bare) {
        char volumeRoot[4] = {0};
        snprintf(volumeRoot, sizeof(volumeRoot), "%c:\\", absolute[0]);
        char volumeName[MAX_PATH] = {0};
        DWORD serial = 0;
        if (GetVolumeInformationA(volumeRoot, volumeName, sizeof(volumeName),
                                  &serial, NULL, NULL, NULL, 0) && volumeName[0])
            printf("\n Volume in drive %c is %s\n", volumeRoot[0], volumeName);
        else
            printf("\n Volume in drive %c has no label.\n", volumeRoot[0]);
        printf(" Volume Serial Number is %04X-%04X\n\n", HIWORD(serial), LOWORD(serial));
        printf(" Directory of %s\n\n", absolute);
    }
    long long bytes = 0, lineCount = 0;
    int fileCount = 0;
    for (int i = 0; i < count; i++) {
        WIN32_FIND_DATAA *entry = &items[i].data;
        if (lower) _strlwr_s(entry->cFileName, sizeof(entry->cFileName));
        if (bare) {
            if (recursive) printf("%s\\", absolute);
            printf("%s\n", entry->cFileName);
            continue;
        }
        FILETIME localFileTime;
        SYSTEMTIME local;
        const FILETIME *selectedTime = g_DirectoryTime == 'C' ? &entry->ftCreationTime :
            g_DirectoryTime == 'A' ? &entry->ftLastAccessTime : &entry->ftLastWriteTime;
        FileTimeToLocalFileTime(selectedTime, &localFileTime);
        FileTimeToSystemTime(&localFileTime, &local);
        if (wide) {
            printf("%-24s", entry->cFileName);
            if (++lineCount % 4 == 0) printf("\n");
        } else {
            int hour = local.wHour % 12;
            if (hour == 0) hour = 12;
            char sizeText[32] = "";
            if (!(entry->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                formatFileSize(sizeText, sizeof(sizeText), fileSize(entry), g_DirectoryThousands);
            char owner[MAX_PATH] = "";
            if (showOwner) {
                char full[MAX_PATH];
                makePath(full, sizeof(full), absolute, entry->cFileName);
                PSID ownerSid = NULL;
                PSECURITY_DESCRIPTOR security = NULL;
                if (GetNamedSecurityInfoA(full, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION,
                                          &ownerSid, NULL, NULL, NULL, &security) == ERROR_SUCCESS) {
                    char domain[MAX_PATH] = "";
                    DWORD nameSize = sizeof(owner), domainSize = sizeof(domain);
                    SID_NAME_USE use;
                    if (LookupAccountSidA(NULL, ownerSid, owner, &nameSize,
                                          domain, &domainSize, &use)) {
                        if (domain[0]) {
                            memmove(owner + domainSize + 1, owner, strlen(owner) + 1);
                            memcpy(owner, domain, domainSize);
                            owner[domainSize] = '\\';
                        }
                    }
                    LocalFree(security);
                }
            }
            printf("%02u/%02u/%04u  %02u:%02u %s ",
                   local.wMonth, local.wDay, local.wYear, hour, local.wMinute,
                   local.wHour < 12 ? "AM" : "PM");
            if (showOwner) printf("%-24s ", owner);
            printf("%14s %s%s\n",
                   sizeText,
                   entry->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? "<DIR>         " : "              ",
                   shortNames && entry->cAlternateFileName[0] ? entry->cAlternateFileName
                                                              : entry->cFileName);
        }
        if (!(entry->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) fileCount++;
        bytes += (long long)fileSize(entry);
        if (paging && lineCount > 22) {
            printf("Press any key to continue . . . ");
            getchar();
            lineCount = 0;
        }
    }
    if (wide && lineCount % 4) printf("\n");
    if (!bare) printf("              %d File(s) %14lld bytes\n", fileCount, bytes);
    free(items);
    if (recursive) {
        char childSearch[MAX_PATH];
        makePath(childSearch, sizeof(childSearch), absolute, "*");
        HANDLE directories = FindFirstFileA(childSearch, &found);
        if (directories != INVALID_HANDLE_VALUE) {
            do {
                if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
                    !(found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
                    !isDotEntry(found.cFileName)) {
                    char child[MAX_PATH], childTarget[MAX_PATH];
                    makePath(child, sizeof(child), absolute, found.cFileName);
                    makePath(childTarget, sizeof(childTarget), child, mask);
                    printDirectory(ctx, childTarget, bare, wide, true, lower, hidden,
                                   showOwner, shortNames, paging, attributeSelection,
                                   depth + 1);
                }
            } while (FindNextFileA(directories, &found));
            FindClose(directories);
        }
    }
    return 0;
}

int CmdDir(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Displays a list of files and subdirectories in a directory.\n\n"
               "DIR [drive:][path][filename] [/A[[:]attributes]] [/B] [/C] [/D] [/L] [/N]\n"
               "    [/O[[:]sortorder]] [/P] [/Q] [/R] [/S] [/T[[:]timefield]] [/W] [/X] [/4]\n");
        return 0;
    }
    bool bare = false, wide = false, recursive = false, lower = false;
    bool hidden = false, owner = false, shortNames = false, paging = false;
    const char *attributeSelection = NULL;
    snprintf(g_DirectorySort, sizeof(g_DirectorySort), "n");
    g_DirectoryReverse = false;
    g_DirectoryTime = 'W';
    g_DirectoryThousands = false;
    const char *target = ".";
    for (int i = 1; i < argc; i++) {
        if (_stricmp(argv[i], "/B") == 0) bare = true;
        else if (_stricmp(argv[i], "/C") == 0) g_DirectoryThousands = true;
        else if (_stricmp(argv[i], "/-C") == 0) g_DirectoryThousands = false;
        else if (_stricmp(argv[i], "/D") == 0) wide = true;
        else if (_stricmp(argv[i], "/L") == 0) lower = true;
        else if (_stricmp(argv[i], "/N") == 0) wide = false;
        else if (_stricmp(argv[i], "/Q") == 0) owner = true;
        else if (_stricmp(argv[i], "/R") == 0) (void)shortNames;
        else if (_stricmp(argv[i], "/S") == 0) recursive = true;
        else if (_stricmp(argv[i], "/W") == 0) wide = true;
        else if (_stricmp(argv[i], "/X") == 0) shortNames = true;
        else if (_stricmp(argv[i], "/P") == 0) paging = true;
        else if (_stricmp(argv[i], "/4") == 0) {
            wide = false;
        }
        else if (_strnicmp(argv[i], "/A", 2) == 0) {
            hidden = true;
            if (argv[i][2] == ':') attributeSelection = argv[i] + 3;
            else if (argv[i][2]) attributeSelection = argv[i] + 2;
            else attributeSelection = "RASH";
        }
        else if (_strnicmp(argv[i], "/O", 2) == 0) {
            const char *sort = argv[i] + 2;
            if (*sort == ':') sort++;
            if (*sort == '-') {
                g_DirectoryReverse = true;
                sort++;
            }
            if (*sort) snprintf(g_DirectorySort, sizeof(g_DirectorySort), "%s", sort);
        } else if (_strnicmp(argv[i], "/T", 2) == 0) {
            const char *field = argv[i] + 2;
            if (*field == ':') field++;
            if (_strnicmp(field, "C", 1) == 0 || _strnicmp(field, "A", 1) == 0 ||
                _strnicmp(field, "W", 1) == 0) g_DirectoryTime = (char)toupper((unsigned char)*field);
        }
        else target = argv[i];
    }
    return printDirectory(ctx, target, bare, wide, recursive, lower, hidden, owner,
                          shortNames, paging, attributeSelection, 0);
}

