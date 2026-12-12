#include "xsh_internal.h"
#include "xsh_parser.h"
#include "xsh_process.h"
#include <ctype.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <tlhelp32.h>

ShellFunction *findFunction(ShellContext *ctx, const char *name) {
    for (int i = 0; i < ctx->functionCount; i++)
        if (strcmp(ctx->functions[i].name, name) == 0) return &ctx->functions[i];
    return NULL;
}

int installFunction(ShellContext *ctx, const char *name, const char *body, bool autoload) {
    ShellFunction *function = findFunction(ctx, name);
    if (!function) {
        if (ctx->functionCount >= MAX_FUNCTIONS) return 1;
        function = &ctx->functions[ctx->functionCount++];
        ZeroMemory(function, sizeof(*function));
        snprintf(function->name, sizeof(function->name), "%s", name);
    }
    free(function->body);
    function->body = _strdup(body ? body : "");
    function->autoload = autoload;
    char marker[256];
    snprintf(marker, sizeof(marker), "XSH_FUNCTION_%s", name);
    SetEnvironmentVariableA(marker, body ? body : "");
    return 0;
}

DWORD WINAPI captureCommandThread(void *opaque) {
    CaptureCommand *capture = (CaptureCommand *)opaque;
    capture->context->ExecuteLine(capture->context, capture->command);
    return 0;
}

int executeFunction(ShellContext *ctx, ShellFunction *function, int argc, char **argv) {
    BatchContext *previous = ctx->batch;
    BatchContext call = {0};
    snprintf(call.path, sizeof(call.path), "%s", function->name);
    call.callOrFile = true;
    call.parameters[0] = _strdup(function->name);
    call.argumentCount = argc;
    call.arguments = calloc((size_t)(argc > 0 ? argc : 1), sizeof(char *));
    call.arguments[0] = _strdup(function->name);
    for (int i = 1; i < argc && i < 10; i++) call.parameters[i] = _strdup(argv[i]);
    for (int i = 1; i < argc; i++) call.arguments[i] = _strdup(argv[i]);
    size_t allLength = 1;
    for (int i = 1; i < argc; i++) allLength += strlen(argv[i]) + 1;
    call.allParameters = calloc(allLength, 1);
    for (int i = 1; i < argc; i++) {
        if (i > 1) strcat_s(call.allParameters, allLength, " ");
        strcat_s(call.allParameters, allLength, argv[i]);
    }

    ctx->batch = &call;
    ctx->functionDepth++;
    ctx->returnRequested = false;
    int result = executePosixAst(ctx, function->body);
    if (ctx->returnRequested) result = ctx->returnStatus;
    ctx->returnRequested = false;
    ctx->functionDepth--;
    ctx->batch = previous;
    for (int i = 0; i < 10; i++) free(call.parameters[i]);
    for (int i = 0; i < call.argumentCount; i++) free(call.arguments[i]);
    free(call.arguments);
    free(call.allParameters);
    LPCH environment = GetEnvironmentStringsA();
    char locals[MAX_ARGS][MAX_PATH];
    int localCount = 0;
    if (environment) {
        char prefix[64];
        snprintf(prefix, sizeof(prefix), "XSH_LOCAL_%d_", ctx->functionDepth + 1);
        for (LPCH item = environment; *item && localCount < MAX_ARGS; item += strlen(item) + 1) {
            if (_strnicmp(item, prefix, strlen(prefix)) != 0) continue;
            char *equals = strchr(item, '=');
            size_t length = equals ? (size_t)(equals - item) : strlen(item);
            if (length < sizeof(locals[0])) {
                memcpy(locals[localCount], item, length);
                locals[localCount][length] = '\0';
                localCount++;
            }
        }
        FreeEnvironmentStringsA(environment);
    }
    for (int i = 0; i < localCount; i++) {
        char *encodedName = locals[i] + strlen("XSH_LOCAL_");
        while (*encodedName && *encodedName != '_') encodedName++;
        if (*encodedName == '_') encodedName++;
        char name[256];
        decodeCaseKey(encodedName, name, sizeof(name));
        char value[MAX_ENV_VALUE] = "";
        if (getEnvironmentValue(locals[i], value, sizeof(value)) && value[0])
            setPosixVar(ctx, name, value, -1);
        else unsetPosixVar(ctx, name);
        SetEnvironmentVariableA(locals[i], NULL);
    }
    char attributePrefix[64];
    snprintf(attributePrefix, sizeof(attributePrefix), "XSH_LOCAL_ATTR_%d_",
             ctx->functionDepth + 1);
    LPCH attributeEnvironment = GetEnvironmentStringsA();
    char attributeLocals[MAX_ARGS][MAX_PATH];
    int attributeLocalCount = 0;
    if (attributeEnvironment) {
        for (LPCH item = attributeEnvironment;
             *item && attributeLocalCount < MAX_ARGS; item += strlen(item) + 1) {
            if (_strnicmp(item, attributePrefix, strlen(attributePrefix)) != 0) continue;
            char *equals = strchr(item, '=');
            size_t length = equals ? (size_t)(equals - item) : strlen(item);
            if (length < sizeof(attributeLocals[0])) {
                memcpy(attributeLocals[attributeLocalCount], item, length);
                attributeLocals[attributeLocalCount][length] = '\0';
                attributeLocalCount++;
            }
        }
        FreeEnvironmentStringsA(attributeEnvironment);
    }
    for (int i = 0; i < attributeLocalCount; i++) {
        char name[256];
        decodeCaseKey(attributeLocals[i] + strlen(attributePrefix), name, sizeof(name));
        char oldAttributes[128] = "";
        getEnvironmentValue(attributeLocals[i], oldAttributes, sizeof(oldAttributes));
        char marker[256];
        snprintf(marker, sizeof(marker), "XSH_ATTR_%s", name);
        SetEnvironmentVariableA(marker, oldAttributes[0] ? oldAttributes : NULL);
        SetEnvironmentVariableA(attributeLocals[i], NULL);
    }
    return result;
}

ShellJob *findJob(ShellContext *ctx, int id) {
    for (int i = 0; i < ctx->jobCount; i++)
        if (ctx->jobs[i].id == id) return &ctx->jobs[i];
    return NULL;
}

ShellJob *currentJob(ShellContext *ctx) {
    ShellJob *job = findJob(ctx, ctx->currentJob);
    return job ? job : (ctx->jobCount ? &ctx->jobs[ctx->jobCount - 1] : NULL);
}

ShellJob *resolveJob(ShellContext *ctx, const char *specification) {
    if (!specification || !specification[0] || strcmp(specification, "%%") == 0 ||
        strcmp(specification, "%+") == 0) return currentJob(ctx);
    if (strcmp(specification, "%-") == 0) return findJob(ctx, ctx->previousJob);
    if (specification[0] == '%') {
        const char *value = specification + 1;
        if (isdigit((unsigned char)*value)) return findJob(ctx, atoi(value));
        if (*value == '?') {
            const char *needle = value + 1;
            for (int i = ctx->jobCount - 1; i >= 0; i--)
                if (strstr(ctx->jobs[i].command, needle)) return &ctx->jobs[i];
        } else {
            for (int i = ctx->jobCount - 1; i >= 0; i--)
                if (_strnicmp(ctx->jobs[i].command, value, strlen(value)) == 0)
                    return &ctx->jobs[i];
        }
    }
    if (isdigit((unsigned char)specification[0])) {
        DWORD pid = (DWORD)strtoul(specification, NULL, 10);
        for (int i = 0; i < ctx->jobCount; i++)
            if (ctx->jobs[i].processId == pid) return &ctx->jobs[i];
    }
    return NULL;
}

static bool jobContainsProcess(const ShellJob *job, DWORD processId) {
    for (int i = 0; i < job->processCount; i++)
        if (job->processIds[i] == processId) return true;
    return false;
}

static int collectJobProcesses(ShellJob *job) {
    if (!job) return 0;
    job->processCount = 0;
    job->processIds[job->processCount++] = job->processId;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return job->processCount;
    bool added;
    do {
        added = false;
        PROCESSENTRY32 entry = {0};
        entry.dwSize = sizeof(entry);
        if (!Process32First(snapshot, &entry)) break;
        do {
            if (job->processCount < MAX_JOB_PROCESSES &&
                !jobContainsProcess(job, entry.th32ProcessID) &&
                jobContainsProcess(job, entry.th32ParentProcessID)) {
                job->processIds[job->processCount++] = entry.th32ProcessID;
                added = true;
            }
        } while (Process32Next(snapshot, &entry));
    } while (added);
    CloseHandle(snapshot);
    return job->processCount;
}

void refreshJob(ShellJob *job) {
    if (!job || !job->process || job->state == JOB_DONE) return;
    collectJobProcesses(job);
    bool alive = false;
    for (int i = 0; i < job->processCount; i++) {
        HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, job->processIds[i]);
        if (process) {
            if (WaitForSingleObject(process, 0) != WAIT_OBJECT_0) alive = true;
            CloseHandle(process);
        }
    }
    if (!alive) {
        DWORD code = 0;
        GetExitCodeProcess(job->process, &code);
        job->exitCode = (int)code;
        job->state = JOB_DONE;
    }
}

void refreshJobs(ShellContext *ctx) {
    for (int i = 0; i < ctx->jobCount; i++) refreshJob(&ctx->jobs[i]);
}

void waitForJobCompletion(ShellJob *job) {
    if (!job) return;
    for (;;) {
        refreshJob(job);
        if (job->state == JOB_DONE) return;
        Sleep(20);
    }
}

void removeJob(ShellContext *ctx, ShellJob *job) {
    int index = (int)(job - ctx->jobs);
    int removedId = job->id;
    CloseHandle(job->process);
    CloseHandle(job->thread);
    if (job->inputFd >= 0) _close(job->inputFd);
    if (job->outputFd >= 0) _close(job->outputFd);
    else if (job->inputPipe) CloseHandle(job->inputPipe);
    else if (job->outputPipe) CloseHandle(job->outputPipe);
    memmove(ctx->jobs + index, ctx->jobs + index + 1,
            (ctx->jobCount - index - 1) * sizeof(ctx->jobs[0]));
    ctx->jobCount--;
    if (ctx->currentJob == removedId) {
        ctx->currentJob = ctx->jobCount ? ctx->jobs[ctx->jobCount - 1].id : 0;
        ctx->previousJob = ctx->jobCount > 1 ? ctx->jobs[ctx->jobCount - 2].id : 0;
    } else if (ctx->previousJob == removedId) {
        ctx->previousJob = 0;
    }
}

bool suspendJob(ShellJob *job) {
    if (!job || job->state != JOB_RUNNING) return false;
    collectJobProcesses(job);
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return false;
    THREADENTRY32 entry = {0};
    entry.dwSize = sizeof(entry);
    bool suspended = false;
    if (Thread32First(snapshot, &entry)) {
        do {
            if (jobContainsProcess(job, entry.th32OwnerProcessID)) {
                HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME, FALSE, entry.th32ThreadID);
                if (thread) {
                    if (SuspendThread(thread) != (DWORD)-1) suspended = true;
                    CloseHandle(thread);
                }
            }
        } while (Thread32Next(snapshot, &entry));
    }
    CloseHandle(snapshot);
    if (suspended) job->state = JOB_STOPPED;
    return suspended;
}

bool resumeJob(ShellJob *job) {
    if (!job || job->state != JOB_STOPPED) return false;
    collectJobProcesses(job);
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return false;
    THREADENTRY32 entry = {0};
    entry.dwSize = sizeof(entry);
    bool resumed = false;
    if (Thread32First(snapshot, &entry)) {
        do {
            if (jobContainsProcess(job, entry.th32OwnerProcessID)) {
                HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME, FALSE, entry.th32ThreadID);
                if (thread) {
                    if (ResumeThread(thread) != (DWORD)-1) resumed = true;
                    CloseHandle(thread);
                }

            }
        } while (Thread32Next(snapshot, &entry));
    }
    CloseHandle(snapshot);
    if (resumed) job->state = JOB_RUNNING;
    return resumed;
}

bool terminateJobProcesses(ShellJob *job, UINT exitCode) {
    if (!job) return false;
    collectJobProcesses(job);
    bool terminated = false;
    for (int i = job->processCount - 1; i >= 0; i--) {
        HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, job->processIds[i]);
        if (process) {
            if (TerminateProcess(process, exitCode)) terminated = true;
            CloseHandle(process);
        }
    }
    return terminated;
}

ShellJob *spawnBackgroundJobHandles(ShellContext *ctx, const char *commandLine,
                                           HANDLE childInput, HANDLE childOutput,
                                           HANDLE parentInput, HANDLE parentOutput,
                                           bool coproc, const char *coprocName) {
    if (ctx->jobCount >= MAX_JOBS) {
        fprintf(stderr, "xsh: too many jobs\n");
        return NULL;
    }
    char mutable[MAX_INPUT_BUFFER];
    char application[MAX_PATH] = "";
    WCHAR wideApp[MAX_PATH * 2];
    if (!GetModuleFileNameW(NULL, wideApp, (DWORD)(sizeof(wideApp) / sizeof(wideApp[0]))) ||
        !xshWideToUtf8(wideApp, application, sizeof(application))) return NULL;
    HANDLE snapshot = (ctx->mode == SHELL_MODE_POSIX)
        ? xshCreateSubshellSnapshot(ctx) : NULL;
    char mapArg[64] = "";
    if (snapshot) {
        snprintf(mapArg, sizeof(mapArg), "--subshell-map=%llx",
                 (unsigned long long)(uintptr_t)snapshot);
    }
    if (ctx->mode == SHELL_MODE_POSIX) {
        char *shellArguments[8];
        int argCount = 0;
        shellArguments[argCount++] = application;
        shellArguments[argCount++] = (char *)"--posix";
        if (mapArg[0]) shellArguments[argCount++] = mapArg;
        shellArguments[argCount++] = (char *)"/D";
        shellArguments[argCount++] = (char *)"/Q";
        shellArguments[argCount++] = (char *)"/C";
        shellArguments[argCount++] = (char *)commandLine;
        shellArguments[argCount] = NULL;
        if (!xshBuildWindowsCommandLine(argCount, shellArguments, 0, mutable, sizeof(mutable))) {
            if (snapshot) CloseHandle(snapshot);
            return NULL;
        }
    } else {
        char *shellArguments[] = {
            application, (char *)"--cmd", (char *)"/D", (char *)"/Q",
            (char *)"/C", (char *)commandLine, NULL
        };
        if (!xshBuildWindowsCommandLine(6, shellArguments, 0, mutable, sizeof(mutable))) {
            return NULL;
        }
    }
    PROCESS_INFORMATION process = {0};
    char *envBlock = NULL;
    if (ctx->mode == SHELL_MODE_POSIX &&
        !xshBuildPosixEnvironmentBlock(ctx, &envBlock)) {
        if (snapshot) CloseHandle(snapshot);
        fprintf(stderr, "xsh: unable to build POSIX job environment\n");
        return NULL;
    }
    HANDLE stdOut = childOutput ? childOutput : NULL;
    HANDLE stdErr = childOutput ? childOutput : NULL;
    bool ok = xshCreateSubshellProcess(ctx, application, mutable, envBlock,
                                       childInput, stdOut, stdErr, snapshot,
                                       &process);
    free(envBlock);
    if (snapshot) CloseHandle(snapshot);
    if (!ok) {
        fprintf(stderr, "xsh: %s: command not found\n", commandLine);
        return NULL;
    }
    ShellJob *job = &ctx->jobs[ctx->jobCount++];
    ZeroMemory(job, sizeof(*job));
    job->inputFd = -1;
    job->outputFd = -1;
    ctx->previousJob = ctx->currentJob;
    job->id = ++ctx->nextJobId;
    ctx->currentJob = job->id;
    job->processId = process.dwProcessId;
    job->processGroupId = process.dwProcessId;
    job->process = process.hProcess;
    job->thread = process.hThread;
    job->state = JOB_RUNNING;
    job->processIds[0] = process.dwProcessId;
    job->processCount = 1;
    snprintf(job->command, sizeof(job->command), "%s", commandLine);
    job->inputPipe = parentInput;
    job->outputPipe = parentOutput;
    if (coproc && parentInput)
        job->inputFd = _open_osfhandle((intptr_t)parentInput, _O_WRONLY | _O_BINARY);
    if (coproc && parentOutput)
        job->outputFd = _open_osfhandle((intptr_t)parentOutput, _O_RDONLY | _O_BINARY);
    job->isCoproc = coproc;
    snprintf(job->coprocName, sizeof(job->coprocName), "%s", coprocName ? coprocName : "");
    if (ctx->windowsJob) AssignProcessToJobObject(ctx->windowsJob, process.hProcess);
    if (!ctx->batch && _isatty(_fileno(stdin)))
        printf("[%d] %lu\n", job->id, job->processId);
    return job;
}

ShellJob *spawnBackgroundJob(ShellContext *ctx, const char *commandLine) {
    return spawnBackgroundJobHandles(ctx, commandLine, NULL, NULL, NULL, NULL, false, NULL);
}

