#include "xsh_process.h"
#include "xsh_internal.h"

#include <conio.h>
#include <io.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool appendProcessText(char *out, size_t outSize, const char *text) {
    size_t used = strlen(out);
    size_t length = strlen(text);
    if (used + length >= outSize) return false;
    memcpy(out + used, text, length + 1);
    return true;
}

static bool appendWindowsArgument(char *out, size_t outSize, const char *argument) {
    if (out[0] && !appendProcessText(out, outSize, " ")) return false;
    bool quote = !*argument || strpbrk(argument, " \t\"") != NULL;
    if (!quote) return appendProcessText(out, outSize, argument);
    if (!appendProcessText(out, outSize, "\"")) return false;
    for (const char *cursor = argument;;) {
        size_t slashes = 0;
        while (*cursor == '\\') {
            slashes++;
            cursor++;
        }
        if (!*cursor) {
            for (size_t i = 0; i < slashes * 2; i++)
                if (!appendProcessText(out, outSize, "\\")) return false;
            break;
        }
        if (*cursor == '"') {
            for (size_t i = 0; i < slashes * 2 + 1; i++)
                if (!appendProcessText(out, outSize, "\\")) return false;
            if (!appendProcessText(out, outSize, "\"")) return false;
            cursor++;
            continue;
        }
        for (size_t i = 0; i < slashes; i++)
            if (!appendProcessText(out, outSize, "\\")) return false;
        char one[2] = {*cursor++, '\0'};
        if (!appendProcessText(out, outSize, one)) return false;
    }
    return appendProcessText(out, outSize, "\"");
}

bool xshBuildWindowsCommandLine(int argc, char **argv, int start,
                                char *out, size_t outSize) {
    out[0] = '\0';
    for (int i = start; i < argc; i++)
        if (!appendWindowsArgument(out, outSize, argv[i])) return false;
    return true;
}

bool xshBuildPosixCommandLine(int argc, char **argv, int start,
                              char *out, size_t outSize) {
    out[0] = '\0';
    for (int i = start; i < argc; i++) {
        if (i > start && !appendProcessText(out, outSize, " ")) return false;
        if (!appendProcessText(out, outSize, "'")) return false;
        for (const char *cursor = argv[i]; *cursor; cursor++) {
            if (*cursor == '\'') {
                if (!appendProcessText(out, outSize, "'\\''")) return false;
            } else {
                char one[2] = {*cursor, '\0'};
                if (!appendProcessText(out, outSize, one)) return false;
            }
        }
        if (!appendProcessText(out, outSize, "'")) return false;
    }
    return true;
}

int xshTranslatePosixExitCode(DWORD winExitCode) {
    switch (winExitCode) {
        case 0xC000013AUL: return 130; /* STATUS_CONTROL_C_EXIT -> SIGINT (2) */
        case 0xC0000005UL:             /* STATUS_ACCESS_VIOLATION -> SIGSEGV (11) */
        case 0xC00000FDUL:             /* STATUS_STACK_OVERFLOW -> SIGSEGV (11) */
        case 0xC0000006UL: return 139; /* STATUS_IN_PAGE_ERROR -> SIGSEGV (11) */
        case 0xC000001DUL:             /* STATUS_ILLEGAL_INSTRUCTION -> SIGILL (4) */
        case 0xC0000096UL: return 132; /* STATUS_PRIVILEGED_INSTRUCTION -> SIGILL (4) */
        case 0xC0000094UL:             /* STATUS_INTEGER_DIVIDE_BY_ZERO -> SIGFPE (8) */
        case 0xC000008EUL:             /* STATUS_FLOAT_DIVIDE_BY_ZERO -> SIGFPE (8) */
        case 0xC0000095UL: return 136; /* STATUS_INTEGER_OVERFLOW -> SIGFPE (8) */
        case 0x80000003UL:             /* STATUS_BREAKPOINT -> SIGTRAP (5) */
        case 0x80000004UL: return 133; /* STATUS_SINGLE_STEP -> SIGTRAP (5) */
        case 0xC0000420UL:             /* STATUS_ASSERTION_FAILURE -> SIGABRT (6) */
        case 0xC0000409UL: return 134; /* STATUS_STACK_BUFFER_OVERRUN -> SIGABRT (6) */
        default: return (int)winExitCode;
    }
}

static WCHAR *buildWideEnvironmentBlock(const char *utf8Block) {
    if (!utf8Block) return NULL;
    size_t totalWide = 1;
    for (const char *p = utf8Block; *p; p += strlen(p) + 1) {
        int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, p, -1, NULL, 0);
        if (needed <= 0) needed = MultiByteToWideChar(CP_ACP, 0, p, -1, NULL, 0);
        if (needed <= 0) return NULL;
        totalWide += (size_t)needed;
    }
    WCHAR *wideBlock = malloc(totalWide * sizeof(WCHAR));
    if (!wideBlock) return NULL;
    WCHAR *dst = wideBlock;
    size_t remaining = totalWide;
    for (const char *p = utf8Block; *p; p += strlen(p) + 1) {
        int written = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                          p, -1, dst, (int)remaining);
        if (written <= 0)
            written = MultiByteToWideChar(CP_ACP, 0, p, -1, dst, (int)remaining);
        if (written <= 0) {
            free(wideBlock);
            return NULL;
        }
        dst += written;
        remaining -= (size_t)written;
    }
    *dst = L'\0';
    return wideBlock;
}

static void addUniqueInheritableHandle(HANDLE *list, DWORD *count, DWORD maxCount,
                                       HANDLE handle) {
    if (!handle || handle == INVALID_HANDLE_VALUE || *count >= maxCount) return;
    DWORD flags = 0;
    if (!GetHandleInformation(handle, &flags)) return;
    for (DWORD i = 0; i < *count; i++) {
        if (list[i] == handle) return;
    }
    SetHandleInformation(handle, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    list[(*count)++] = handle;
}

bool xshCreateSubshellProcess(const ShellContext *ctx, const char *application,
                              const char *commandLine, const char *envBlock,
                              HANDLE stdIn, HANDLE stdOut, HANDLE stdErr,
                              HANDLE extraHandle, PROCESS_INFORMATION *processOut) {
    if (!application || !commandLine || !processOut) return false;
    ZeroMemory(processOut, sizeof(*processOut));

    WCHAR wideApp[MAX_PATH * 2];
    WCHAR wideCmd[MAX_INPUT_BUFFER];
    if (!xshUtf8ToWide(application, wideApp,
                       (int)(sizeof(wideApp) / sizeof(wideApp[0]))) ||
        !xshUtf8ToWide(commandLine, wideCmd,
                       (int)(sizeof(wideCmd) / sizeof(wideCmd[0])))) {
        return false;
    }

    WCHAR *wideEnv = envBlock ? buildWideEnvironmentBlock(envBlock) : NULL;
    if (envBlock && !wideEnv) return false;

    HANDLE handleList[20];
    DWORD handleCount = 0;
    HANDLE hIn = stdIn ? stdIn : GetStdHandle(STD_INPUT_HANDLE);
    HANDLE hOut = stdOut ? stdOut : GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE hErr = stdErr ? stdErr : GetStdHandle(STD_ERROR_HANDLE);
    addUniqueInheritableHandle(handleList, &handleCount, 20, hIn);
    addUniqueInheritableHandle(handleList, &handleCount, 20, hOut);
    addUniqueInheritableHandle(handleList, &handleCount, 20, hErr);
    if (ctx) {
        for (int fd = 3; fd <= 9; fd++) {
            if (!ctx->fdOpen[fd]) continue;
            intptr_t osf = _get_osfhandle(fd);
            if (osf != -1) {
                addUniqueInheritableHandle(handleList, &handleCount, 20,
                                           (HANDLE)osf);
            }
        }
    }
    addUniqueInheritableHandle(handleList, &handleCount, 20, extraHandle);

    DWORD baseFlags = CREATE_NEW_PROCESS_GROUP |
                      (wideEnv ? CREATE_UNICODE_ENVIRONMENT : 0);
    BOOL ok = FALSE;
    SIZE_T attrSize = 0;
    if (handleCount > 0 &&
        !InitializeProcThreadAttributeList(NULL, 1, 0, &attrSize) &&
        GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
        LPPROC_THREAD_ATTRIBUTE_LIST attrList =
            (LPPROC_THREAD_ATTRIBUTE_LIST)malloc(attrSize);
        if (attrList) {
            if (InitializeProcThreadAttributeList(attrList, 1, 0, &attrSize) &&
                UpdateProcThreadAttribute(attrList, 0,
                                          PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                          handleList,
                                          handleCount * sizeof(HANDLE),
                                          NULL, NULL)) {
                STARTUPINFOEXW siEx;
                ZeroMemory(&siEx, sizeof(siEx));
                siEx.StartupInfo.cb = sizeof(siEx);
                if (stdIn || stdOut || stdErr) {
                    siEx.StartupInfo.dwFlags |= STARTF_USESTDHANDLES;
                    siEx.StartupInfo.hStdInput = hIn;
                    siEx.StartupInfo.hStdOutput = hOut;
                    siEx.StartupInfo.hStdError = hErr;
                }
                siEx.lpAttributeList = attrList;
                ok = CreateProcessW(wideApp, wideCmd, NULL, NULL, TRUE,
                                    baseFlags | EXTENDED_STARTUPINFO_PRESENT,
                                    wideEnv, NULL, &siEx.StartupInfo,
                                    processOut);
            }
            DeleteProcThreadAttributeList(attrList);
            free(attrList);
        }
    }

    if (!ok) {
        STARTUPINFOW si;
        ZeroMemory(&si, sizeof(si));
        si.cb = sizeof(si);
        if (stdIn || stdOut || stdErr) {
            si.dwFlags |= STARTF_USESTDHANDLES;
            si.hStdInput = hIn;
            si.hStdOutput = hOut;
            si.hStdError = hErr;
        }
        ok = CreateProcessW(wideApp, wideCmd, NULL, NULL, TRUE,
                            baseFlags, wideEnv, NULL, &si, processOut);
    }

    free(wideEnv);
    return ok != FALSE;
}

int xshSpawnProcessArguments(const char *application, int argc, char **argv,
                             int start, ShellContext *shell,
                             XshWin32ErrorCallback reportError) {
    char commandLine[MAX_INPUT_BUFFER];
    if (!xshBuildWindowsCommandLine(argc, argv, start, commandLine,
                                    sizeof(commandLine))) {
        return reportError(NULL, application ? application : argv[start],
                           ERROR_INSUFFICIENT_BUFFER);
    }
    WCHAR wideApp[MAX_PATH * 2];
    WCHAR *wideAppPtr = NULL;
    if (application) {
        if (!xshUtf8ToWide(application, wideApp,
                           (int)(sizeof(wideApp) / sizeof(wideApp[0])))) {
            return reportError("CreateProcess", application, ERROR_INVALID_NAME);
        }
        wideAppPtr = wideApp;
    }
    WCHAR wideCmd[MAX_INPUT_BUFFER];
    if (!xshUtf8ToWide(commandLine, wideCmd,
                       (int)(sizeof(wideCmd) / sizeof(wideCmd[0])))) {
        return reportError("CreateProcess",
                           application ? application : argv[start],
                           ERROR_INSUFFICIENT_BUFFER);
    }
    STARTUPINFOW startup = {0};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process;
    char *envBlock = NULL;
    if (shell && shell->mode == SHELL_MODE_POSIX &&
        !xshBuildPosixEnvironmentBlock(shell, &envBlock)) {
        fprintf(stderr, "xsh: unable to build POSIX child environment\n");
        return 1;
    }
    WCHAR *wideEnv = envBlock ? buildWideEnvironmentBlock(envBlock) : NULL;
    free(envBlock);
    if (shell && shell->mode == SHELL_MODE_POSIX && !wideEnv) {
        fprintf(stderr, "xsh: unable to encode POSIX child environment\n");
        return 1;
    }
    DWORD flags = CREATE_NEW_PROCESS_GROUP | (wideEnv ? CREATE_UNICODE_ENVIRONMENT : 0);
    BOOL ok = CreateProcessW(wideAppPtr, wideCmd, NULL, NULL, TRUE,
                             flags, wideEnv, NULL, &startup, &process);
    free(wideEnv);
    if (!ok) {
        return reportError("CreateProcess",
                           application ? application : argv[start],
                           GetLastError());
    }
    if (shell && shell->windowsJob) {
        AssignProcessToJobObject(shell->windowsJob, process.hProcess);
        shell->foregroundProcess = process.hProcess;
        shell->foregroundProcessGroup = process.dwProcessId;
    }
    if (shell && shell->mode == SHELL_MODE_POSIX &&
        _isatty(_fileno(stdin)) && shell->jobCount < MAX_JOBS) {
        for (;;) {
            DWORD waitRes = WaitForSingleObject(process.hProcess, 50);
            if (waitRes == WAIT_OBJECT_0) break;
            if (_kbhit()) {
                int ch = _getch();
                if (ch == 0x1A) { /* Ctrl+Z (SIGTSTP) */
                    ShellJob *job = &shell->jobs[shell->jobCount++];
                    ZeroMemory(job, sizeof(*job));
                    job->inputFd = -1;
                    job->outputFd = -1;
                    shell->previousJob = shell->currentJob;
                    job->id = ++shell->nextJobId;
                    shell->currentJob = job->id;
                    job->processId = process.dwProcessId;
                    job->processGroupId = process.dwProcessId;
                    job->process = process.hProcess;
                    job->thread = process.hThread;
                    job->state = JOB_RUNNING;
                    job->processIds[0] = process.dwProcessId;
                    job->processCount = 1;
                    snprintf(job->command, sizeof(job->command), "%s", commandLine);
                    suspendJob(job);
                    printf("\n[%d]+  Stopped                 %s\n", job->id, job->command);
                    shell->foregroundProcess = NULL;
                    shell->foregroundProcessGroup = 0;
                    return 148;
                }
            }
        }
    } else {
        WaitForSingleObject(process.hProcess, INFINITE);
    }
    DWORD exitCode = 0;
    GetExitCodeProcess(process.hProcess, &exitCode);
    CloseHandle(process.hProcess);
    CloseHandle(process.hThread);
    if (shell) {
        shell->foregroundProcess = NULL;
        shell->foregroundProcessGroup = 0;
    }
    return (shell && shell->mode == SHELL_MODE_POSIX)
        ? xshTranslatePosixExitCode(exitCode) : (int)exitCode;
}

int xshLaunchAssociatedDocument(const char *document, const char *arguments) {
    SHELLEXECUTEINFOA info = {0};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    info.lpVerb = "open";
    info.lpFile = document;
    info.lpParameters = *arguments ? arguments : NULL;
    info.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExA(&info)) return -1;
    if (!info.hProcess) return 0;
    WaitForSingleObject(info.hProcess, INFINITE);
    DWORD exitCode = 0;
    GetExitCodeProcess(info.hProcess, &exitCode);
    CloseHandle(info.hProcess);
    return (int)exitCode;
}
