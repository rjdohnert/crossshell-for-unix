#include "xsh_internal.h"
#include <conio.h>
#include <ctype.h>
#include <io.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int CmdWhere(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Displays the location of files that match the given pattern.\n\n"
               "WHERE [/R dir] [/Q] [/F] [/T] pattern ...\n");
        return 0;
    }
    const char *root = ".";
    bool recursive = false, quiet = false, quoted = false, time = false;
    int found = 0;
    for (int i = 1; i < argc; i++) {
        if (_stricmp(argv[i], "/R") == 0 && i + 1 < argc) {
            recursive = true;
            root = argv[++i];
        } else if (_stricmp(argv[i], "/Q") == 0) quiet = true;
        else if (_stricmp(argv[i], "/F") == 0) quoted = true;
        else if (_stricmp(argv[i], "/T") == 0) time = true;
        else {
            char pattern[MAX_PATH], resolved[MAX_PATH] = "";
            snprintf(pattern, sizeof(pattern), "%s", argv[i]);
            if (!recursive && SearchPathA(NULL, pattern, NULL, sizeof(resolved), resolved, NULL)) {
                if (!quiet) {
                    if (quoted) putchar('"');
                    fputs(resolved, stdout);
                    if (quoted) putchar('"');
                    putchar('\n');
                }
                found++;
                continue;
            }
            char roots[128][MAX_PATH];
            int rootCount = 1;
            snprintf(roots[0], sizeof(roots[0]), "%s", root);
            for (int rootIndex = 0; rootIndex < rootCount; rootIndex++) {
                char search[MAX_PATH];
                makePath(search, sizeof(search), roots[rootIndex], pattern);
                WIN32_FIND_DATAA data;
                HANDLE find = FindFirstFileA(search, &data);
                if (find != INVALID_HANDLE_VALUE) {
                    do {
                        char full[MAX_PATH];
                        makePath(full, sizeof(full), roots[rootIndex], data.cFileName);
                        if (!quiet) {
                            if (quoted) putchar('"');
                            fputs(full, stdout);
                            if (time) {
                                FILETIME local;
                                SYSTEMTIME modified;
                                FileTimeToLocalFileTime(&data.ftLastWriteTime, &local);
                                FileTimeToSystemTime(&local, &modified);
                                ULONGLONG bytes = ((ULONGLONG)data.nFileSizeHigh << 32) |
                                                  data.nFileSizeLow;
                                printf("  %llu  %02u/%02u/%04u  %02u:%02u",
                                       (unsigned long long)bytes, modified.wMonth, modified.wDay,
                                       modified.wYear, modified.wHour, modified.wMinute);
                            }
                            putchar('\n');
                        }
                        found++;
                    } while (FindNextFileA(find, &data));
                    FindClose(find);
                }
                if (recursive) {
                    char childrenPattern[MAX_PATH];
                    makePath(childrenPattern, sizeof(childrenPattern), roots[rootIndex], "*");
                    HANDLE children = FindFirstFileA(childrenPattern, &data);
                    if (children != INVALID_HANDLE_VALUE) {
                        do {
                            if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
                                (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
                                isDotEntry(data.cFileName)) continue;
                            if (rootCount < 128)
                                makePath(roots[rootCount++], sizeof(roots[0]),
                                         roots[rootIndex], data.cFileName);
                        } while (FindNextFileA(children, &data));
                        FindClose(children);
                    }
                }
            }
        }
    }
    if (!found && !quiet) printf("INFO: Could not find files for the given pattern(s).\n");
    return found ? 0 : 1;
}

int CmdChoice(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Allows the user to select a character.\n\n"
               "CHOICE [/C choices] [/N] [/CS] [/T timeout /D choice] [/M text]\n");
        return 0;
    }
    const char *choices = "YN", *message = NULL;
    char defaultChoice = 0;
    int timeout = 0;
    bool showChoices = true, caseSensitive = false;
    for (int i = 1; i < argc; i++) {
        if (_stricmp(argv[i], "/C") == 0 && i + 1 < argc) choices = argv[++i];
        else if (_stricmp(argv[i], "/N") == 0) showChoices = false;
        else if (_stricmp(argv[i], "/CS") == 0) caseSensitive = true;
        else if (_stricmp(argv[i], "/T") == 0 && i + 1 < argc) timeout = atoi(argv[++i]);
        else if (_stricmp(argv[i], "/D") == 0 && i + 1 < argc) defaultChoice = argv[++i][0];
        else if (_stricmp(argv[i], "/M") == 0 && i + 1 < argc) message = argv[++i];
        else return printSyntaxError("CHOICE");
    }
    if (message) fputs(message, stdout);
    if (showChoices) {
        putchar('[');
        for (const char *choice = choices; *choice; choice++) {
            if (choice != choices) putchar(',');
            putchar(*choice);
        }
        printf("]?");
    }
    fflush(stdout);
    DWORD start = GetTickCount();
    for (;;) {
        if (_kbhit()) {
            int selected = _getch();
            for (const char *choice = choices; *choice; choice++) {
                bool match = caseSensitive ? selected == *choice
                    : toupper(selected) == toupper((unsigned char)*choice);
                if (match) {
                    printf("%c\n", selected);
                    return (int)(choice - choices) + 1;
                }
            }
            Beep(500, 30);
        }
        if (timeout && GetTickCount() - start >= (DWORD)timeout * 1000) break;
        Sleep(20);
    }
    putchar('\n');
    for (const char *choice = choices; *choice; choice++)
        if ((caseSensitive && defaultChoice == *choice) ||
            (!caseSensitive && toupper(defaultChoice) == toupper((unsigned char)*choice)))
            return (int)(choice - choices) + 1;
    return 0;
}

static bool textContains(const char *line, const char *pattern, bool insensitive) {
    return insensitive ? StrStrIA(line, pattern) != NULL : strstr(line, pattern) != NULL;
}

int CmdFind(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Searches for a text string in a file or files.\n\n"
               "FIND [/V] [/C] [/N] [/I] [/OFF[LINE]] \"string\" [files ...]\n");
        return 0;
    }
    bool invert = false, countOnly = false, numbers = false, insensitive = false;
    const char *pattern = NULL;
    int firstFile = argc;
    for (int i = 1; i < argc; i++) {
        if (_stricmp(argv[i], "/V") == 0) invert = true;
        else if (_stricmp(argv[i], "/C") == 0) countOnly = true;
        else if (_stricmp(argv[i], "/N") == 0) numbers = true;
        else if (_stricmp(argv[i], "/I") == 0) insensitive = true;
        else if (_stricmp(argv[i], "/OFF") == 0 ||
                 _stricmp(argv[i], "/OFFLINE") == 0) continue;
        else if (!pattern) pattern = argv[i];
        else {
            firstFile = i;
            break;
        }
    }
    if (!pattern) return printSyntaxError("FIND");
    int total = 0;
    bool useStdin = firstFile >= argc;
    for (int source = firstFile; useStdin || source < argc; source++) {
        FILE *file = stdin;
        if (!useStdin && fopen_s(&file, argv[source], "r") != 0) continue;
        char line[MAX_INPUT_BUFFER];
        int lineNumber = 0, fileCount = 0;
        if (!useStdin && !countOnly) printf("---------- %s\n", argv[source]);
        while (fgets(line, sizeof(line), file)) {
            lineNumber++;
            bool match = textContains(line, pattern, insensitive);
            if (invert) match = !match;
            if (!match) continue;
            fileCount++;
            total++;
            if (!countOnly) {
                if (numbers) printf("[%d]", lineNumber);
                fputs(line, stdout);
            }
        }
        if (countOnly) printf("%d\n", fileCount);
        if (file != stdin) fclose(file);
        if (useStdin) break;
    }
    return total ? 0 : 1;
}

typedef struct SearchFileList {
    char files[MAX_BATCH_LINES][MAX_PATH];
    int count;
} SearchFileList;

static void collectSearchFilesDepth(const char *root, const char *pattern, bool recursive,
                                    SearchFileList *list, int depth) {
    if (depth > MAX_RECURSION_DEPTH) return;
    char search[MAX_PATH], childPattern[MAX_PATH];
    makePath(search, sizeof(search), root, pattern);
    WIN32_FIND_DATAA data;
    HANDLE find = FindFirstFileA(search, &data);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            if (isDotEntry(data.cFileName) ||
                (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            if (list->count < MAX_BATCH_LINES)
                makePath(list->files[list->count++], MAX_PATH, root, data.cFileName);
        } while (FindNextFileA(find, &data));
        FindClose(find);
    }
    if (!recursive) return;
    makePath(childPattern, sizeof(childPattern), root, "*");
    find = FindFirstFileA(childPattern, &data);
    if (find == INVALID_HANDLE_VALUE) return;
    do {
        if (isDotEntry(data.cFileName) ||
            !(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
        char child[MAX_PATH];
        makePath(child, sizeof(child), root, data.cFileName);
        collectSearchFilesDepth(child, pattern, true, list, depth + 1);
    } while (FindNextFileA(find, &data));
    FindClose(find);
}

static void collectSearchFiles(const char *root, const char *pattern, bool recursive,
                               SearchFileList *list) {
    collectSearchFilesDepth(root, pattern, recursive, list, 0);
}

int CmdFindstr(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Searches for strings in files.\n\n"
               "FINDSTR [/B] [/E] [/L|/R] [/S] [/I] [/X] [/V] [/N] [/M] [/O] [/P]\n"
               "        [/C:string] strings [files ...]\n");
        return 0;
    }
    bool beginning = false, ending = false, literal = false, regex = false;
    bool recursive = false, insensitive = false, exact = false, invert = false;
    bool numbers = false, offsets = false, namesOnly = false, skipBinary = false;
    char patterns[MAX_ARGS][MAX_PATH];
    int patternCount = 0, fileStart = argc;
    for (int i = 1; i < argc; i++) {
        if (_stricmp(argv[i], "/B") == 0) beginning = true;
        else if (_stricmp(argv[i], "/E") == 0) ending = true;
        else if (_stricmp(argv[i], "/L") == 0) literal = true;
        else if (_stricmp(argv[i], "/R") == 0) regex = true;
        else if (_stricmp(argv[i], "/S") == 0) recursive = true;
        else if (_stricmp(argv[i], "/I") == 0) insensitive = true;
        else if (_stricmp(argv[i], "/X") == 0) exact = true;
        else if (_stricmp(argv[i], "/V") == 0) invert = true;
        else if (_stricmp(argv[i], "/N") == 0) numbers = true;
        else if (_stricmp(argv[i], "/O") == 0) offsets = true;
        else if (_stricmp(argv[i], "/M") == 0) namesOnly = true;
        else if (_stricmp(argv[i], "/P") == 0) skipBinary = true;
        else if (_strnicmp(argv[i], "/C:", 3) == 0)
            snprintf(patterns[patternCount++], MAX_PATH, "%s", argv[i] + 3);
        else if (argv[i][0] == '/') return printSyntaxError("FINDSTR");
        else if (!patternCount) {
            char *copy = _strdup(argv[i]), *context = NULL;
            for (char *token = strtok_s(copy, " ", &context); token;
                 token = strtok_s(NULL, " ", &context))
                snprintf(patterns[patternCount++], MAX_PATH, "%s", token);
            free(copy);
        } else {
            fileStart = i;
            break;
        }
    }
    if (!patternCount) return printSyntaxError("FINDSTR");
    int total = 0;
    bool useStdin = fileStart >= argc;
    SearchFileList *fileList = calloc(1, sizeof(SearchFileList));
    if (!fileList) return 1;
    for (int source = fileStart; source < argc; source++) {
        char directory[MAX_PATH], mask[MAX_PATH];
        getWildcardParts(argv[source], directory, sizeof(directory),
                         mask, sizeof(mask));
        if (!mask[0]) snprintf(mask, sizeof(mask), "*");
        collectSearchFiles(directory, mask, recursive, fileList);
        if (recursive && fileList->count == 0 &&
            GetFileAttributesA(argv[source]) != INVALID_FILE_ATTRIBUTES) {
            snprintf(fileList->files[fileList->count++], MAX_PATH, "%s", argv[source]);
        }
    }
    for (int source = 0; useStdin || source < fileList->count; source++) {
        FILE *file = stdin;
        const char *fileName = useStdin ? NULL : fileList->files[source];
        if (!useStdin && fopen_s(&file, fileName, "rb") != 0) continue;
        char line[MAX_INPUT_BUFFER];
        int lineNumber = 0;
        long offset = 0;
        bool fileMatched = false;
        while (fgets(line, sizeof(line), file)) {
            lineNumber++;
            if (skipBinary && memchr(line, '\0', strnlen_s(line, sizeof(line)))) continue;
            char normalized[MAX_INPUT_BUFFER];
            snprintf(normalized, sizeof(normalized), "%s", line);
            normalized[strcspn(normalized, "\r\n")] = '\0';
            bool match = false;
            for (int i = 0; i < patternCount && !match; i++) {
                bool candidate;
                if (regex && !literal) {
                    char captures[32][MAX_PATH];
                    int count = 0;
                    candidate = regexSearchMatch(patterns[i], normalized, captures, &count);
                } else candidate = textContains(normalized, patterns[i], insensitive);
                if (beginning)
                    candidate = insensitive
                        ? _strnicmp(normalized, patterns[i], strlen(patterns[i])) == 0
                        : strncmp(normalized, patterns[i], strlen(patterns[i])) == 0;
                if (ending && strlen(normalized) >= strlen(patterns[i]))
                    candidate = insensitive
                        ? _stricmp(normalized + strlen(normalized) - strlen(patterns[i]),
                                   patterns[i]) == 0
                        : strcmp(normalized + strlen(normalized) - strlen(patterns[i]),
                                 patterns[i]) == 0;
                if (exact)
                    candidate = insensitive ? _stricmp(normalized, patterns[i]) == 0
                                           : strcmp(normalized, patterns[i]) == 0;
                match = candidate;
            }
            if (invert) match = !match;
            if (!match) {
                offset += (long)strlen(line);
                continue;
            }
            total++;
            fileMatched = true;
            if (!namesOnly) {
                if (!useStdin) printf("%s:", fileName);
                if (numbers) printf("%d:", lineNumber);
                if (offsets) printf("%ld:", offset);
                fputs(line, stdout);
            }
            offset += (long)strlen(line);
        }
        if (namesOnly && fileMatched && !useStdin) printf("%s\n", fileName);
        if (file != stdin) fclose(file);
        if (useStdin) break;
    }
    free(fileList);
    return total ? 0 : 1;
}

int CmdMore(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Displays output one screen at a time.\n\n"
               "MORE [/E [/C] [/P] [/S] [/Tn] [+n]] < [drive:][path]filename\n");
        return 0;
    }
    int pageSize = 23, filesStart = 1, skipLines = 0, tabWidth = 8;
    bool clear = false, formFeed = false, expandTabs = false;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '+' && isdigit((unsigned char)argv[i][1]))
            skipLines = atoi(argv[i] + 1), filesStart = i + 1;
        else if (_stricmp(argv[i], "/C") == 0) clear = true;
        else if (_stricmp(argv[i], "/P") == 0) formFeed = true;
        else if (_stricmp(argv[i], "/S") == 0) pageSize = 0;
        else if (_strnicmp(argv[i], "/T", 2) == 0) {
            expandTabs = true;
            if (argv[i][2]) tabWidth = atoi(argv[i] + 2);
            if (tabWidth < 1) tabWidth = 8;
        }
        else if (_stricmp(argv[i], "/E") == 0) continue;
        else if (argv[i][0] == '/') return printSyntaxError("MORE");
    }
    int lineCount = 0;
    for (int source = filesStart; source < argc || (filesStart >= argc && source == filesStart); source++) {
        FILE *file = stdin;
        if (filesStart < argc && fopen_s(&file, argv[source], "r") != 0) continue;
        char line[MAX_INPUT_BUFFER];
        while (fgets(line, sizeof(line), file)) {
            if (skipLines > 0) {
                skipLines--;
                continue;
            }
            if (formFeed && line[0] == '\f') {
                clearConsole();
                lineCount = 0;
                continue;
            }
            if (expandTabs) {
                int column = 0;
                for (char *p = line; *p; p++) {
                    if (*p == '\t') {
                        int spaces = tabWidth - (column % tabWidth);
                        while (spaces--) {
                            putchar(' ');
                            column++;
                        }
                    } else {
                        putchar(*p);
                        if (*p != '\r' && *p != '\n') column++;
                    }
                }
            } else fputs(line, stdout);
            lineCount++;
            if (pageSize && lineCount >= pageSize && _isatty(_fileno(stdin))) {
                fputs("-- More --", stdout);
                fflush(stdout);
                _getch();
                putchar('\n');
                lineCount = 0;
                if (clear) clearConsole();
            }
        }
        if (file != stdin) fclose(file);
        if (filesStart >= argc) break;
    }
    return 0;
}

int CmdSort(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Sorts input.\n\nSORT [/R] [/+n] [/M n] [/L n] [filename]\n");
        return 0;
    }
    bool reverse = false, insensitive = false, unique = false;
    int column = 1;
    const char *fileName = NULL;
    for (int i = 1; i < argc; i++) {
        if (_stricmp(argv[i], "/R") == 0) reverse = true;
        else if (_stricmp(argv[i], "/L") == 0) insensitive = true;
        else if (_stricmp(argv[i], "/U") == 0) unique = true;
        else if (_stricmp(argv[i], "/M") == 0 && i + 1 < argc) i++;
        else if (_stricmp(argv[i], "/L") == 0 && i + 1 < argc &&
                 isdigit((unsigned char)argv[i + 1][0])) i++;
        else if (argv[i][0] == '+' && isdigit((unsigned char)argv[i][1])) column = atoi(argv[i] + 1);
        else if (argv[i][0] == '/') return printSyntaxError("SORT");
        else if (!fileName) fileName = argv[i];
        else return printSyntaxError("SORT");
    }
    FILE *file = stdin;
    if (fileName && fopen_s(&file, fileName, "r") != 0) return 1;
    char **lines = calloc(4096, sizeof(char *));
    if (!lines) return 1;
    int capacity = 4096, count = 0;
    char buffer[MAX_INPUT_BUFFER];
    while (fgets(buffer, sizeof(buffer), file)) {
        buffer[strcspn(buffer, "\r\n")] = '\0';
        if (count == capacity) {
            capacity *= 2;
            char **newLines = realloc(lines, (size_t)capacity * sizeof(char *));
            if (!newLines) {
                for (int i = 0; i < count; i++) free(lines[i]);
                free(lines);
                if (file != stdin) fclose(file);
                return 1;
            }
            lines = newLines;
        }
        lines[count] = _strdup(buffer);
        if (!lines[count]) {
            for (int i = 0; i < count; i++) free(lines[i]);
            free(lines);
            if (file != stdin) fclose(file);
            return 1;
        }
        count++;
    }
    if (file != stdin) fclose(file);
    for (int i = 0; i < count - 1; i++)
        for (int j = i + 1; j < count; j++) {
            const char *left = lines[i] + (column - 1 < (int)strlen(lines[i]) ? column - 1 : strlen(lines[i]));
            const char *right = lines[j] + (column - 1 < (int)strlen(lines[j]) ? column - 1 : strlen(lines[j]));
            int comparison = insensitive ? _stricmp(left, right) : strcmp(left, right);
            if (reverse ? comparison < 0 : comparison > 0) {
                char *swap = lines[i]; lines[i] = lines[j]; lines[j] = swap;
            }
        }
    for (int i = 0; i < count; i++) {
        if (!unique || i == 0 || strcmp(lines[i], lines[i - 1]) != 0)
            printf("%s\n", lines[i]);
        free(lines[i]);
    }
    free(lines);
    return 0;
}

int CmdComp(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Compares the contents of two files or sets of files.\n\n"
               "COMP [data1] [data2] [/D] [/A] [/L] [/N=number] [/C] [/OFF[LINE]]\n");
        return 0;
    }
    const char *first = NULL, *second = NULL;
    bool decimal = false, ascii = false, lineNumbers = false, caseInsensitive = false;
    DWORD limit = 0xFFFFFFFF;
    for (int i = 1; i < argc; i++) {
        if (_stricmp(argv[i], "/D") == 0) decimal = true;
        else if (_stricmp(argv[i], "/A") == 0) ascii = true;
        else if (_stricmp(argv[i], "/L") == 0) lineNumbers = true;
        else if (_stricmp(argv[i], "/C") == 0) caseInsensitive = true;
        else if (_strnicmp(argv[i], "/N=", 3) == 0) limit = (DWORD)strtoul(argv[i] + 3, NULL, 10);
        else if (!first) first = argv[i];
        else second = argv[i];
    }
    if (!first || !second) return printSyntaxError("COMP");
    BYTE *left = NULL, *right = NULL;
    DWORD leftSize = 0, rightSize = 0;
    if (!readFileBytes(first, &left, &leftSize) || !readFileBytes(second, &right, &rightSize)) {
        free(left); free(right);
        return 2;
    }
    DWORD maximum = leftSize < rightSize ? leftSize : rightSize;
    if (limit < maximum) maximum = limit;
    int differences = 0;
    for (DWORD i = 0; i < maximum; i++) {
        BYTE a = left[i], b = right[i];
        if (caseInsensitive) {
            a = (BYTE)toupper(a);
            b = (BYTE)toupper(b);
        }
        if (a == b) continue;
        if (differences < 10 || lineNumbers) {
            if (ascii) printf("Compare error at OFFSET %lu\nfile1 = %c file2 = %c\n", i, a, b);
            else if (decimal) printf("Compare error at OFFSET %lu\n%u <> %u\n", i, a, b);
            else printf("Compare error at OFFSET %lX\n%02X <> %02X\n", i, a, b);
        }
        differences++;
    }
    if (maximum < leftSize || maximum < rightSize) differences++;
    free(left); free(right);
    if (differences) {
        printf("%d error(s) found.\n", differences);
        return 1;
    }
    printf("Files compare OK\n");
    return 0;
}

int CmdFc(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Compares two files or sets of files and displays the differences.\n\n"
               "FC [/A] [/B] [/C] [/L] [/N] [/T] [/U] [/W] file1 file2\n");
        return 0;
    }
    bool binary = false, insensitive = false, showNumbers = false;
    const char *first = NULL, *second = NULL;
    for (int i = 1; i < argc; i++) {
        if (_stricmp(argv[i], "/B") == 0) binary = true;
        else if (_stricmp(argv[i], "/C") == 0) insensitive = true;
        else if (_stricmp(argv[i], "/N") == 0) showNumbers = true;
        else if (_stricmp(argv[i], "/L") == 0 || _stricmp(argv[i], "/A") == 0 ||
                 _stricmp(argv[i], "/W") == 0 || _stricmp(argv[i], "/T") == 0 ||
                 _stricmp(argv[i], "/U") == 0) continue;
        else if (!first) first = argv[i];
        else second = argv[i];
    }
    if (!first || !second) return printSyntaxError("FC");
    if (binary) return CmdComp(ctx, 4, (char *[]){"comp", (char *)first, (char *)second, "/D", NULL}, raw);
    FILE *left = NULL, *right = NULL;
    if (fopen_s(&left, first, "r") != 0 || fopen_s(&right, second, "r") != 0) return 2;
    char firstLine[MAX_INPUT_BUFFER], secondLine[MAX_INPUT_BUFFER];
    int line = 0, differences = 0;
    while (true) {
        char *a = fgets(firstLine, sizeof(firstLine), left);
        char *b = fgets(secondLine, sizeof(secondLine), right);
        line++;
        if (!a && !b) break;
        bool equal = a && b && (insensitive ? _stricmp(a, b) == 0 : strcmp(a, b) == 0);
        if (!equal) {
            printf("***** %s\n", first);
            if (showNumbers) printf("%d:", line);
            fputs(a ? a : "<missing>\n", stdout);
            printf("***** %s\n", second);
            if (showNumbers) printf("%d:", line);
            fputs(b ? b : "<missing>\n", stdout);
            differences++;
        }
    }
    fclose(left); fclose(right);
    return differences ? 1 : 0;
}


int CmdType(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Displays the contents of text files.\n\nTYPE [drive:][path]filename\n");
        return 0;
    }
    if (argc < 2) return printSyntaxError("TYPE");
    int exitCode = 0;
    for (int i = 1; i < argc; i++) {
        FILE *file = NULL;
        if (openFileUtf8(&file, argv[i], "rb") != 0) {
            fprintf(stderr, "The system cannot find the file specified.\n");
            exitCode = 1;
            continue;
        }
        char buffer[8192];
        size_t length;
        while ((length = fread(buffer, 1, sizeof(buffer), file)) > 0)
            fwrite(buffer, 1, length, stdout);
        fclose(file);
    }
    return exitCode;
}

