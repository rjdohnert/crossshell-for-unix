#ifndef XSH_TERMINAL_H
#define XSH_TERMINAL_H

#include <stddef.h>
#include "xsh_types.h"

void xshPrintPrompt(ShellContext *ctx);
void xshClearCompletionCandidates(ShellContext *ctx);
bool xshReadInteractiveLine(ShellContext *ctx, char *line, size_t lineSize);
bool xshConfigureTerminal(ShellContext *ctx, XshTerminalMode mode,
                          DWORD *errorCode);
void xshRestoreTerminal(ShellContext *ctx);

#endif
