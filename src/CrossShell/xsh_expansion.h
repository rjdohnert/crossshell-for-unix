#ifndef XSH_EXPANSION_H
#define XSH_EXPANSION_H

#include <stdbool.h>
#include <stddef.h>
#include "xsh_types.h"

bool xshExpandLineMode(ShellContext *ctx, const char *input, char *output,
                       size_t outputSize, bool expandPercent,
                       bool expandDelayed, bool processEscapes);
bool xshExpandLine(ShellContext *ctx, const char *input, char *output,
                   size_t outputSize);
bool xshExpandPosixLine(ShellContext *ctx, const char *input, char *output,
                        size_t outputSize);
int xshExpandPosixGlobs(ShellContext *ctx, int argc, char **argv,
                        char storage[MAX_ARGS][MAX_PATH], char **expandedArgv);
void xshRestoreQuotedGlobCharacters(char *text);
bool xshGlobMatches(const char *pattern, const char *name);
bool xshGlobMatchesCase(const char *pattern, const char *name, bool caseInsensitive);

#endif
