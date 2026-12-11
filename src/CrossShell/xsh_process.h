#ifndef XSH_PROCESS_H
#define XSH_PROCESS_H

#include <stdbool.h>
#include <stddef.h>
#include <windows.h>
#include "xsh_types.h"

typedef int (*XshWin32ErrorCallback)(const char *operation, const char *path,
                                     DWORD error);

bool xshBuildWindowsCommandLine(int argc, char **argv, int start,
                                char *out, size_t outSize);
bool xshBuildPosixCommandLine(int argc, char **argv, int start,
                              char *out, size_t outSize);
int xshSpawnProcessArguments(const char *application, int argc, char **argv,
                             int start, ShellContext *shell,
                             XshWin32ErrorCallback reportError);
bool xshCreateSubshellProcess(const ShellContext *ctx, const char *application,
                              const char *commandLine, const char *envBlock,
                              HANDLE stdIn, HANDLE stdOut, HANDLE stdErr,
                              HANDLE extraHandle, PROCESS_INFORMATION *processOut);
int xshTranslatePosixExitCode(DWORD winExitCode);
int xshLaunchAssociatedDocument(const char *document, const char *arguments);

#endif
