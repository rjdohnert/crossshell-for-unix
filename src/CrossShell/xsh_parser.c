#include "xsh_parser.h"

#include <ctype.h>
#include <stddef.h>

bool xshCommandCharacterEscaped(const char *line, const char *position) {
    int carets = 0;
    while (position > line && position[-1] == '^') {
        carets++;
        position--;
    }
    return (carets & 1) != 0;
}

bool xshFindConditionalOperator(const char *line, const char **operatorPosition,
                                int *length) {
    bool singleQuoted = false;
    bool doubleQuoted = false;
    int depth = 0;
    int doubleBracketDepth = 0;
    for (const char *p = line; *p; p++) {
        if (xshCommandCharacterEscaped(line, p)) continue;
        if (p > line + 1 && p[-1] == '>' && isdigit((unsigned char)p[-2])) continue;
        if (*p == '\'' && !doubleQuoted) singleQuoted = !singleQuoted;
        else if (*p == '"' && !singleQuoted) doubleQuoted = !doubleQuoted;
        if (singleQuoted || doubleQuoted) continue;
        if (p[0] == '[' && p[1] == '[' &&
            (p == line || isspace((unsigned char)p[-1])) &&
            isspace((unsigned char)p[2])) {
            doubleBracketDepth++;
            p++;
            continue;
        }
        if (doubleBracketDepth > 0 && p[0] == ']' && p[1] == ']' &&
            isspace((unsigned char)p[-1]) &&
            (!p[2] || isspace((unsigned char)p[2]) || p[2] == ';' ||
             p[2] == '&' || p[2] == '|')) {
            doubleBracketDepth--;
            p++;
            continue;
        }
        if (*p == '(') depth++;
        if (*p == ')') depth--;
        if (depth > 0 || doubleBracketDepth > 0) continue;
        if (*p == '&' && p > line && (p[-1] == '>' || p[-1] == '<')) continue;
        if (*p == '|' && p > line && p[-1] == '>') continue;
        if (p[0] == '&' && p[1] == '&') {
            *operatorPosition = p; *length = 2; return true;
        }
        if (p[0] == '|' && p[1] == '|') {
            *operatorPosition = p; *length = 2; return true;
        }
        if (*p == '&') {
            if (p[1] == '&' || p[1] == '>') continue;
            *operatorPosition = p; *length = 1; return true;
        }
        if (*p == '|') {
            *operatorPosition = p; *length = 1; return true;
        }
    }
    return false;
}

int xshParseArguments(char *command, char **argv, int maximum) {
    int argc = 0;
    char *read = command;
    char *write = command;
    while (*read && argc < maximum - 1) {
        while (*read == ' ' || *read == '\t') read++;
        if (!*read) break;
        argv[argc++] = write;
        bool quoted = false;
        while (*read) {
            if (*read == '^' && read[1] == '"') {
                *write++ = '"';
                read += 2;
            } else if (*read == '"') {
                quoted = !quoted;
                read++;
            } else if (!quoted && (*read == ' ' || *read == '\t')) {
                break;
            } else {
                *write++ = *read++;
            }
        }
        bool hadSeparator = *read != '\0';
        *write++ = '\0';
        if (hadSeparator) read++;
        while (*read == ' ' || *read == '\t') read++;
        if (write < read) write = read;
    }
    argv[argc] = NULL;
    return argc;
}

int xshParsePosixArguments(char *command, char **argv, int maximum) {
    int argc = 0;
    char *read = command, *write = command;
    while (*read && argc < maximum - 1) {
        while (isspace((unsigned char)*read)) read++;
        if (!*read) break;
        argv[argc++] = write;
        char quote = '\0';
        while (*read) {
            if (!quote && isspace((unsigned char)*read)) break;
            if (*read == '\'' || *read == '"') {
                if (!quote) {
                    quote = *read++;
                    continue;
                }
                if (quote == *read) {
                    quote = '\0';
                    read++;
                    continue;
                }
            }
            if (*read == '\\' && quote != '\'' && read[1]) {
                read++;
                if (!quote || *read == '$' || *read == '`' ||
                    *read == '"' || *read == '\\' || *read == '\n')
                    *write++ = *read++;
                else {
                    *write++ = '\\';
                    *write++ = *read++;
                }
                continue;
            }
            *write++ = *read++;
        }
        bool hadSeparator = *read != '\0';
        *write++ = '\0';
        if (hadSeparator) read++;
        if (write < read) write = read;
    }
    argv[argc] = NULL;
    return argc;
}
