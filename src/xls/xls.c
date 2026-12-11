/**
 * xls - Extended ls for Windows NT
 * A fully functional, Object-Oriented Extended Directory Lister.
 *
 * Copyright (C) 2026 PC/OpenSystems LLC.
 * All Rights Reserved
 *
 * Licensed under the terms of the BSD 3-Clause License.
 * 
 */

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <wchar.h>
#include <fcntl.h>
#include <io.h>

#define XLS_VERSION L"2.2.0"
#define MAX_PATH_EXT 32768

/* ========================================================================= */
/* 1. CLI OPTIONS CLASS                                                      */
/* ========================================================================= */

typedef enum {
    SORT_NAME,
    SORT_EXT,
    SORT_SIZE,
    SORT_DATE
} SortCriteria;

typedef struct CliOptions {
    bool showAll;         /* -a, --all (show hidden/system) */
    bool longListing;     /* -l, --long */
    bool showClusters;    /* -c, --clusters  */
    bool recursive;       /* -R, --recursive */
    bool humanReadable;   /* -h, --human-readable */
    bool reverseSort;     /* -r, --reverse */
    bool noColor;         /* -n, --no-color */
    bool showHelp;        /* -H, --help */
    bool rawSizes;        /* -b, --bytes */
    SortCriteria sortBy;  /* -s, --sort <name|ext|size|date> */
    wchar_t targetPath[MAX_PATH_EXT];
    bool pathSpecified;

    /* Member Methods */
    bool (*Parse)(struct CliOptions* this, int argc, wchar_t** argv);
    void (*PrintHelp)(const struct CliOptions* this);
} CliOptions;

static void CliOptions_PrintHelp(const CliOptions* this) {
    (void)this;
    wprintf(
        L"NAME\n"
        L"    xls - Extended ls for Windows\n\n"
        L"SYNOPSIS\n"
        L"    xls [OPTIONS...] [PATH]\n\n"
        L"DESCRIPTION\n"
        L"    xls reproduces the extended file telemetry for Windows NT filesystem.\n"
        L"    Displays raw file sizes alongside on-disk allocation metadata and volume usage.\n"
        L"    Compressed and sparse files are measured using Windows allocation metadata.\n\n"
        L"OPTIONS\n"
        L"    -a, --all\n"
        L"        Include hidden and system files (hidden by default).\n"
        L"    -l, --long\n"
        L"        Full extended listing (timestamps, allocations, attributes, names).\n"
        L"    -c, --clusters\n"
        L"        Display cluster-equivalents estimated from on-disk allocation.\n"
        L"    -s, --sort <name|ext|size|date>\n"
        L"        Sort entries by criteria. Default is 'name'.\n"
        L"    -r, --reverse\n"
        L"        Reverse order while sorting.\n"
        L"    -h, --human-readable\n"
        L"        Display capacities with unit suffixes (B, KB, MB, GB, TB).\n"
        L"    -b, --bytes\n"
        L"        Display raw byte counts (default).\n"
        L"    -V, --version\n"
        L"        Display version information and exit.\n"
        L"    -R, --recursive\n"
        L"        Reparse-point directories are listed but never followed.\n"
        L"    -n, --no-color\n"
        L"        Disable ANSI terminal coloring.\n"
        L"    -H, --help\n"
        L"        Display this manual and exit.\n\n"
        L"Only one path operand is supported. Additional operands are rejected.\n\n"
        L"NTFS ATTRIBUTE FLAGS\n"
        L"    R = Read-Only      A = Archive         C = Compressed\n"
        L"    H = Hidden         D = Directory       E = Encrypted\n"
        L"    S = System         P = Sparse          L = Reparse/Link\n\n"
        L"EXAMPLES\n"
        L"    xls -l -c C:\\Windows\n"
        L"    xls -l -s size -r -h\n"
        L"    xls -R -a -l\n"
    );
}

static bool CliOptions_Parse(CliOptions* this, int argc, wchar_t** argv) {
    bool positionalOnly = false;
    for (int i = 1; i < argc; ++i) {
        wchar_t* arg = argv[i];

        if (!positionalOnly && wcscmp(arg, L"--") == 0) {
            positionalOnly = true;
        } else if (!positionalOnly && (wcscmp(arg, L"-H") == 0 || wcscmp(arg, L"--help") == 0)) {
            this->showHelp = true;
            return true;
        } else if (!positionalOnly && (wcscmp(arg, L"-V") == 0 || wcscmp(arg, L"--version") == 0)) {
            wprintf(L"xls version %ls\n", XLS_VERSION);
            wprintf(L"Copyright (C) 2026 PC/OpenSystems LLC.\n");
            exit(EXIT_SUCCESS);
        } else if (!positionalOnly && (wcscmp(arg, L"-a") == 0 || wcscmp(arg, L"--all") == 0)) {
            this->showAll = true;
        } else if (!positionalOnly && (wcscmp(arg, L"-l") == 0 || wcscmp(arg, L"--long") == 0)) {
            this->longListing = true;
        } else if (!positionalOnly && (wcscmp(arg, L"-c") == 0 || wcscmp(arg, L"--clusters") == 0)) {
            this->showClusters = true;
            this->longListing = true;
        } else if (!positionalOnly && (wcscmp(arg, L"-R") == 0 || wcscmp(arg, L"--recursive") == 0)) {
            this->recursive = true;
        } else if (!positionalOnly && (wcscmp(arg, L"-r") == 0 || wcscmp(arg, L"--reverse") == 0)) {
            this->reverseSort = true;
        } else if (!positionalOnly && (wcscmp(arg, L"-h") == 0 || wcscmp(arg, L"--human-readable") == 0)) {
            this->humanReadable = true;
            this->rawSizes = false;
        } else if (!positionalOnly && (wcscmp(arg, L"-b") == 0 || wcscmp(arg, L"--bytes") == 0)) {
            this->humanReadable = false;
            this->rawSizes = true;
        } else if (!positionalOnly && arg[0] == L'-' && arg[1] != L'-' && arg[1] != L'\0') {
            bool validGroup = true;
            for (const wchar_t* flag = arg + 1; *flag; ++flag) {
                switch (*flag) {
                case L'a': this->showAll = true; break;
                case L'l': this->longListing = true; break;
                case L'c': this->showClusters = true; this->longListing = true; break;
                case L'R': this->recursive = true; break;
                case L'r': this->reverseSort = true; break;
                case L'h': this->humanReadable = true; this->rawSizes = false; break;
                case L'b': this->humanReadable = false; this->rawSizes = true; break;
                case L'n': this->noColor = true; break;
                default: validGroup = false; break;
                }
                if (!validGroup) break;
            }
            if (!validGroup) {
                fwprintf(stderr, L"xls: Unknown option '%ls'. Try 'xls -H' for help.\n", arg);
                return false;
            }
        } else if (!positionalOnly && (wcscmp(arg, L"-n") == 0 || wcscmp(arg, L"--no-color") == 0)) {
            this->noColor = true;
        } else if (!positionalOnly && (wcscmp(arg, L"-s") == 0 || wcscmp(arg, L"--sort") == 0)) {
            if (i + 1 < argc) {
                wchar_t* criteria = argv[++i];
                if (_wcsicmp(criteria, L"name") == 0)      this->sortBy = SORT_NAME;
                else if (_wcsicmp(criteria, L"ext") == 0)  this->sortBy = SORT_EXT;
                else if (_wcsicmp(criteria, L"size") == 0) this->sortBy = SORT_SIZE;
                else if (_wcsicmp(criteria, L"date") == 0) this->sortBy = SORT_DATE;
                else {
                    fwprintf(stderr, L"xls: Invalid sort criteria '%ls'.\n", criteria);
                    return false;
                }
            } else {
                fwprintf(stderr, L"xls: Option '%ls' requires an argument.\n", arg);
                return false;
            }
        } else if (!positionalOnly && arg[0] == L'-') {
            fwprintf(stderr, L"xls: Unknown option '%ls'. Try 'xls -H' for help.\n", arg);
            return false;
        } else {
            if (this->pathSpecified) {
                fwprintf(stderr, L"xls: Multiple path operands are not supported: '%ls'.\n", arg);
                return false;
            }
            if (wcslen(arg) >= MAX_PATH_EXT) {
                fwprintf(stderr, L"xls: Path operand is too long.\n");
                return false;
            }
            wcscpy_s(this->targetPath, MAX_PATH_EXT, arg);
            this->pathSpecified = true;
        }
    }
    return true;
}

CliOptions* CliOptions_Create(void) {
    CliOptions* obj = (CliOptions*)calloc(1, sizeof(CliOptions));
    if (!obj) return NULL;
    obj->sortBy = SORT_NAME;
    obj->rawSizes = true;
    wcscpy_s(obj->targetPath, MAX_PATH_EXT, L".");
    obj->Parse = CliOptions_Parse;
    obj->PrintHelp = CliOptions_PrintHelp;
    return obj;
}

void CliOptions_Destroy(CliOptions* this) {
    if (this) free(this);
}

/* ========================================================================= */
/* 2. VOLUME TELEMETRY CLASS                                                 */
/* ========================================================================= */

typedef struct VolumeInfo {
    wchar_t rootPath[MAX_PATH_EXT];
    wchar_t volumeLabel[MAX_PATH];
    wchar_t fileSystem[MAX_PATH];
    DWORD serialNumber;
    DWORD sectorsPerCluster;
    DWORD bytesPerSector;
    uint64_t clusterSize;
    uint64_t freeBytes;
    uint64_t totalBytes;

    /* Member Methods */
    bool (*Query)(struct VolumeInfo* this, const wchar_t* path);
} VolumeInfo;

static bool VolumeInfo_Query(VolumeInfo* this, const wchar_t* path) {
    wchar_t fullPath[MAX_PATH_EXT];
    DWORD fullPathLength = GetFullPathNameW(path, MAX_PATH_EXT, fullPath, NULL);
    if (!fullPathLength || fullPathLength >= MAX_PATH_EXT) {
        if (fullPathLength >= MAX_PATH_EXT) SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return false;
    }

    if (!GetVolumePathNameW(fullPath, this->rootPath, MAX_PATH_EXT)) {
        return false;
    }

    if (!GetVolumeInformationW(
        this->rootPath,
        this->volumeLabel, MAX_PATH,
        &this->serialNumber,
        NULL, NULL,
        this->fileSystem, MAX_PATH
    )) {
        return false;
    }

    DWORD freeClusters, totalClusters;
    if (!GetDiskFreeSpaceW(this->rootPath,
                           &this->sectorsPerCluster,
                           &this->bytesPerSector,
                           &freeClusters,
                           &totalClusters)) {
        return false;
    }
    (void)freeClusters;
    (void)totalClusters;
    this->clusterSize = (uint64_t)this->sectorsPerCluster * this->bytesPerSector;
    if (this->clusterSize == 0) {
        SetLastError(ERROR_INVALID_DATA);
        return false;
    }

    ULARGE_INTEGER availableBytes, totalBytes, freeBytes;
    if (!GetDiskFreeSpaceExW(this->rootPath, &availableBytes, &totalBytes, &freeBytes)) {
        return false;
    }
    this->freeBytes = freeBytes.QuadPart;
    this->totalBytes = totalBytes.QuadPart;
    return true;
}

VolumeInfo* VolumeInfo_Create(void) {
    VolumeInfo* obj = (VolumeInfo*)calloc(1, sizeof(VolumeInfo));
    if (!obj) return NULL;
    obj->Query = VolumeInfo_Query;
    return obj;
}

void VolumeInfo_Destroy(VolumeInfo* this) {
    if (this) free(this);
}

/* ========================================================================= */
/* 3. FILE ENTRY CLASS                                                       */
/* ========================================================================= */

typedef struct FileEntry {
    wchar_t name[MAX_PATH];
    wchar_t ext[32];
    uint64_t size;
    uint64_t allocatedSize;
    uint64_t clusterCount;
    DWORD attributes;
    FILETIME writeTime;
    SYSTEMTIME writeTimeLocal;
    bool isDirectory;

    /* Member Methods */
    void (*GetAttributeString)(const struct FileEntry* this, wchar_t* outBuf, size_t maxLen);
    void (*FormatSize)(uint64_t bytes, bool human, wchar_t* outBuf, size_t maxLen);
} FileEntry;

static void FileEntry_GetAttributeString(const FileEntry* this, wchar_t* outBuf, size_t maxLen) {
    /* NTFS: R H S A D C E L */
    swprintf_s(outBuf, maxLen, L"%c%c%c%c%c%c%c%c%c",
        (this->attributes & FILE_ATTRIBUTE_READONLY)   ? L'R' : L'.',
        (this->attributes & FILE_ATTRIBUTE_HIDDEN)     ? L'H' : L'.',
        (this->attributes & FILE_ATTRIBUTE_SYSTEM)     ? L'S' : L'.',
        (this->attributes & FILE_ATTRIBUTE_ARCHIVE)    ? L'A' : L'.',
        (this->attributes & FILE_ATTRIBUTE_DIRECTORY)  ? L'D' : L'.',
        (this->attributes & FILE_ATTRIBUTE_COMPRESSED) ? L'C' : L'.',
        (this->attributes & FILE_ATTRIBUTE_ENCRYPTED)  ? L'E' : L'.',
        (this->attributes & FILE_ATTRIBUTE_SPARSE_FILE) ? L'P' : L'.',
        (this->attributes & FILE_ATTRIBUTE_REPARSE_POINT) ? L'L' : L'.'
    );
}

static void FileEntry_FormatSize(uint64_t bytes, bool human, wchar_t* outBuf, size_t maxLen) {
    if (!human) {
        swprintf_s(outBuf, maxLen, L"%llu", (unsigned long long)bytes);
        return;
    }
    const wchar_t* units[] = { L"B", L"KB", L"MB", L"GB", L"TB" };
    int idx = 0;
    double dBytes = (double)bytes;
    while (dBytes >= 1024.0 && idx < 4) {
        dBytes /= 1024.0;
        idx++;
    }
    if (idx == 0) {
        swprintf_s(outBuf, maxLen, L"%llu B", bytes);
    } else {
        swprintf_s(outBuf, maxLen, L"%.1f %ls", dBytes, units[idx]);
    }
}

static bool QueryOnDiskAllocation(const wchar_t* path, uint64_t* allocation, DWORD* error) {
    DWORD high = 0;
    SetLastError(ERROR_SUCCESS);
    DWORD low = GetCompressedFileSizeW(path, &high);
    DWORD queryError = GetLastError();
    if (low == INVALID_FILE_SIZE && queryError != ERROR_SUCCESS) {
        *error = queryError;
        return false;
    }
    *allocation = ((uint64_t)high << 32) | low;
    return true;
}

static bool FileEntry_Create(const WIN32_FIND_DATAW* ffd, const VolumeInfo* vol,
                             const wchar_t* fullPath, FileEntry** outEntry, DWORD* error) {
    *outEntry = NULL;
    FileEntry* obj = (FileEntry*)calloc(1, sizeof(FileEntry));
    if (!obj) {
        *error = ERROR_NOT_ENOUGH_MEMORY;
        return false;
    }

    wcsncpy_s(obj->name, MAX_PATH, ffd->cFileName, _TRUNCATE);
    obj->attributes = ffd->dwFileAttributes;
    obj->isDirectory = (ffd->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;

    /* Extract Extension */
    wchar_t* dot = wcsrchr(obj->name, L'.');
    if (dot && !obj->isDirectory) {
        wcscpy_s(obj->ext, 32, dot + 1);
    } else {
        wcscpy_s(obj->ext, 32, L"");
    }

    /* Size calculation */
    if (obj->isDirectory) {
        obj->size = 0;
        obj->allocatedSize = 0;
        obj->clusterCount = 0;
    } else {
        ULARGE_INTEGER ul;
        ul.LowPart = ffd->nFileSizeLow;
        ul.HighPart = ffd->nFileSizeHigh;
        obj->size = ul.QuadPart;
        if (!QueryOnDiskAllocation(fullPath, &obj->allocatedSize, error)) {
            free(obj);
            return false;
        }
        obj->clusterCount = 0;
        if (vol->clusterSize > 0) {
            obj->clusterCount = obj->allocatedSize / vol->clusterSize;
            if (obj->allocatedSize % vol->clusterSize) obj->clusterCount++;
        }
    }

    /* Timestamp Conversion to Local */
    obj->writeTime = ffd->ftLastWriteTime;
    FILETIME ftLocal;
    FileTimeToLocalFileTime(&ffd->ftLastWriteTime, &ftLocal);
    FileTimeToSystemTime(&ftLocal, &obj->writeTimeLocal);

    obj->GetAttributeString = FileEntry_GetAttributeString;
    obj->FormatSize = FileEntry_FormatSize;
    *outEntry = obj;
    return true;
}

void FileEntry_Destroy(FileEntry* this) {
    if (this) free(this);
}

/* ========================================================================= */
/* 4. FILE ENTRY COLLECTION CLASS                                            */
/* ========================================================================= */

typedef struct FileCollection {
    FileEntry** items;
    size_t count;
    size_t capacity;

    /* Methods */
    bool (*Add)(struct FileCollection* this, FileEntry* entry);
    void (*Sort)(struct FileCollection* this, SortCriteria criteria, bool reverse);
    void (*Clear)(struct FileCollection* this);
} FileCollection;

static bool FileCollection_Add(FileCollection* this, FileEntry* entry) {
    if (this->count >= this->capacity) {
        size_t newCap = this->capacity == 0 ? 64 : this->capacity * 2;
        if (newCap < this->capacity || newCap > SIZE_MAX / sizeof(FileEntry*)) return false;
        FileEntry** newItems = (FileEntry**)realloc(this->items, newCap * sizeof(FileEntry*));
        if (!newItems) return false;
        this->items = newItems;
        this->capacity = newCap;
    }
    this->items[this->count++] = entry;
    return true;
}

/* Sort Comparators */
static int CompName(const void* a, const void* b) {
    const FileEntry* fa = *(const FileEntry**)a;
    const FileEntry* fb = *(const FileEntry**)b;
    if (fa->isDirectory != fb->isDirectory) return fa->isDirectory ? -1 : 1;
    return _wcsicmp(fa->name, fb->name);
}

static int CompExt(const void* a, const void* b) {
    const FileEntry* fa = *(const FileEntry**)a;
    const FileEntry* fb = *(const FileEntry**)b;
    if (fa->isDirectory != fb->isDirectory) return fa->isDirectory ? -1 : 1;
    int cmp = _wcsicmp(fa->ext, fb->ext);
    return cmp != 0 ? cmp : _wcsicmp(fa->name, fb->name);
}

static int CompSize(const void* a, const void* b) {
    const FileEntry* fa = *(const FileEntry**)a;
    const FileEntry* fb = *(const FileEntry**)b;
    if (fa->isDirectory != fb->isDirectory) return fa->isDirectory ? -1 : 1;
    if (fa->size < fb->size) return -1;
    if (fa->size > fb->size) return 1;
    return _wcsicmp(fa->name, fb->name);
}

static int CompDate(const void* a, const void* b) {
    const FileEntry* fa = *(const FileEntry**)a;
    const FileEntry* fb = *(const FileEntry**)b;
    if (fa->isDirectory != fb->isDirectory) return fa->isDirectory ? -1 : 1;
    const LONG cmp = CompareFileTime(&fa->writeTime, &fb->writeTime);
    return cmp != 0 ? (cmp < 0 ? -1 : 1) : _wcsicmp(fa->name, fb->name);
}

static void FileCollection_Sort(FileCollection* this, SortCriteria criteria, bool reverse) {
    int (*comparator)(const void*, const void*) = CompName;
    switch (criteria) {
        case SORT_EXT:  comparator = CompExt;  break;
        case SORT_SIZE: comparator = CompSize; break;
        case SORT_DATE: comparator = CompDate; break;
        case SORT_NAME:
        default:        comparator = CompName; break;
    }
    qsort(this->items, this->count, sizeof(FileEntry*), comparator);

    if (reverse) {
        size_t directoryEnd = 0;
        while (directoryEnd < this->count && this->items[directoryEnd]->isDirectory) {
            ++directoryEnd;
        }
        for (size_t start = 0; start < directoryEnd / 2; ++start) {
            FileEntry* tmp = this->items[start];
            this->items[start] = this->items[directoryEnd - 1 - start];
            this->items[directoryEnd - 1 - start] = tmp;
        }
        for (size_t start = 0, end = this->count - directoryEnd; start < end / 2; ++start) {
            FileEntry* tmp = this->items[directoryEnd + start];
            this->items[directoryEnd + start] = this->items[this->count - 1 - start];
            this->items[this->count - 1 - start] = tmp;
        }
    }
}

static void FileCollection_Clear(FileCollection* this) {
    for (size_t i = 0; i < this->count; ++i) {
        FileEntry_Destroy(this->items[i]);
    }
    free(this->items);
    this->items = NULL;
    this->count = 0;
    this->capacity = 0;
}

FileCollection* FileCollection_Create(void) {
    FileCollection* obj = (FileCollection*)calloc(1, sizeof(FileCollection));
    if (!obj) return NULL;
    obj->Add = FileCollection_Add;
    obj->Sort = FileCollection_Sort;
    obj->Clear = FileCollection_Clear;
    return obj;
}

void FileCollection_Destroy(FileCollection* this) {
    if (this) {
        this->Clear(this);
        free(this);
    }
}

/* ========================================================================= */
/* 5. XLS PRESENTATION FORMATTER CLASS                               */
/* ========================================================================= */

typedef struct XDirFormatter {
    const CliOptions* opts;
    const VolumeInfo* vol;

    /* Methods */
    void (*PrintHeader)(const struct XDirFormatter* this, const wchar_t* searchDir);
    void (*PrintRow)(const struct XDirFormatter* this, const FileEntry* entry);
    void (*PrintSummary)(const struct XDirFormatter* this, size_t fileCount, size_t dirCount,
                         uint64_t totalBytes, uint64_t totalAllocated);
} XDirFormatter;

static void XDirFormatter_PrintHeader(const XDirFormatter* this, const wchar_t* searchDir) {
    bool color = !this->opts->noColor;
    const wchar_t* cHeader = color ? L"\x1b[1;37m" : L"";
    const wchar_t* cReset  = color ? L"\x1b[0m" : L"";

    wprintf(L"%lsVolume at %ls is %ls%ls (Serial: %04X-%04X, FS: %ls, Cluster: %llu bytes)\n",
        cHeader,
        this->vol->rootPath,
        wcslen(this->vol->volumeLabel) ? this->vol->volumeLabel : L"NO_LABEL",
        cReset,
        HIWORD(this->vol->serialNumber), LOWORD(this->vol->serialNumber),
        this->vol->fileSystem,
        (unsigned long long)this->vol->clusterSize
    );
    wprintf(L"Directory of %ls%ls%ls\n\n", cHeader, searchDir, cReset);

    /* Column Headers */
    if (this->opts->longListing) {
        if (this->opts->showClusters) {
            wprintf(L"Attrib    Date        Time   Cluster eq.   On-disk allocation             Size  Name\n");
            wprintf(L"--------  ----------  --------  ----------  ---------------  ---------------  ------------------------\n");
        } else {
            wprintf(L"Attrib    Date        Time        On-disk allocation             Size  Name\n");
            wprintf(L"--------  ----------  --------  -----------------  ---------------  ------------------------\n");
        }
    }
}

static void XDirFormatter_PrintRow(const XDirFormatter* this, const FileEntry* entry) {
    bool color = !this->opts->noColor;
    const wchar_t* cDir   = color ? L"\x1b[1;34m" : L"";
    const wchar_t* cExe   = color ? L"\x1b[1;32m" : L"";
    const wchar_t* cSys   = color ? L"\x1b[1;33m" : L"";
    const wchar_t* cReset = color ? L"\x1b[0m" : L"";

    wchar_t attrStr[16];
    entry->GetAttributeString(entry, attrStr, 16);

    wchar_t szStr[32], allocStr[32];
    if (entry->isDirectory) {
        wcscpy_s(szStr, 32, L"<DIR>");
        wcscpy_s(allocStr, 32, L"");
    } else {
        FileEntry_FormatSize(entry->size, this->opts->humanReadable, szStr, 32);
        FileEntry_FormatSize(entry->allocatedSize, this->opts->humanReadable, allocStr, 32);
    }

    /* Color Selection */
    const wchar_t* nameColor = cReset;
    if (entry->isDirectory) {
        nameColor = cDir;
    } else if (_wcsicmp(entry->ext, L"exe") == 0 || _wcsicmp(entry->ext, L"com") == 0 ||
               _wcsicmp(entry->ext, L"bat") == 0 || _wcsicmp(entry->ext, L"cmd") == 0) {
        nameColor = cExe;
    } else if (entry->attributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) {
        nameColor = cSys;
    }

    if (this->opts->longListing) {
        if (this->opts->showClusters) {
            if (entry->isDirectory) {
                wprintf(L"%-9ls  %02d-%02d-%04d  %02d:%02d:%02d          --               --  %15ls  %ls%ls%ls\n",
                    attrStr,
                    entry->writeTimeLocal.wMonth, entry->writeTimeLocal.wDay, entry->writeTimeLocal.wYear,
                    entry->writeTimeLocal.wHour, entry->writeTimeLocal.wMinute, entry->writeTimeLocal.wSecond,
                    szStr, nameColor, entry->name, cReset);
            } else {
                wprintf(L"%-9ls  %02d-%02d-%04d  %02d:%02d:%02d  %10llu  %15ls  %15ls  %ls%ls%ls\n",
                    attrStr,
                    entry->writeTimeLocal.wMonth, entry->writeTimeLocal.wDay, entry->writeTimeLocal.wYear,
                    entry->writeTimeLocal.wHour, entry->writeTimeLocal.wMinute, entry->writeTimeLocal.wSecond,
                    (unsigned long long)entry->clusterCount, allocStr, szStr, nameColor, entry->name, cReset);
            }
        } else {
            if (entry->isDirectory) {
                wprintf(L"%-9ls  %02d-%02d-%04d  %02d:%02d:%02d                 --  %15ls  %ls%ls%ls\n",
                    attrStr,
                    entry->writeTimeLocal.wMonth, entry->writeTimeLocal.wDay, entry->writeTimeLocal.wYear,
                    entry->writeTimeLocal.wHour, entry->writeTimeLocal.wMinute, entry->writeTimeLocal.wSecond,
                    szStr, nameColor, entry->name, cReset);
            } else {
                wprintf(L"%-9ls  %02d-%02d-%04d  %02d:%02d:%02d  %17ls  %15ls  %ls%ls%ls\n",
                    attrStr,
                    entry->writeTimeLocal.wMonth, entry->writeTimeLocal.wDay, entry->writeTimeLocal.wYear,
                    entry->writeTimeLocal.wHour, entry->writeTimeLocal.wMinute, entry->writeTimeLocal.wSecond,
                    allocStr, szStr, nameColor, entry->name, cReset);
            }
        }
    } else {
        /* Standard Compact XLS 2-column view */
        wprintf(L"%-32ls  %12ls\n", entry->name, szStr);
    }
}

static void XDirFormatter_PrintSummary(const XDirFormatter* this, size_t fileCount, size_t dirCount,
                                       uint64_t totalBytes, uint64_t totalAllocated) {
    wchar_t bytesStr[32], allocStr[32], freeStr[32];
    FileEntry_FormatSize(totalBytes, this->opts->humanReadable, bytesStr, 32);
    FileEntry_FormatSize(totalAllocated, this->opts->humanReadable, allocStr, 32);
    FileEntry_FormatSize(this->vol->freeBytes, this->opts->humanReadable, freeStr, 32);

    bool allocationExceedsSize = totalAllocated >= totalBytes;
    uint64_t allocationDelta = allocationExceedsSize
        ? totalAllocated - totalBytes
        : totalBytes - totalAllocated;
    wchar_t deltaStr[32];
    FileEntry_FormatSize(allocationDelta, this->opts->humanReadable, deltaStr, 32);

    wprintf(L"----------------------------------------------------------------------------------------\n");
    wprintf(L" Total Files : %-8zu  Payload: %ls (On-disk allocation: %ls, Allocation delta: %ls%ls)\n",
        fileCount, bytesStr, allocStr, allocationExceedsSize ? L"+" : L"-", deltaStr);
    wprintf(L" Total Dirs  : %-8zu  Volume Free Space: %ls\n\n",
        dirCount, freeStr);
}

XDirFormatter* XDirFormatter_Create(const CliOptions* opts, const VolumeInfo* vol) {
    XDirFormatter* obj = (XDirFormatter*)calloc(1, sizeof(XDirFormatter));
    if (!obj) return NULL;
    obj->opts = opts;
    obj->vol = vol;
    obj->PrintHeader = XDirFormatter_PrintHeader;
    obj->PrintRow = XDirFormatter_PrintRow;
    obj->PrintSummary = XDirFormatter_PrintSummary;
    return obj;
}

void XDirFormatter_Destroy(XDirFormatter* this) {
    if (this) free(this);
}

/* ========================================================================= */
/* 6. SCAN ENGINE CLASS                                                      */
/* ========================================================================= */

typedef struct ScanEngine {
    const CliOptions* opts;
    const VolumeInfo* vol;
    XDirFormatter* formatter;
    struct DirectoryIdentity* visited;
    size_t visitedCount;
    size_t visitedCapacity;
    wchar_t** pendingPaths;
    size_t pendingCount;
    size_t pendingCapacity;
    size_t pendingIndex;

    /* Methods */
    bool (*ProcessPath)(struct ScanEngine* this, const wchar_t* path);
} ScanEngine;

typedef struct DirectoryIdentity {
    DWORD volumeSerial;
    DWORD fileIndexHigh;
    DWORD fileIndexLow;
    wchar_t* fallbackPath;
} DirectoryIdentity;

static bool ScanEngine_QueuePath(ScanEngine* this, const wchar_t* path, DWORD* error) {
    if (this->pendingCount == this->pendingCapacity) {
        size_t newCapacity = this->pendingCapacity ? this->pendingCapacity * 2 : 32;
        if (newCapacity < this->pendingCapacity || newCapacity > SIZE_MAX / sizeof(wchar_t*)) {
            *error = ERROR_NOT_ENOUGH_MEMORY;
            return false;
        }
        wchar_t** items = (wchar_t**)realloc(this->pendingPaths, newCapacity * sizeof(wchar_t*));
        if (!items) {
            *error = ERROR_NOT_ENOUGH_MEMORY;
            return false;
        }
        this->pendingPaths = items;
        this->pendingCapacity = newCapacity;
    }
    size_t length = wcslen(path);
    wchar_t* copy = (wchar_t*)malloc((length + 1) * sizeof(wchar_t));
    if (!copy) {
        *error = ERROR_NOT_ENOUGH_MEMORY;
        return false;
    }
    wcscpy_s(copy, length + 1, path);
    this->pendingPaths[this->pendingCount++] = copy;
    return true;
}

static bool ScanEngine_MarkVisited(ScanEngine* this, const wchar_t* path,
                                   bool* alreadyVisited, DWORD* error) {
    *alreadyVisited = false;
    HANDLE directory = CreateFileW(path, FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (directory == INVALID_HANDLE_VALUE) {
        *error = GetLastError();
        return false;
    }

    BY_HANDLE_FILE_INFORMATION info;
    if (!GetFileInformationByHandle(directory, &info)) {
        *error = GetLastError();
        CloseHandle(directory);
        return false;
    }
    CloseHandle(directory);

    for (size_t i = 0; i < this->visitedCount; ++i) {
        const DirectoryIdentity* identity = &this->visited[i];
        bool fileIdAvailable = info.nFileIndexHigh != 0 || info.nFileIndexLow != 0;
        bool sameIdentity = fileIdAvailable
            ? identity->fallbackPath == NULL &&
                identity->volumeSerial == info.dwVolumeSerialNumber &&
                identity->fileIndexHigh == info.nFileIndexHigh &&
                identity->fileIndexLow == info.nFileIndexLow
            : identity->fallbackPath != NULL && _wcsicmp(identity->fallbackPath, path) == 0;
        if (sameIdentity) {
            *alreadyVisited = true;
            return true;
        }
    }

    if (this->visitedCount == this->visitedCapacity) {
        size_t newCapacity = this->visitedCapacity ? this->visitedCapacity * 2 : 32;
        if (newCapacity < this->visitedCapacity ||
            newCapacity > SIZE_MAX / sizeof(DirectoryIdentity)) {
            *error = ERROR_NOT_ENOUGH_MEMORY;
            return false;
        }
        DirectoryIdentity* newItems = (DirectoryIdentity*)realloc(
            this->visited, newCapacity * sizeof(DirectoryIdentity));
        if (!newItems) {
            *error = ERROR_NOT_ENOUGH_MEMORY;
            return false;
        }
        this->visited = (struct DirectoryIdentity*)newItems;
        this->visitedCapacity = newCapacity;
    }
    DirectoryIdentity* identity = &((DirectoryIdentity*)this->visited)[this->visitedCount++];
    identity->volumeSerial = info.dwVolumeSerialNumber;
    identity->fileIndexHigh = info.nFileIndexHigh;
    identity->fileIndexLow = info.nFileIndexLow;
    identity->fallbackPath = NULL;
    if (info.nFileIndexHigh == 0 && info.nFileIndexLow == 0) {
        size_t pathLength = wcslen(path);
        identity->fallbackPath = (wchar_t*)malloc((pathLength + 1) * sizeof(wchar_t));
        if (!identity->fallbackPath) {
            *error = ERROR_NOT_ENOUGH_MEMORY;
            this->visitedCount--;
            return false;
        }
        wcscpy_s(identity->fallbackPath, pathLength + 1, path);
    }
    return true;
}

static bool ScanEngine_ProcessDirectory(ScanEngine* this, const wchar_t* path) {
    wchar_t searchPattern[MAX_PATH_EXT];
    wchar_t resolvedDir[MAX_PATH_EXT];

    DWORD resolvedLength = GetFullPathNameW(path, MAX_PATH_EXT, resolvedDir, NULL);
    if (!resolvedLength || resolvedLength >= MAX_PATH_EXT) {
        DWORD error = resolvedLength >= MAX_PATH_EXT ? ERROR_FILENAME_EXCED_RANGE : GetLastError();
        fwprintf(stderr, L"xls: Cannot resolve path '%ls': %lu\n", path, error);
        return false;
    }

    /* Strip trailing slashes */
    size_t len = wcslen(resolvedDir);
    if (len > 1 && (resolvedDir[len - 1] == L'\\' || resolvedDir[len - 1] == L'/') &&
        !(len == 3 && resolvedDir[1] == L':')) {
        resolvedDir[len - 1] = L'\0';
    }

    size_t resolvedDirLength = wcslen(resolvedDir);
    if (resolvedDirLength + 3 >= MAX_PATH_EXT) {
        fwprintf(stderr, L"xls: Path is too long: '%ls'.\n", resolvedDir);
        return false;
    }
    swprintf_s(searchPattern, MAX_PATH_EXT, L"%ls%ls*", resolvedDir,
        (resolvedDir[resolvedDirLength - 1] == L'\\' || resolvedDir[resolvedDirLength - 1] == L'/')
            ? L"" : L"\\");

    if (this->opts->recursive) {
        bool alreadyVisited;
        DWORD identityError;
        if (!ScanEngine_MarkVisited(this, resolvedDir, &alreadyVisited, &identityError)) {
            fwprintf(stderr, L"xls: Cannot identify directory '%ls': %lu\n", resolvedDir, identityError);
            return false;
        }
        if (alreadyVisited) {
            fwprintf(stderr, L"xls: Skipping already visited directory identity: '%ls'.\n", resolvedDir);
            return true;
        }
    }

    WIN32_FIND_DATAW ffd;
    HANDLE hFind = FindFirstFileW(searchPattern, &ffd);
    if (hFind == INVALID_HANDLE_VALUE) {
        fwprintf(stderr, L"xls: Cannot enumerate path '%ls': %lu\n", resolvedDir, GetLastError());
        return false;
    }

    FileCollection* collection = FileCollection_Create();
    FileCollection* subdirs = FileCollection_Create();
    if (!collection || !subdirs) {
        fwprintf(stderr, L"xls: Out of memory while scanning '%ls'.\n", resolvedDir);
        if (collection) FileCollection_Destroy(collection);
        if (subdirs) FileCollection_Destroy(subdirs);
        FindClose(hFind);
        return false;
    }

    size_t fileCount = 0;
    size_t dirCount = 0;
    uint64_t totalBytes = 0;
    uint64_t totalAllocated = 0;
    bool success = true;

    do {
        /* Skip self and parent directory pointers */
        if (wcscmp(ffd.cFileName, L".") == 0 || wcscmp(ffd.cFileName, L"..") == 0) {
            continue;
        }

        /* Hidden/System filtering */
        bool isHidden = (ffd.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) != 0;
        if (isHidden && !this->opts->showAll) {
            continue;
        }

        size_t nameLength = wcslen(ffd.cFileName);
        size_t baseLength = wcslen(resolvedDir);
        bool hasSeparator = resolvedDir[baseLength - 1] != L'\\' && resolvedDir[baseLength - 1] != L'/';
        if (baseLength + (hasSeparator ? 1 : 0) + nameLength >= MAX_PATH_EXT) {
            fwprintf(stderr, L"xls: Entry path is too long under '%ls'.\n", resolvedDir);
            success = false;
            continue;
        }
        wchar_t entryPath[MAX_PATH_EXT];
        swprintf_s(entryPath, MAX_PATH_EXT, L"%ls%ls%ls", resolvedDir,
            hasSeparator ? L"\\" : L"", ffd.cFileName);

        FileEntry* entry = NULL;
        DWORD entryError = ERROR_SUCCESS;
        if (!FileEntry_Create(&ffd, this->vol, entryPath, &entry, &entryError)) {
            fwprintf(stderr, L"xls: Cannot read allocation metadata for '%ls': %lu\n",
                entryPath, entryError);
            success = false;
            continue;
        }
        if (!collection->Add(collection, entry)) {
            FileEntry_Destroy(entry);
            fwprintf(stderr, L"xls: Out of memory while collecting '%ls'.\n", entryPath);
            success = false;
            continue;
        }

        if (entry->isDirectory) {
            dirCount++;
            if (this->opts->recursive) {
                if (ffd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
                    fwprintf(stderr, L"xls: Not following reparse-point directory: '%ls'.\n", entryPath);
                } else {
                    FileEntry* subEntry = (FileEntry*)calloc(1, sizeof(FileEntry));
                    if (!subEntry) {
                        fwprintf(stderr, L"xls: Out of memory while queuing '%ls'.\n", entryPath);
                        success = false;
                    } else {
                        wcsncpy_s(subEntry->name, MAX_PATH, ffd.cFileName, _TRUNCATE);
                        subEntry->isDirectory = true;
                        if (!subdirs->Add(subdirs, subEntry)) {
                            FileEntry_Destroy(subEntry);
                            fwprintf(stderr, L"xls: Out of memory while queuing '%ls'.\n", entryPath);
                            success = false;
                        }
                    }
                }
            }
        } else {
            if (fileCount == SIZE_MAX || UINT64_MAX - totalBytes < entry->size ||
                UINT64_MAX - totalAllocated < entry->allocatedSize) {
                fwprintf(stderr, L"xls: File totals overflow while scanning '%ls'.\n", entryPath);
                success = false;
            } else {
                fileCount++;
                totalBytes += entry->size;
                totalAllocated += entry->allocatedSize;
            }
        }

    } while (FindNextFileW(hFind, &ffd));
    DWORD enumerationError = GetLastError();
    FindClose(hFind);
    if (enumerationError != ERROR_NO_MORE_FILES) {
        fwprintf(stderr, L"xls: Enumeration failed under '%ls': %lu\n", resolvedDir, enumerationError);
        success = false;
    }

    /* Sort entries according to options */
    collection->Sort(collection, this->opts->sortBy, this->opts->reverseSort);

    /* Output Presentation */
    this->formatter->PrintHeader(this->formatter, resolvedDir);
    for (size_t i = 0; i < collection->count; ++i) {
        this->formatter->PrintRow(this->formatter, collection->items[i]);
    }
    this->formatter->PrintSummary(this->formatter, fileCount, dirCount, totalBytes, totalAllocated);

    FileCollection_Destroy(collection);

    /* Recurse into children if requested */
    if (this->opts->recursive) {
        for (size_t i = 0; i < subdirs->count; ++i) {
            wchar_t nextDir[MAX_PATH_EXT];
            size_t rootLength = wcslen(resolvedDir);
            size_t childLength = wcslen(subdirs->items[i]->name);
            bool hasSeparator = resolvedDir[rootLength - 1] != L'\\' && resolvedDir[rootLength - 1] != L'/';
            if (rootLength + (hasSeparator ? 1 : 0) + childLength >= MAX_PATH_EXT) {
                fwprintf(stderr, L"xls: Child path is too long under '%ls'.\n", resolvedDir);
                success = false;
                continue;
            }
            swprintf_s(nextDir, MAX_PATH_EXT, L"%ls%ls%ls", resolvedDir,
                hasSeparator ? L"\\" : L"", subdirs->items[i]->name);
            DWORD queueError = ERROR_SUCCESS;
            if (!ScanEngine_QueuePath(this, nextDir, &queueError)) {
                fwprintf(stderr, L"xls: Cannot queue child directory '%ls': %lu\n", nextDir, queueError);
                success = false;
            }
        }
    }
    FileCollection_Destroy(subdirs);
    return success;
}

static bool ScanEngine_ProcessPath(ScanEngine* this, const wchar_t* path) {
    DWORD error = ERROR_SUCCESS;
    if (!ScanEngine_QueuePath(this, path, &error)) {
        fwprintf(stderr, L"xls: Cannot queue root directory '%ls': %lu\n", path, error);
        return false;
    }

    bool success = true;
    while (this->pendingIndex < this->pendingCount) {
        wchar_t* next = this->pendingPaths[this->pendingIndex++];
        if (!ScanEngine_ProcessDirectory(this, next)) success = false;
    }
    return success;
}

ScanEngine* ScanEngine_Create(const CliOptions* opts, const VolumeInfo* vol, XDirFormatter* formatter) {
    ScanEngine* obj = (ScanEngine*)calloc(1, sizeof(ScanEngine));
    if (!obj) return NULL;
    obj->opts = opts;
    obj->vol = vol;
    obj->formatter = formatter;
    obj->ProcessPath = ScanEngine_ProcessPath;
    return obj;
}

void ScanEngine_Destroy(ScanEngine* this) {
    if (this) {
        DirectoryIdentity* visited = (DirectoryIdentity*)this->visited;
        for (size_t i = 0; i < this->visitedCount; ++i) free(visited[i].fallbackPath);
        free(this->visited);
        for (size_t i = 0; i < this->pendingCount; ++i) free(this->pendingPaths[i]);
        free(this->pendingPaths);
        free(this);
    }
}

/* ========================================================================= */
/* 7. APPLICATION CONTROLLER                                                 */
/* ========================================================================= */

typedef struct Application {
    CliOptions* options;
    VolumeInfo* volume;
    XDirFormatter* formatter;
    ScanEngine* engine;

    /* Method */
    int (*Run)(struct Application* this, int argc, wchar_t** argv);
} Application;

static bool SetupAnsiConsole(DWORD* outOrigMode) {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut == INVALID_HANDLE_VALUE || hOut == NULL) return false;
    DWORD dwMode = 0;
    if (!GetConsoleMode(hOut, &dwMode)) return false; /* not a console (redirected) */
    if (outOrigMode) *outOrigMode = dwMode;
    if (!SetConsoleMode(hOut, dwMode | ENABLE_VIRTUAL_TERMINAL_PROCESSING)) return false;
    return true;
}

static void RestoreAnsiConsole(bool wasConsole, DWORD origMode) {
    if (!wasConsole) return;
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut != INVALID_HANDLE_VALUE && hOut != NULL) {
        SetConsoleMode(hOut, origMode);
    }
}

static int Application_Run(Application* this, int argc, wchar_t** argv) {
    if (!this->options->Parse(this->options, argc, argv)) {
        return EXIT_FAILURE;
    }

    if (this->options->showHelp) {
        this->options->PrintHelp(this->options);
        return EXIT_SUCCESS;
    }

    if (!this->volume->Query(this->volume, this->options->targetPath)) {
        DWORD error = GetLastError();
        fwprintf(stderr, L"xls: Cannot query volume information for '%ls': %lu\n",
            this->options->targetPath, error);
        return EXIT_FAILURE;
    }

    DWORD origMode = 0;
    bool isConsole = false;
    if (!this->options->noColor) {
        isConsole = SetupAnsiConsole(&origMode);
        if (!isConsole) this->options->noColor = true;
    }

    this->formatter = XDirFormatter_Create(this->options, this->volume);
    if (!this->formatter) {
        fwprintf(stderr, L"xls: Out of memory creating formatter.\n");
        RestoreAnsiConsole(isConsole, origMode);
        return EXIT_FAILURE;
    }
    this->engine = ScanEngine_Create(this->options, this->volume, this->formatter);
    if (!this->engine) {
        fwprintf(stderr, L"xls: Out of memory creating scan engine.\n");
        RestoreAnsiConsole(isConsole, origMode);
        return EXIT_FAILURE;
    }

    bool scanSucceeded = this->engine->ProcessPath(this->engine, this->options->targetPath);

    RestoreAnsiConsole(isConsole, origMode);

    if (ferror(stdout)) {
        fwprintf(stderr, L"xls: Failed writing listing to standard output.\n");
        scanSucceeded = false;
    }
    return scanSucceeded ? EXIT_SUCCESS : EXIT_FAILURE;
}

Application* Application_Create(void) {
    Application* app = (Application*)calloc(1, sizeof(Application));
    if (!app) return NULL;
    app->options = CliOptions_Create();
    app->volume = VolumeInfo_Create();
    app->Run = Application_Run;
    if (!app->options || !app->volume) {
        if (app->options) CliOptions_Destroy(app->options);
        if (app->volume) VolumeInfo_Destroy(app->volume);
        free(app);
        return NULL;
    }
    return app;
}

void Application_Destroy(Application* this) {
    if (!this) return;
    if (this->engine) ScanEngine_Destroy(this->engine);
    if (this->formatter) XDirFormatter_Destroy(this->formatter);
    if (this->volume) VolumeInfo_Destroy(this->volume);
    if (this->options) CliOptions_Destroy(this->options);
    free(this);
}

/* ========================================================================= */
/* 8. ENTRY POINT                                                            */
/* ========================================================================= */

int wmain(int argc, wchar_t** argv) {
    if (_setmode(_fileno(stdout), _O_U8TEXT) == -1 ||
        _setmode(_fileno(stderr), _O_U8TEXT) == -1) {
        fwprintf(stderr, L"xls: Failed to configure UTF-8 console output.\n");
        return EXIT_FAILURE;
    }
    Application* app = Application_Create();
    if (!app) {
        fwprintf(stderr, L"xls: Out of memory.\n");
        return EXIT_FAILURE;
    }

    int exitCode = app->Run(app, argc, argv);
    Application_Destroy(app);

    return exitCode;
}