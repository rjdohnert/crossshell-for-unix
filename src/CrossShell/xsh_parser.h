#ifndef XSH_PARSER_H
#define XSH_PARSER_H

#include <stdbool.h>

bool xshFindConditionalOperator(const char *line, const char **operatorPosition,
                                int *length);
bool xshCommandCharacterEscaped(const char *line, const char *position);
int xshParseArguments(char *command, char **argv, int maximum);
int xshParsePosixArguments(char *command, char **argv, int maximum);

#endif
