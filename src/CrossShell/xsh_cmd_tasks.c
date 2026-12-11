#include "xsh_internal.h"
#include <ctype.h>
#include <psapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <tlhelp32.h>

static bool processImageMatches(const PROCESSENTRY32 *entry, const char *name) {
    return name && (_stricmp(entry->szExeFile, name) == 0 ||
                     (_stricmp(name, "*") == 0));
}

static void formatMemory(SIZE_T bytes, char *out, size_t outSize) {
    char digits[32];
    snprintf(digits, sizeof(digits), "%llu", (unsigned long long)bytes / 1024);
    out[0] = '\0';
    size_t length = strlen(digits);
    for (size_t i = 0; i < length; i++) {
        if (i && (length - i) % 3 == 0) appendText(out, outSize, ",");
        char one[2] = {digits[i], '\0'};
        appendText(out, outSize, one);
    }
    appendText(out, outSize, " K");
}

static bool processSessionName(DWORD pid, char *out, size_t outSize) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) {
        snprintf(out, outSize, "Unknown");
        return false;
    }

    DWORD session = 0;
    ProcessIdToSessionId(pid, &session);
    snprintf(out, outSize, "%lu", session);
    CloseHandle(process);
    return true;
}

static void processServiceNames(DWORD pid, char *out, size_t outSize) {
    out[0] = '\0';
    SC_HANDLE manager = OpenSCManagerA(NULL, NULL, SC_MANAGER_ENUMERATE_SERVICE);
    if (!manager) return;
    DWORD needed = 0, returned = 0, resume = 0;
    EnumServicesStatusExA(manager, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_STATE_ALL,
                          NULL, 0, &needed, &returned, &resume, NULL);
    ENUM_SERVICE_STATUS_PROCESSA *services = calloc(needed ? needed : 1, 1);
    if (services && EnumServicesStatusExA(manager, SC_ENUM_PROCESS_INFO, SERVICE_WIN32,
                                         SERVICE_STATE_ALL, (LPBYTE)services, needed,
                                         &needed, &returned, &resume, NULL)) {
        for (DWORD i = 0; i < returned; i++) {
            if (services[i].ServiceStatusProcess.dwProcessId != pid) continue;
            if (out[0]) appendText(out, outSize, ",");
            appendText(out, outSize, services[i].lpServiceName);
        }
    }
    free(services);
    CloseServiceHandle(manager);
}

typedef struct TaskFilter {
    char field[32];
    char operatorName[8];
    char value[MAX_PATH];
} TaskFilter;

static bool taskFilterMatches(const PROCESSENTRY32 *entry, const TaskFilter *filter) {
    char actual[MAX_PATH] = "";
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ,
                                 FALSE, entry->th32ProcessID);
    if (_stricmp(filter->field, "IMAGENAME") == 0)
        snprintf(actual, sizeof(actual), "%s", entry->szExeFile);
    else if (_stricmp(filter->field, "PID") == 0)
        snprintf(actual, sizeof(actual), "%lu", entry->th32ProcessID);
    else if (_stricmp(filter->field, "SESSION") == 0)
        processSessionName(entry->th32ProcessID, actual, sizeof(actual));
    else if (_stricmp(filter->field, "SESSIONNAME") == 0)
        snprintf(actual, sizeof(actual), "Console");
    else if (_stricmp(filter->field, "STATUS") == 0)
        snprintf(actual, sizeof(actual), "Running");
    else if (_stricmp(filter->field, "WINDOWTITLE") == 0 && process) {
        (void)process;
        actual[0] = '\0';
    } else if (process && _stricmp(filter->field, "CPUTIME") == 0) {
        FILETIME creation, exitTime, kernel, user;
        if (GetProcessTimes(process, &creation, &exitTime, &kernel, &user)) {
            ULARGE_INTEGER total = {
                .LowPart = kernel.dwLowDateTime,
                .HighPart = kernel.dwHighDateTime
            };
            total.QuadPart += (((ULARGE_INTEGER){
                .LowPart = user.dwLowDateTime,
                .HighPart = user.dwHighDateTime
            }).QuadPart);
            snprintf(actual, sizeof(actual), "%02llu:%02llu:%02llu",
                     total.QuadPart / 36000000000ULL,
                     (total.QuadPart / 600000000ULL) % 60,
                     (total.QuadPart / 10000000ULL) % 60);
        }
    } else if (process && _stricmp(filter->field, "MEMUSAGE") == 0) {
        PROCESS_MEMORY_COUNTERS counters = {0};
        counters.cb = sizeof(counters);
        if (GetProcessMemoryInfo(process, &counters, sizeof(counters)))
            snprintf(actual, sizeof(actual), "%llu", (unsigned long long)counters.WorkingSetSize / 1024);
    } else if (process && _stricmp(filter->field, "USERNAME") == 0) {
        snprintf(actual, sizeof(actual), "N/A");
    } else if (process && _stricmp(filter->field, "MODULES") == 0) {
        HMODULE module;
        DWORD needed;
        if (EnumProcessModules(process, &module, sizeof(module), &needed))
            GetModuleBaseNameA(process, module, actual, sizeof(actual));
    }
    if (process) CloseHandle(process);
    bool result;
    if (_stricmp(filter->operatorName, "EQ") == 0)
        result = _stricmp(actual, filter->value) == 0;
    else if (_stricmp(filter->operatorName, "NE") == 0)
        result = _stricmp(actual, filter->value) != 0;
    else if (_stricmp(filter->operatorName, "GT") == 0)
        result = strtoull(actual, NULL, 10) > strtoull(filter->value, NULL, 10);
    else if (_stricmp(filter->operatorName, "GE") == 0)
        result = strtoull(actual, NULL, 10) >= strtoull(filter->value, NULL, 10);
    else if (_stricmp(filter->operatorName, "LT") == 0)
        result = strtoull(actual, NULL, 10) < strtoull(filter->value, NULL, 10);
    else if (_stricmp(filter->operatorName, "LE") == 0)
        result = strtoull(actual, NULL, 10) <= strtoull(filter->value, NULL, 10);
    else result = false;
    return result;
}

int CmdTasklist(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Displays a list of currently running processes on a local or remote machine.\n\n"
               "TASKLIST [/S system [/U username [/P [password]]]]\n"
               "         [/M [module] | /SVC | /V] [/FI filter] [/FO format] [/NH]\n");
        return 0;
    }
    bool services = false, verbose = false, noHeader = false;
    bool csv = false, list = false;
    const char *module = NULL;
    TaskFilter filters[32];
    int filterCount = 0;
    for (int i = 1; i < argc; i++) {
        if (_stricmp(argv[i], "/M") == 0) module = i + 1 < argc && argv[i + 1][0] != '/' ? argv[++i] : "*";
        else if (_stricmp(argv[i], "/SVC") == 0) services = true;
        else if (_stricmp(argv[i], "/V") == 0) verbose = true;
        else if (_stricmp(argv[i], "/NH") == 0) noHeader = true;
        else if (_stricmp(argv[i], "/FI") == 0 && i + 1 < argc && filterCount < 32) {
            char filterText[MAX_PATH];
            snprintf(filterText, sizeof(filterText), "%s", argv[++i]);
            char *first = strchr(filterText, ' ');
            char *second = first ? strchr(first + 1, ' ') : NULL;
            if (!first || !second) return printSyntaxError("TASKLIST");
            *first++ = '\0'; *second++ = '\0';
            snprintf(filters[filterCount].field, sizeof(filters[filterCount].field), "%s", filterText);
            snprintf(filters[filterCount].operatorName, sizeof(filters[filterCount].operatorName), "%s", first);
            snprintf(filters[filterCount].value, sizeof(filters[filterCount].value), "%s", second);
            filterCount++;
        } else if (_stricmp(argv[i], "/FO") == 0 && i + 1 < argc) {
            csv = _stricmp(argv[++i], "CSV") == 0;
            list = _stricmp(argv[i], "LIST") == 0;
        } else if (_stricmp(argv[i], "/S") == 0 || _stricmp(argv[i], "/U") == 0 ||
                   _stricmp(argv[i], "/P") == 0) {
            if (argv[i][0] == '/' && i + 1 < argc && argv[i + 1][0] != '/') i++;
        } else return printSyntaxError("TASKLIST");
    }
    if (!noHeader) {
        if (list) printf("Image Name:                 PID:                          Mem Usage:\n");
        else if (csv) printf("\"Image Name\",\"PID\",\"Session Name\",\"Session#\",\"Mem Usage\"\n");
        else {
            printf("%-25s %8s %-16s %10s %12s",
                   "Image Name", "PID", "Session Name", "Session#", "Mem Usage");
            if (services) printf(" %s", "Services");
            if (verbose) printf(" %-12s %-12s %s", "Status", "User Name", "Window Title");
            printf("\n");
        }
        if (!csv && !list) {
            printf("========================= ======== ================ ========== ============\n");
        }
    }
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return 1;
    PROCESSENTRY32 entry = {0};
    entry.dwSize = sizeof(entry);
    int count = 0;
    if (Process32First(snapshot, &entry)) {
        do {
            bool matches = true;
            for (int i = 0; i < filterCount; i++)
                if (!taskFilterMatches(&entry, &filters[i])) matches = false;
            if (!matches) continue;
            if (module && strcmp(module, "*") != 0) {
                HANDLE process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
                                             FALSE, entry.th32ProcessID);
                bool moduleMatches = false;
                if (process) {
                    HMODULE modules[1024];
                    DWORD bytes = 0;
                    if (EnumProcessModules(process, modules, sizeof(modules), &bytes)) {
                        DWORD moduleCount = bytes / sizeof(HMODULE);
                        for (DWORD m = 0; m < moduleCount; m++) {
                            char name[MAX_PATH] = "";
                            GetModuleBaseNameA(process, modules[m], name, sizeof(name));
                            if (_stricmp(name, module) == 0) moduleMatches = true;
                        }
                    }
                    CloseHandle(process);
                }
                if (!moduleMatches) continue;
            }
            char memory[32] = "N/A";
            HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ,
                                         FALSE, entry.th32ProcessID);
            if (process) {
                PROCESS_MEMORY_COUNTERS counters = {0};
                counters.cb = sizeof(counters);
                if (GetProcessMemoryInfo(process, &counters, sizeof(counters)))
                    formatMemory(counters.WorkingSetSize, memory, sizeof(memory));
                CloseHandle(process);
            }
            DWORD session = 0;
            ProcessIdToSessionId(entry.th32ProcessID, &session);
            if (list) {
                printf("Image Name:    %s\nPID:           %lu\nMem Usage:     %s\n\n",
                       entry.szExeFile, entry.th32ProcessID, memory);
            } else if (csv) {
                printf("\"%s\",\"%lu\",\"Console\",\"%lu\",\"%s\"\n",
                       entry.szExeFile, entry.th32ProcessID, session, memory);
            } else {
                printf("%-25s %8lu %-16s %10lu %12s",
                       entry.szExeFile, entry.th32ProcessID, "Console", session, memory);
                if (services) {
                    char serviceNames[MAX_PATH] = "N/A";
                    processServiceNames(entry.th32ProcessID, serviceNames, sizeof(serviceNames));
                    printf(" %s", serviceNames[0] ? serviceNames : "N/A");
                }
                if (verbose) printf(" %-12s %-12s %s", "N/A", "N/A", "Running");
                printf("\n");
            }
            count++;
        } while (Process32Next(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return count ? 0 : 1;
}

typedef struct TaskkillRequest {
    bool force;
    bool tree;
    bool byImage;
    const char *target;
    TaskFilter filters[32];
    int filterCount;
} TaskkillRequest;

static bool processIsChildOf(DWORD child, DWORD parent) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32 entry = {0};
    entry.dwSize = sizeof(entry);
    bool result = false;
    if (Process32First(snapshot, &entry)) {
        do {
            if (entry.th32ProcessID == child) {
                DWORD current = entry.th32ParentProcessID;
                while (current) {
                    if (current == parent) {
                        result = true;
                        break;
                    }
                    bool found = false;
                    HANDLE parentSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
                    if (parentSnapshot != INVALID_HANDLE_VALUE) {
                        PROCESSENTRY32 parentEntry = {0};
                        parentEntry.dwSize = sizeof(parentEntry);
                        if (Process32First(parentSnapshot, &parentEntry)) {
                            do {
                                if (parentEntry.th32ProcessID == current) {
                                    current = parentEntry.th32ParentProcessID;
                                    found = true;
                                    break;
                                }
                            } while (Process32Next(parentSnapshot, &parentEntry));
                        }
                        CloseHandle(parentSnapshot);
                    }
                    if (!found) break;
                }
                break;
            }
        } while (Process32Next(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return result;
}

static int terminateTask(const PROCESSENTRY32 *entry, const TaskkillRequest *request) {
    bool selected = !request->target ||
        (request->byImage
        ? processImageMatches(entry, request->target)
        : entry->th32ProcessID == (DWORD)strtoul(request->target, NULL, 10));
    if (!selected) return 0;
    for (int i = 0; i < request->filterCount; i++)
        if (!taskFilterMatches(entry, &request->filters[i])) return 0;
    if (entry->th32ProcessID == GetCurrentProcessId()) {
        fprintf(stderr, "ERROR: The process cannot be terminated from itself.\n");
        return 0;
    }
    HANDLE process = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, entry->th32ProcessID);
    if (!process) {
        fprintf(stderr, "ERROR: The process with PID %lu could not be terminated.\n",
                entry->th32ProcessID);
        return 0;
    }
    BOOL terminated = TerminateProcess(process, 1);
    if (terminated) WaitForSingleObject(process, request->force ? 0 : 5000);
    CloseHandle(process);
    if (terminated) {
        printf("SUCCESS: %s process with PID %lu has been terminated.\n",
               request->force ? "The" : "Sent termination signal to the",
               entry->th32ProcessID);
        return 1;
    }
    fprintf(stderr, "ERROR: The process with PID %lu could not be terminated.\n",
            entry->th32ProcessID);
    return 0;
}

int CmdTaskkill(ShellContext *ctx, int argc, char **argv, const char *raw) {
    (void)ctx; (void)raw;
    if (commandNeedsHelp(argc, argv)) {
        printf("Ends one or more tasks or processes.\n\n"
               "TASKKILL [/S system [/U username [/P [password]]]]\n"
               "         {[/FI filter] ...} [/PID processid | /IM imagename] [/F] [/T]\n");
        return 0;
    }
    TaskkillRequest request = {0};
    bool targetSpecified = false;
    for (int i = 1; i < argc; i++) {
        if (_stricmp(argv[i], "/F") == 0) request.force = true;
        else if (_stricmp(argv[i], "/T") == 0) request.tree = true;
        else if (_stricmp(argv[i], "/PID") == 0 && i + 1 < argc) {
            request.byImage = false;
            request.target = argv[++i];
            targetSpecified = true;
        } else if (_stricmp(argv[i], "/IM") == 0 && i + 1 < argc) {
            request.byImage = true;
            request.target = argv[++i];
            targetSpecified = true;
        } else if (_stricmp(argv[i], "/FI") == 0 && i + 1 < argc &&
                   request.filterCount < 32) {
            char filterText[MAX_PATH];
            snprintf(filterText, sizeof(filterText), "%s", argv[++i]);
            char *first = strchr(filterText, ' ');
            char *second = first ? strchr(first + 1, ' ') : NULL;
            if (!first || !second) return printSyntaxError("TASKKILL");
            *first++ = '\0'; *second++ = '\0';
            TaskFilter *filter = &request.filters[request.filterCount++];
            snprintf(filter->field, sizeof(filter->field), "%s", filterText);
            snprintf(filter->operatorName, sizeof(filter->operatorName), "%s", first);
            snprintf(filter->value, sizeof(filter->value), "%s", second);
        } else if (_stricmp(argv[i], "/S") == 0 || _stricmp(argv[i], "/U") == 0 ||
                   _stricmp(argv[i], "/P") == 0) {
            if (i + 1 < argc && argv[i + 1][0] != '/') i++;
        } else return printSyntaxError("TASKKILL");
    }
    if (!targetSpecified && request.filterCount == 0) return printSyntaxError("TASKKILL");
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return 1;
    PROCESSENTRY32 *entries = calloc(4096, sizeof(PROCESSENTRY32));
    if (!entries) {
        CloseHandle(snapshot);
        return 1;
    }
    DWORD count = 0;
    PROCESSENTRY32 current = {0};
    current.dwSize = sizeof(current);
    if (Process32First(snapshot, &current)) {
        do {
            if (count < 4096) entries[count++] = current;
        } while (Process32Next(snapshot, &current));
    }
    CloseHandle(snapshot);
    int killed = 0;
    DWORD rootPid = request.byImage ? 0 : (DWORD)strtoul(request.target, NULL, 10);
    for (DWORD i = 0; i < count; i++) {
        bool child = request.tree && rootPid &&
                     processIsChildOf(entries[i].th32ProcessID, rootPid);
        if (child) {
            TaskkillRequest childRequest = request;
            childRequest.byImage = false;
            char childPid[32];
            snprintf(childPid, sizeof(childPid), "%lu", entries[i].th32ProcessID);
            childRequest.target = childPid;
            killed += terminateTask(&entries[i], &childRequest);
        }
    }
    for (DWORD i = 0; i < count; i++) killed += terminateTask(&entries[i], &request);
    free(entries);
    if (!killed) {
        fprintf(stderr, "ERROR: The process was not found.\n");
        return 1;
    }
    return 0;
}

