#ifndef XSH_TYPES_H
#define XSH_TYPES_H

#include <stdbool.h>
#include <windows.h>

#define CROSSSHELL_VERSION "3.0.0"
#define MAX_INPUT_BUFFER 32768
#define MAX_ENV_VALUE 32768
#define MAX_ARGS 256
#define MAX_DIRECTORY_STACK 64
#define MAX_LOCAL_STACK 64
#define MAX_BATCH_LINES 65536
#define MAX_RECURSION_DEPTH 128
#define MAX_POSIX_MOUNTS 64
#define MAX_HISTORY 1000
#define MAX_JOBS 128
#define MAX_FUNCTIONS 512
#define MAX_PIPELINE 64
#define MAX_JOB_PROCESSES 64
#define XSH_QUOTED_STAR '\x1c'
#define XSH_QUOTED_QUESTION '\x1d'
#define XSH_QUOTED_BRACKET '\x1e'

typedef enum ShellMode {
    SHELL_MODE_CMD,
    SHELL_MODE_POSIX
} ShellMode;

typedef enum PosixChildEnvironmentMode {
    POSIX_CHILD_ENV_PRESERVE,
    POSIX_CHILD_ENV_WINDOWS
} PosixChildEnvironmentMode;

typedef enum XshTerminalMode {
    XSH_TERMINAL_AUTO,
    XSH_TERMINAL_ANSI,
    XSH_TERMINAL_WINDOWS
} XshTerminalMode;

typedef struct MountPointReparseData {
    DWORD ReparseTag;
    WORD ReparseDataLength;
    WORD Reserved;
    WORD SubstituteNameOffset;
    WORD SubstituteNameLength;
    WORD PrintNameOffset;
    WORD PrintNameLength;
    WCHAR PathBuffer[1];
} MountPointReparseData;

typedef struct ShellContext ShellContext;

typedef struct ArrayEntry {
    char key[MAX_PATH];
    char value[MAX_ENV_VALUE];
} ArrayEntry;

typedef struct Command {
    const char *name;
    const char *description;
    const char *syntax;
    int (*execute)(ShellContext *ctx, int argc, char **argv, const char *raw);
} Command;

typedef enum SecureCopyResult {
    SECURE_COPY_FAILED,
    SECURE_COPY_OK,
    SECURE_COPY_SKIPPED
} SecureCopyResult;

typedef struct LocalScope {
    char *environment;
    char directory[MAX_PATH];
    bool delayedExpansion;
    bool extensions;
} LocalScope;

typedef struct BatchContext {
    char path[MAX_PATH];
    char **lines;
    int lineCount;
    int lineIndex;
    char *parameters[10];
    char *allParameters;
    char **arguments;
    int argumentCount;
    bool callOrFile;
    int callReturns[64];
    char *callParameters[64][10];
    char *callAllParameters[64];
    int callDepth;
    int shiftCount;
    bool jumped;
} BatchContext;

typedef enum JobState {
    JOB_RUNNING,
    JOB_STOPPED,
    JOB_DONE
} JobState;

typedef struct ShellJob {
    int id;
    DWORD processId;
    HANDLE process;
    HANDLE thread;
    JobState state;
    int exitCode;
    bool notified;
    bool current;
    DWORD processIds[MAX_JOB_PROCESSES];
    int processCount;
    DWORD processGroupId;
    char command[MAX_PATH];
    HANDLE inputPipe;
    HANDLE outputPipe;
    int inputFd;
    int outputFd;
    bool isCoproc;
    char coprocName[128];
} ShellJob;

typedef struct ShellFunction {
    char name[128];
    char *body;
    bool exported;
    bool autoload;
} ShellFunction;

typedef struct CaptureCommand {
    ShellContext *context;
    char command[MAX_INPUT_BUFFER];
} CaptureCommand;

typedef struct LoopContext {
    int breaks;
    int continues;
} LoopContext;

typedef struct PosixVar {
    char *name;
    char *value;
    bool exported;
} PosixVar;

typedef struct PosixMount {
    char logical[MAX_PATH];
    char native[MAX_PATH];
} PosixMountEntry;

struct ShellContext {
    bool running;
    ShellMode mode;
    PosixChildEnvironmentMode posixChildEnvironmentMode;
    XshTerminalMode terminalMode;
    HANDLE terminalModeHandles[2];
    DWORD terminalModeOriginal[2];
    int terminalModeHandleCount;
    int lastExitCode;
    int promptCommandErrorCode;
    char currentDirectory[MAX_PATH];
    char promptFormat[MAX_PATH];
    char directories[MAX_DIRECTORY_STACK][MAX_PATH];
    int directoryCount;
    LocalScope localScopes[MAX_LOCAL_STACK];
    int localDepth;
    BatchContext *batch;
    bool echoCommands;
    bool extensions;
    bool delayedExpansion;
    bool verification;
    bool inPipe;
    bool posixNoGlob;
    char homePath[MAX_PATH];
    char configPath[MAX_PATH];
    char historyPath[MAX_PATH];
    PosixMountEntry mounts[MAX_POSIX_MOUNTS];
    int mountCount;
    char *history[MAX_HISTORY];
    int historyCount;
    ShellJob jobs[MAX_JOBS];
    int jobCount;
    int nextJobId;
    int previousJob;
    int currentJob;
    ShellFunction functions[MAX_FUNCTIONS];
    int functionCount;
    int functionDepth;
    LoopContext loop;
    bool loginShell;
    bool noExec;
    bool cmdExtensions;
    bool exactCmdErrors;
    bool inheritDosExtensions;
    bool cmdPercentExpanded;
    char trapCommands[32][MAX_INPUT_BUFFER];
    bool returnRequested;
    int returnStatus;
    int pipeStatuses[MAX_PIPELINE];
    int pipeStatusCount;
    HANDLE windowsJob;
    HANDLE foregroundProcess;
    DWORD foregroundProcessGroup;
    HANDLE pipelineProcesses[MAX_PIPELINE];
    DWORD pipelineProcessGroups[MAX_PIPELINE];
    int pipelineProcessCount;
    char *completion[256];
    int completionCount;
    int completionIndex;
    int completionStart;
    char completionPrefix[MAX_PATH];
    int executionDepth;
    DWORD rootPid;
    DWORD subshellDepth;
    PosixVar *posixVars;
    int posixVarCount;
    int posixVarCapacity;
    bool fdOpen[10];
    void (*PrintPrompt)(ShellContext *self);
    int (*ExecuteLine)(ShellContext *self, char *line);
};

#endif
