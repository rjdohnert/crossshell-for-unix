#ifndef XSH_PIPELINE_H
#define XSH_PIPELINE_H

#include <stdbool.h>
#include "xsh_types.h"

typedef struct XshPipelineCallbacks {
    int (*executeLine)(ShellContext *ctx, char *line);
    int (*executeSingle)(ShellContext *ctx, char *line);
    int (*executePosixExec)(ShellContext *ctx, int argc, char **argv,
                            const char *raw);
    bool (*expandPosix)(ShellContext *ctx, const char *input, char *output,
                        size_t outputSize);
    int (*parseArguments)(char *command, char **argv);
    int (*parsePosixArguments)(char *command, char **argv);
    bool (*findFunction)(ShellContext *ctx, const char *name);
    int (*reportWin32Error)(const char *operation, const char *path, DWORD error);
    char *(*trim)(char *text);
    bool (*appendText)(char *out, size_t outSize, const char *text);
    Command *commands;
    Command *posixCommands;
} XshPipelineCallbacks;

int xshRedirectAndExecute(ShellContext *ctx, char *line,
                          const XshPipelineCallbacks *callbacks);
int xshExecuteNativePipeline(ShellContext *ctx, char *firstStage,
                             char *remaining,
                             const XshPipelineCallbacks *callbacks);
int xshExecuteSequentialPipeline(ShellContext *ctx, char *left, char *right,
                                 const XshPipelineCallbacks *callbacks);

#endif
