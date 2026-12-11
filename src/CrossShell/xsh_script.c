#include "xsh_internal.h"
#include "xsh_expansion.h"
#include "xsh_parser.h"
#include <ctype.h>
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

int readTextFile(const char *path, char ***outLines, int *count) {
    FILE *file = NULL;
    if (fopen_s(&file, path, "r") != 0) return 1;
    int capacity = 256;
    char **lines = calloc((size_t)capacity, sizeof(char *));
    if (!lines) {
        fclose(file);
        return 1;
    }
    int used = 0;
    char buffer[MAX_INPUT_BUFFER];
    while (fgets(buffer, sizeof(buffer), file)) {
        buffer[strcspn(buffer, "\r\n")] = '\0';
        if (used == capacity) {
            capacity *= 2;
            char **newLines = realloc(lines, (size_t)capacity * sizeof(char *));
            if (!newLines) {
                fclose(file);
                for (int i = 0; i < used; i++) free(lines[i]);
                free(lines);
                return 1;
            }
            lines = newLines;
        }
        lines[used] = _strdup(buffer);
        if (!lines[used]) {
            fclose(file);
            for (int i = 0; i < used; i++) free(lines[i]);
            free(lines);
            return 1;
        }
        used++;
        if (used >= MAX_BATCH_LINES) break;
    }
    fclose(file);
    *outLines = lines;
    *count = used;
    return 0;
}

void releaseBatch(BatchContext *batch) {
    if (!batch) return;
    for (int i = 0; i < batch->lineCount; i++) free(batch->lines[i]);
    for (int i = 0; i < 10; i++) free(batch->parameters[i]);
    for (int i = 0; i < batch->argumentCount; i++) free(batch->arguments[i]);
    for (int call = 0; call < batch->callDepth; call++) {
        for (int i = 0; i < 10; i++) free(batch->callParameters[call][i]);
        free(batch->callAllParameters[call]);
    }
    free(batch->arguments);
    free(batch->lines);
    free(batch->allParameters);
    free(batch);
}

int findBatchLabel(BatchContext *batch, const char *label) {
    if (!label) return -1;
    if (label[0] == ':') label++;
    for (int i = 0; i < batch->lineCount; i++) {
        const char *line = trim(batch->lines[i]);
        if (line[0] == ':' && line[1] != ':') {
            char labelName[MAX_PATH];
            snprintf(labelName, sizeof(labelName), "%s", line + 1);
            char *comment = strstr(labelName, " &");
            if (comment) *comment = '\0';
            if (_stricmp(trim(labelName), label) == 0)
                return i;
        }
    }
    return -1;
}

int commandParenthesisBalance(const char *line) {
    bool quoted = false;
    int balance = 0;
    for (const char *cursor = line; *cursor; cursor++) {
        if (*cursor == '^' && cursor[1]) {
            cursor++;
            continue;
        }
        if (*cursor == '"') quoted = !quoted;
        else if (!quoted && *cursor == '(') balance++;
        else if (!quoted && *cursor == ')') balance--;
    }
    return balance;
}

int ExecuteBatch(ShellContext *ctx, const char *path, int argc, char **argv, bool asCall) {
    BatchContext *batch = calloc(1, sizeof(BatchContext));
    snprintf(batch->path, sizeof(batch->path), "%s", path);
    batch->parameters[0] = _strdup(path);
    batch->callOrFile = asCall;
    batch->argumentCount = argc > 0 ? argc : 1;
    batch->arguments = calloc((size_t)batch->argumentCount, sizeof(char *));
    batch->arguments[0] = _strdup(path);
    for (int i = 1; i < argc; i++) batch->arguments[i] = _strdup(argv[i]);
    size_t allSize = 1;
    for (int i = 1; i < argc; i++) allSize += strlen(argv[i]) + 1;
    batch->allParameters = calloc(allSize, 1);
    for (int i = 1; i < argc && i < 10; i++)
        batch->parameters[i] = _strdup(argv[i]);
    for (int i = 1; i < argc; i++) {
        if (i > 1) strcat_s(batch->allParameters, allSize, " ");
        strcat_s(batch->allParameters, allSize, argv[i]);
    }
    if (readTextFile(path, &batch->lines, &batch->lineCount) != 0) {
        fprintf(stderr, "The system cannot find the batch label specified - %s\n", path);
        releaseBatch(batch);
        return 1;
    }
    BatchContext *previous = ctx->batch;
    int localDepth = ctx->localDepth;
    ctx->batch = batch;
    int result = 0;
    for (; batch->lineIndex < batch->lineCount && ctx->running; batch->lineIndex++) {
        char *line = batch->lines[batch->lineIndex];
        if (ctx->echoCommands && line[0] != '@') printf("%s\n", line);
        char copy[MAX_INPUT_BUFFER];
        snprintf(copy, sizeof(copy), "%s", line[0] == '@' ? line + 1 : line);
        char *command = trim(copy);
        if (!*command || command[0] == ':' || command[0] == ';') continue;
        while (strlen(command) > 0 && command[strlen(command) - 1] == '^' &&
               batch->lineIndex + 1 < batch->lineCount) {
            command[strlen(command) - 1] = '\0';
            char *continuation = batch->lines[++batch->lineIndex];
            if (ctx->echoCommands && continuation[0] != '@') printf("%s\n", continuation);
            if (!appendText(copy, sizeof(copy),
                            continuation[0] == '@' ? continuation + 1 : continuation)) {
                result = 1;
                break;
            }
            command = trim(copy);
        }
        int balance = commandParenthesisBalance(command);
        while (balance > 0 && batch->lineIndex + 1 < batch->lineCount) {
            char *continuation = batch->lines[++batch->lineIndex];
            if (ctx->echoCommands && continuation[0] != '@') printf("%s\n", continuation);
            char trimmedCont[MAX_INPUT_BUFFER];
            snprintf(trimmedCont, sizeof(trimmedCont), "%s", continuation);
            char *tc = trim(trimmedCont);
            appendText(copy, sizeof(copy), "\n");
            appendText(copy, sizeof(copy),
                       continuation[0] == '@' ? continuation + 1 : continuation);
            if (tc[0] != ':' && _strnicmp(tc, "rem ", 4) != 0 && _stricmp(tc, "rem") != 0)
                balance += commandParenthesisBalance(continuation);
        }
        command = trim(copy);
        batch->jumped = false;
        result = ctx->ExecuteLine(ctx, command);
        if (result != 0) ctx->lastExitCode = result;
    }
    while (ctx->localDepth > localDepth)
        CmdEndlocal(ctx, 1, (char *[]){"endlocal", NULL}, "endlocal");
    ctx->batch = previous;
    releaseBatch(batch);
    return result;
}

int executePosixBlock(ShellContext *ctx, char **lines, int first, int last);

/* =========================================================================
 * Recursive-Descent POSIX Shell AST Lexer, Parser, and Evaluator
 * ========================================================================= */

typedef enum PosixTokenKind {
    PTOK_EOF = 0,
    PTOK_NEWLINE,
    PTOK_SEMI,
    PTOK_AMP,
    PTOK_AND_IF,
    PTOK_OR_IF,
    PTOK_PIPE,
    PTOK_LPAREN,
    PTOK_RPAREN,
    PTOK_DSEMI,
    PTOK_SEMI_AND,
    PTOK_DSEMI_AND,
    PTOK_WORD
} PosixTokenKind;

typedef struct PosixToken {
    PosixTokenKind kind;
    size_t start;
    size_t end;
    bool quoted;
} PosixToken;

typedef struct PosixLexer {
    const char *src;
    size_t len;
    PosixToken *tokens;
    int count;
    int capacity;
} PosixLexer;

static bool pushPosixToken(PosixLexer *lex, PosixTokenKind kind,
                           size_t start, size_t end, bool quoted) {
    if (lex->count == lex->capacity) {
        int nextCap = lex->capacity ? lex->capacity * 2 : 64;
        PosixToken *next = realloc(lex->tokens, (size_t)nextCap * sizeof(PosixToken));
        if (!next) return false;
        lex->tokens = next;
        lex->capacity = nextCap;
    }
    lex->tokens[lex->count++] = (PosixToken){kind, start, end, quoted};
    return true;
}

static size_t scanBalancedSub(const char *src, size_t pos, size_t len,
                              char openCh, char closeCh) {
    int depth = 1;
    bool sq = false, dq = false;
    pos++;
    while (pos < len && depth > 0) {
        char c = src[pos];
        if (c == '\\' && !sq && pos + 1 < len) {
            pos += 2;
            continue;
        }
        if (c == '\'' && !dq) sq = !sq;
        else if (c == '"' && !sq) dq = !dq;
        else if (!sq && !dq) {
            if (c == openCh) depth++;
            else if (c == closeCh) depth--;
        }
        pos++;
    }
    return pos;
}

static bool tokenizePosixSource(const char *src, PosixLexer *lex) {
    memset(lex, 0, sizeof(*lex));
    lex->src = src;
    lex->len = strlen(src);
    size_t pos = 0;
    while (pos < lex->len) {
        char c = src[pos];
        if (c == ' ' || c == '\t' || c == '\r') {
            pos++;
            continue;
        }
        if (c == '\\' && pos + 1 < lex->len && src[pos + 1] == '\n') {
            pos += 2;
            continue;
        }
        if (c == '#') {
            while (pos < lex->len && src[pos] != '\n') pos++;
            continue;
        }
        if (c == '\n') {
            if (!pushPosixToken(lex, PTOK_NEWLINE, pos, pos + 1, false)) return false;
            pos++;
            continue;
        }
        if (c == ';') {
            if (pos + 2 < lex->len && src[pos + 1] == ';' && src[pos + 2] == '&') {
                if (!pushPosixToken(lex, PTOK_DSEMI_AND, pos, pos + 3, false)) return false;
                pos += 3;
            } else if (pos + 1 < lex->len && src[pos + 1] == '&') {
                if (!pushPosixToken(lex, PTOK_SEMI_AND, pos, pos + 2, false)) return false;
                pos += 2;
            } else if (pos + 1 < lex->len && src[pos + 1] == ';') {
                if (!pushPosixToken(lex, PTOK_DSEMI, pos, pos + 2, false)) return false;
                pos += 2;
            } else {
                if (!pushPosixToken(lex, PTOK_SEMI, pos, pos + 1, false)) return false;
                pos++;
            }
            continue;
        }
        if (c == '&') {
            if (pos + 1 < lex->len && src[pos + 1] == '&') {
                if (!pushPosixToken(lex, PTOK_AND_IF, pos, pos + 2, false)) return false;
                pos += 2;
            } else {
                if (!pushPosixToken(lex, PTOK_AMP, pos, pos + 1, false)) return false;
                pos++;
            }
            continue;
        }
        if (c == '|') {
            if (pos + 1 < lex->len && src[pos + 1] == '|') {
                if (!pushPosixToken(lex, PTOK_OR_IF, pos, pos + 2, false)) return false;
                pos += 2;
            } else {
                if (!pushPosixToken(lex, PTOK_PIPE, pos, pos + 1, false)) return false;
                pos++;
            }
            continue;
        }
        if (c == '(') {
            if (pos + 1 < lex->len && src[pos + 1] == '(') {
                size_t scan = scanBalancedSub(src, pos, lex->len, '(', ')');
                if (scan <= lex->len && scan >= pos + 4 && src[scan - 2] == ')') {
                    if (!pushPosixToken(lex, PTOK_WORD, pos, scan, true)) return false;
                    pos = scan;
                    continue;
                }
            }
            if (!pushPosixToken(lex, PTOK_LPAREN, pos, pos + 1, false)) return false;
            pos++;
            continue;
        }
        if (c == ')') {
            if (!pushPosixToken(lex, PTOK_RPAREN, pos, pos + 1, false)) return false;
            pos++;
            continue;
        }
        /* Word token */
        size_t start = pos;
        bool quoted = false;
        while (pos < lex->len) {
            c = src[pos];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n' ||
                c == ';' || c == ')')
                break;
            if (c == '(') {
                if (pos > start && src[pos - 1] == '=') {
                    quoted = true;
                    pos = scanBalancedSub(src, pos, lex->len, '(', ')');
                    continue;
                }
                break;
            }
            if (c == '&') {
                if (pos > start && (src[pos - 1] == '>' || src[pos - 1] == '<')) {
                    pos++;
                    continue;
                }
                break;
            }
            if (c == '|') {
                if (pos > start && src[pos - 1] == '>') {
                    pos++;
                    continue;
                }
                break;
            }
            if (c == '\\' && pos + 1 < lex->len) {
                quoted = true;
                if (src[pos + 1] == '\n') pos += 2;
                else pos += 2;
                continue;
            }
            if (c == '\'') {
                quoted = true;
                pos++;
                while (pos < lex->len && src[pos] != '\'') pos++;
                if (pos < lex->len) pos++;
                continue;
            }
            if (c == '"') {
                quoted = true;
                pos++;
                while (pos < lex->len && src[pos] != '"') {
                    if (src[pos] == '\\' && pos + 1 < lex->len) {
                        pos += 2;
                        continue;
                    }
                    if (src[pos] == '$' && pos + 1 < lex->len) {
                        if (src[pos + 1] == '(') {
                            pos = scanBalancedSub(src, pos + 1, lex->len, '(', ')');
                            continue;
                        }
                        if (src[pos + 1] == '{') {
                            pos = scanBalancedSub(src, pos + 1, lex->len, '{', '}');
                            continue;
                        }
                    }
                    if (src[pos] == '`') {
                        pos++;
                        while (pos < lex->len && src[pos] != '`') {
                            if (src[pos] == '\\' && pos + 1 < lex->len) pos += 2;
                            else pos++;
                        }
                        if (pos < lex->len) pos++;
                        continue;
                    }
                    pos++;
                }
                if (pos < lex->len) pos++;
                continue;
            }
            if ((c == '$' || c == '<' || c == '>') && pos + 1 < lex->len && src[pos + 1] == '(') {
                quoted = true;
                pos = scanBalancedSub(src, pos + 1, lex->len, '(', ')');
                continue;
            }
            if (c == '$' && pos + 1 < lex->len && src[pos + 1] == '{') {
                pos = scanBalancedSub(src, pos + 1, lex->len, '{', '}');
                continue;
            }
            if (c == '$' && pos + 1 < lex->len && src[pos + 1] == '\'') {
                quoted = true;
                pos += 2;
                while (pos < lex->len && src[pos] != '\'') {
                    if (src[pos] == '\\' && pos + 1 < lex->len) pos += 2;
                    else pos++;
                }
                if (pos < lex->len) pos++;
                continue;
            }
            if (c == '`') {
                pos++;
                while (pos < lex->len && src[pos] != '`') {
                    if (src[pos] == '\\' && pos + 1 < lex->len) pos += 2;
                    else pos++;
                }
                if (pos < lex->len) pos++;
                continue;
            }
            pos++;
        }
        if (!pushPosixToken(lex, PTOK_WORD, start, pos, quoted)) return false;
    }
    return pushPosixToken(lex, PTOK_EOF, lex->len, lex->len, false);
}

static bool tokenEquals(const PosixLexer *lex, int idx, const char *kw) {
    if (idx >= lex->count) return false;
    const PosixToken *t = &lex->tokens[idx];
    if (t->kind != PTOK_WORD || t->quoted) return false;
    size_t klen = strlen(kw);
    return (t->end - t->start) == klen &&
           strncmp(lex->src + t->start, kw, klen) == 0;
}

static bool tokenIsRawText(const PosixLexer *lex, int idx, const char *txt) {
    if (idx >= lex->count) return false;
    const PosixToken *t = &lex->tokens[idx];
    if (t->kind != PTOK_WORD) return false;
    size_t klen = strlen(txt);
    return (t->end - t->start) == klen &&
           strncmp(lex->src + t->start, txt, klen) == 0;
}

static char *sliceTokens(const PosixLexer *lex, int firstTok, int lastTok) {
    if (firstTok > lastTok || firstTok >= lex->count) return _strdup("");
    size_t s = lex->tokens[firstTok].start;
    size_t e = lex->tokens[lastTok].end;
    if (e < s) return _strdup("");
    size_t n = e - s;
    char *out = malloc(n + 1);
    if (!out) return NULL;
    memcpy(out, lex->src + s, n);
    out[n] = '\0';
    return out;
}

typedef enum PosixAstKind {
    AST_LIST,
    AST_ANDOR,
    AST_PIPELINE,
    AST_SIMPLE,
    AST_SUBSHELL,
    AST_BRACE_GROUP,
    AST_IF,
    AST_WHILE,
    AST_FOR,
    AST_CASE,
    AST_SELECT,
    AST_FUNCTION
} PosixAstKind;

typedef struct PosixAstNode PosixAstNode;

typedef struct PosixCaseArm {
    char **patterns;
    int patternCount;
    PosixAstNode *body;
    int termKind; /* 0=;;, 1=;&, 2=;;& */
} PosixCaseArm;

struct PosixAstNode {
    PosixAstKind kind;
    char *redirections;
    union {
        struct {
            PosixAstNode **items;
            bool *background;
            char **rawSlices;
            int count;
        } list;
        struct {
            PosixAstNode **items;
            bool *isAnd;
            int count;
        } andOr;
        struct {
            PosixAstNode **stages;
            int count;
            bool negated;
            char *rawPipeline;
        } pipeline;
        struct {
            char *text;
        } simple;
        struct {
            char *bodyText;
        } subshell;
        struct {
            PosixAstNode *body;
        } braceGroup;
        struct {
            PosixAstNode **conds;
            PosixAstNode **bodies;
            int branchCount;
            PosixAstNode *elseBody;
        } ifStmt;
        struct {
            bool isUntil;
            PosixAstNode *cond;
            PosixAstNode *body;
        } whileStmt;
        struct {
            char *varName;
            bool isArith;
            char *arithInit;
            char *arithCond;
            char *arithStep;
            bool hasIn;
            char *wordsText;
            PosixAstNode *body;
        } forStmt;
        struct {
            char *wordText;
            PosixCaseArm *arms;
            int armCount;
        } caseStmt;
        struct {
            char *varName;
            bool hasIn;
            char *wordsText;
            PosixAstNode *body;
        } selectStmt;
        struct {
            char *name;
            char *bodyText;
        } funcDef;
    } u;
};

static void freePosixAst(PosixAstNode *node) {
    if (!node) return;
    free(node->redirections);
    switch (node->kind) {
        case AST_LIST:
            for (int i = 0; i < node->u.list.count; i++) {
                freePosixAst(node->u.list.items[i]);
                free(node->u.list.rawSlices[i]);
            }
            free(node->u.list.items);
            free(node->u.list.background);
            free(node->u.list.rawSlices);
            break;
        case AST_ANDOR:
            for (int i = 0; i < node->u.andOr.count; i++)
                freePosixAst(node->u.andOr.items[i]);
            free(node->u.andOr.items);
            free(node->u.andOr.isAnd);
            break;
        case AST_PIPELINE:
            for (int i = 0; i < node->u.pipeline.count; i++)
                freePosixAst(node->u.pipeline.stages[i]);
            free(node->u.pipeline.stages);
            free(node->u.pipeline.rawPipeline);
            break;
        case AST_SIMPLE:
            free(node->u.simple.text);
            break;
        case AST_SUBSHELL:
            free(node->u.subshell.bodyText);
            break;
        case AST_BRACE_GROUP:
            freePosixAst(node->u.braceGroup.body);
            break;
        case AST_IF:
            for (int i = 0; i < node->u.ifStmt.branchCount; i++) {
                freePosixAst(node->u.ifStmt.conds[i]);
                freePosixAst(node->u.ifStmt.bodies[i]);
            }
            free(node->u.ifStmt.conds);
            free(node->u.ifStmt.bodies);
            freePosixAst(node->u.ifStmt.elseBody);
            break;
        case AST_WHILE:
            freePosixAst(node->u.whileStmt.cond);
            freePosixAst(node->u.whileStmt.body);
            break;
        case AST_FOR:
            free(node->u.forStmt.varName);
            free(node->u.forStmt.arithInit);
            free(node->u.forStmt.arithCond);
            free(node->u.forStmt.arithStep);
            free(node->u.forStmt.wordsText);
            freePosixAst(node->u.forStmt.body);
            break;
        case AST_CASE:
            free(node->u.caseStmt.wordText);
            for (int i = 0; i < node->u.caseStmt.armCount; i++) {
                for (int j = 0; j < node->u.caseStmt.arms[i].patternCount; j++)
                    free(node->u.caseStmt.arms[i].patterns[j]);
                free(node->u.caseStmt.arms[i].patterns);
                freePosixAst(node->u.caseStmt.arms[i].body);
            }
            free(node->u.caseStmt.arms);
            break;
        case AST_SELECT:
            free(node->u.selectStmt.varName);
            free(node->u.selectStmt.wordsText);
            freePosixAst(node->u.selectStmt.body);
            break;
        case AST_FUNCTION:
            free(node->u.funcDef.name);
            free(node->u.funcDef.bodyText);
            break;
    }
    free(node);
}

typedef struct PosixParser {
    const PosixLexer *lex;
    int pos;
    int depth;
    bool error;
} PosixParser;

static void skipNewlines(PosixParser *p) {
    while (p->pos < p->lex->count && p->lex->tokens[p->pos].kind == PTOK_NEWLINE)
        p->pos++;
}

static bool isListStopToken(PosixParser *p, const char *stopKeywords[]) {
    PosixTokenKind k = p->lex->tokens[p->pos].kind;
    if (k == PTOK_EOF || k == PTOK_RPAREN ||
        k == PTOK_DSEMI || k == PTOK_SEMI_AND || k == PTOK_DSEMI_AND)
        return true;
    if (stopKeywords) {
        for (int i = 0; stopKeywords[i]; i++) {
            if (tokenEquals(p->lex, p->pos, stopKeywords[i])) return true;
        }
    }
    return false;
}

static PosixAstNode *parseCompoundList(PosixParser *p, const char *stopKeywords[]);

static char *parseOptionalRedirections(PosixParser *p) {
    int startTok = p->pos;
    int endTok = startTok - 1;
    while (p->pos < p->lex->count && p->lex->tokens[p->pos].kind == PTOK_WORD) {
        char *w = sliceTokens(p->lex, p->pos, p->pos);
        if (!w) break;
        const char *s = w;
        while (isdigit((unsigned char)*s)) s++;
        bool isRedir = (*s == '>' || *s == '<');
        free(w);
        if (!isRedir) break;
        endTok = p->pos;
        p->pos++;
        /* If redirection operator had space before filename, consume filename word */
        if (p->pos < p->lex->count && p->lex->tokens[p->pos].kind == PTOK_WORD) {
            char *op = sliceTokens(p->lex, endTok, endTok);
            size_t oplen = op ? strlen(op) : 0;
            bool needsTarget = oplen > 0 && (op[oplen - 1] == '>' || op[oplen - 1] == '<' ||
                                             op[oplen - 1] == '|');
            free(op);
            if (needsTarget) {
                endTok = p->pos;
                p->pos++;
            }
        }
    }
    if (endTok < startTok) return NULL;
    return sliceTokens(p->lex, startTok, endTok);
}

static PosixAstNode *parseCommand(PosixParser *p) {
    if (++p->depth > MAX_RECURSION_DEPTH) {
        p->error = true;
        p->depth--;
        return NULL;
    }
    skipNewlines(p);
    PosixTokenKind k = p->lex->tokens[p->pos].kind;
    if (k == PTOK_EOF) {
        p->depth--;
        return NULL;
    }

    /* Subshell: ( list ) */
    if (k == PTOK_LPAREN) {
        p->pos++;
        int bodyStart = p->pos;
        int parenDepth = 1;
        while (p->pos < p->lex->count && p->lex->tokens[p->pos].kind != PTOK_EOF && parenDepth > 0) {
            if (p->lex->tokens[p->pos].kind == PTOK_LPAREN) parenDepth++;
            else if (p->lex->tokens[p->pos].kind == PTOK_RPAREN) parenDepth--;
            if (parenDepth > 0) p->pos++;
        }
        if (parenDepth != 0) {
            p->error = true;
            p->depth--;
            return NULL;
        }
        int bodyEnd = p->pos - 1;
        p->pos++; /* consume ')' */
        PosixAstNode *node = calloc(1, sizeof(PosixAstNode));
        node->kind = AST_SUBSHELL;
        node->u.subshell.bodyText = sliceTokens(p->lex, bodyStart, bodyEnd);
        node->redirections = parseOptionalRedirections(p);
        p->depth--;
        return node;
    }

    /* Brace group: { list } */
    if (tokenEquals(p->lex, p->pos, "{")) {
        p->pos++;
        const char *stops[] = {"}", NULL};
        PosixAstNode *body = parseCompoundList(p, stops);
        if (!tokenEquals(p->lex, p->pos, "}")) {
            freePosixAst(body);
            p->error = true;
            p->depth--;
            return NULL;
        }
        p->pos++;
        PosixAstNode *node = calloc(1, sizeof(PosixAstNode));
        node->kind = AST_BRACE_GROUP;
        node->u.braceGroup.body = body;
        node->redirections = parseOptionalRedirections(p);
        p->depth--;
        return node;
    }

    /* if ... then ... (elif ... then ...)* (else ...)? fi */
    if (tokenEquals(p->lex, p->pos, "if")) {
        p->pos++;
        PosixAstNode *node = calloc(1, sizeof(PosixAstNode));
        node->kind = AST_IF;
        int cap = 4;
        node->u.ifStmt.conds = calloc((size_t)cap, sizeof(PosixAstNode *));
        node->u.ifStmt.bodies = calloc((size_t)cap, sizeof(PosixAstNode *));
        for (;;) {
            const char *condStops[] = {"then", NULL};
            PosixAstNode *cond = parseCompoundList(p, condStops);
            if (!tokenEquals(p->lex, p->pos, "then")) {
                freePosixAst(cond);
                freePosixAst(node);
                p->error = true;
                p->depth--;
                return NULL;
            }
            p->pos++;
            const char *bodyStops[] = {"elif", "else", "fi", NULL};
            PosixAstNode *body = parseCompoundList(p, bodyStops);
            if (node->u.ifStmt.branchCount == cap) {
                cap *= 2;
                node->u.ifStmt.conds = realloc(node->u.ifStmt.conds, (size_t)cap * sizeof(PosixAstNode *));
                node->u.ifStmt.bodies = realloc(node->u.ifStmt.bodies, (size_t)cap * sizeof(PosixAstNode *));
            }
            node->u.ifStmt.conds[node->u.ifStmt.branchCount] = cond;
            node->u.ifStmt.bodies[node->u.ifStmt.branchCount] = body;
            node->u.ifStmt.branchCount++;
            if (tokenEquals(p->lex, p->pos, "elif")) {
                p->pos++;
                continue;
            }
            break;
        }
        if (tokenEquals(p->lex, p->pos, "else")) {
            p->pos++;
            const char *elseStops[] = {"fi", NULL};
            node->u.ifStmt.elseBody = parseCompoundList(p, elseStops);
        }
        if (!tokenEquals(p->lex, p->pos, "fi")) {
            freePosixAst(node);
            p->error = true;
            p->depth--;
            return NULL;
        }
        p->pos++;
        node->redirections = parseOptionalRedirections(p);
        p->depth--;
        return node;
    }

    /* while / until */
    if (tokenEquals(p->lex, p->pos, "while") || tokenEquals(p->lex, p->pos, "until")) {
        bool isUntil = tokenEquals(p->lex, p->pos, "until");
        p->pos++;
        const char *condStops[] = {"do", NULL};
        PosixAstNode *cond = parseCompoundList(p, condStops);
        if (!tokenEquals(p->lex, p->pos, "do")) {
            freePosixAst(cond);
            p->error = true;
            p->depth--;
            return NULL;
        }
        p->pos++;
        const char *bodyStops[] = {"done", NULL};
        PosixAstNode *body = parseCompoundList(p, bodyStops);
        if (!tokenEquals(p->lex, p->pos, "done")) {
            freePosixAst(cond);
            freePosixAst(body);
            p->error = true;
            p->depth--;
            return NULL;
        }
        p->pos++;
        PosixAstNode *node = calloc(1, sizeof(PosixAstNode));
        node->kind = AST_WHILE;
        node->u.whileStmt.isUntil = isUntil;
        node->u.whileStmt.cond = cond;
        node->u.whileStmt.body = body;
        node->redirections = parseOptionalRedirections(p);
        p->depth--;
        return node;
    }

    /* for / select */
    if (tokenEquals(p->lex, p->pos, "for") || tokenEquals(p->lex, p->pos, "select")) {
        bool isSelect = tokenEquals(p->lex, p->pos, "select");
        p->pos++;
        skipNewlines(p);
        PosixAstNode *node = calloc(1, sizeof(PosixAstNode));
        if (!isSelect && p->pos < p->lex->count &&
            p->lex->tokens[p->pos].kind == PTOK_WORD &&
            p->lex->tokens[p->pos].end - p->lex->tokens[p->pos].start >= 4 &&
            strncmp(p->lex->src + p->lex->tokens[p->pos].start, "((", 2) == 0) {
            char *arith = sliceTokens(p->lex, p->pos, p->pos);
            p->pos++;
            size_t alen = strlen(arith);
            if (alen < 4 || arith[alen - 1] != ')' || arith[alen - 2] != ')') {
                free(arith);
                free(node);
                p->error = true;
                p->depth--;
                return NULL;
            }
            arith[alen - 2] = '\0';
            char *inner = arith + 2;
            char *s1 = strchr(inner, ';');
            char *s2 = s1 ? strchr(s1 + 1, ';') : NULL;
            if (!s1 || !s2) {
                free(arith);
                free(node);
                p->error = true;
                p->depth--;
                return NULL;
            }
            *s1 = '\0';
            *s2 = '\0';
            node->kind = AST_FOR;
            node->u.forStmt.isArith = true;
            node->u.forStmt.arithInit = _strdup(trim(inner));
            node->u.forStmt.arithCond = _strdup(trim(s1 + 1));
            node->u.forStmt.arithStep = _strdup(trim(s2 + 1));
            free(arith);
            while (p->pos < p->lex->count &&
                   (p->lex->tokens[p->pos].kind == PTOK_SEMI ||
                    p->lex->tokens[p->pos].kind == PTOK_NEWLINE))
                p->pos++;
        } else {
            if (p->pos >= p->lex->count || p->lex->tokens[p->pos].kind != PTOK_WORD) {
                free(node);
                p->error = true;
                p->depth--;
                return NULL;
            }
            char *varName = sliceTokens(p->lex, p->pos, p->pos);
            p->pos++;
            skipNewlines(p);
            bool hasIn = false;
            char *wordsText = NULL;
            if (tokenEquals(p->lex, p->pos, "in")) {
                hasIn = true;
                p->pos++;
                int wStart = p->pos;
                int wEnd = wStart - 1;
                while (p->pos < p->lex->count &&
                       p->lex->tokens[p->pos].kind != PTOK_SEMI &&
                       p->lex->tokens[p->pos].kind != PTOK_NEWLINE &&
                       p->lex->tokens[p->pos].kind != PTOK_EOF &&
                       !tokenEquals(p->lex, p->pos, "do")) {
                    wEnd = p->pos;
                    p->pos++;
                }
                wordsText = wEnd >= wStart ? sliceTokens(p->lex, wStart, wEnd) : _strdup("");
            }
            while (p->pos < p->lex->count &&
                   (p->lex->tokens[p->pos].kind == PTOK_SEMI ||
                    p->lex->tokens[p->pos].kind == PTOK_NEWLINE))
                p->pos++;
            if (isSelect) {
                node->kind = AST_SELECT;
                node->u.selectStmt.varName = varName;
                node->u.selectStmt.hasIn = hasIn;
                node->u.selectStmt.wordsText = wordsText;
            } else {
                node->kind = AST_FOR;
                node->u.forStmt.varName = varName;
                node->u.forStmt.hasIn = hasIn;
                node->u.forStmt.wordsText = wordsText;
            }
        }
        if (!tokenEquals(p->lex, p->pos, "do")) {
            freePosixAst(node);
            p->error = true;
            p->depth--;
            return NULL;
        }
        p->pos++;
        const char *bodyStops[] = {"done", NULL};
        PosixAstNode *body = parseCompoundList(p, bodyStops);
        if (!tokenEquals(p->lex, p->pos, "done")) {
            freePosixAst(body);
            freePosixAst(node);
            p->error = true;
            p->depth--;
            return NULL;
        }
        p->pos++;
        if (isSelect) node->u.selectStmt.body = body;
        else node->u.forStmt.body = body;
        node->redirections = parseOptionalRedirections(p);
        p->depth--;
        return node;
    }

    /* case expr in ... esac */
    if (tokenEquals(p->lex, p->pos, "case")) {
        p->pos++;
        if (p->pos >= p->lex->count || p->lex->tokens[p->pos].kind != PTOK_WORD) {
            p->error = true;
            p->depth--;
            return NULL;
        }
        char *wordText = sliceTokens(p->lex, p->pos, p->pos);
        p->pos++;
        skipNewlines(p);
        if (!tokenEquals(p->lex, p->pos, "in")) {
            free(wordText);
            p->error = true;
            p->depth--;
            return NULL;
        }
        p->pos++;
        skipNewlines(p);
        PosixAstNode *node = calloc(1, sizeof(PosixAstNode));
        node->kind = AST_CASE;
        node->u.caseStmt.wordText = wordText;
        int armCap = 4;
        node->u.caseStmt.arms = calloc((size_t)armCap, sizeof(PosixCaseArm));
        while (p->pos < p->lex->count && p->lex->tokens[p->pos].kind != PTOK_EOF &&
               !tokenEquals(p->lex, p->pos, "esac")) {
            if (p->lex->tokens[p->pos].kind == PTOK_LPAREN) p->pos++;
            int patCap = 4;
            char **pats = calloc((size_t)patCap, sizeof(char *));
            int patCount = 0;
            while (p->pos < p->lex->count && p->lex->tokens[p->pos].kind == PTOK_WORD) {
                if (patCount == patCap) {
                    patCap *= 2;
                    pats = realloc(pats, (size_t)patCap * sizeof(char *));
                }
                pats[patCount++] = sliceTokens(p->lex, p->pos, p->pos);
                p->pos++;
                if (p->lex->tokens[p->pos].kind == PTOK_PIPE) {
                    p->pos++;
                    continue;
                }
                break;
            }
            if (p->lex->tokens[p->pos].kind != PTOK_RPAREN) {
                for (int j = 0; j < patCount; j++) free(pats[j]);
                free(pats);
                freePosixAst(node);
                p->error = true;
                p->depth--;
                return NULL;
            }
            p->pos++; /* consume ')' */
            const char *armStops[] = {"esac", NULL};
            PosixAstNode *armBody = parseCompoundList(p, armStops);
            int termKind = 0;
            if (p->lex->tokens[p->pos].kind == PTOK_DSEMI) {
                termKind = 0;
                p->pos++;
            } else if (p->lex->tokens[p->pos].kind == PTOK_SEMI_AND) {
                termKind = 1;
                p->pos++;
            } else if (p->lex->tokens[p->pos].kind == PTOK_DSEMI_AND) {
                termKind = 2;
                p->pos++;
            }
            skipNewlines(p);
            if (node->u.caseStmt.armCount == armCap) {
                armCap *= 2;
                node->u.caseStmt.arms = realloc(node->u.caseStmt.arms,
                                                (size_t)armCap * sizeof(PosixCaseArm));
            }
            node->u.caseStmt.arms[node->u.caseStmt.armCount++] =
                (PosixCaseArm){pats, patCount, armBody, termKind};
        }
        if (!tokenEquals(p->lex, p->pos, "esac")) {
            freePosixAst(node);
            p->error = true;
            p->depth--;
            return NULL;
        }
        p->pos++;
        node->redirections = parseOptionalRedirections(p);
        p->depth--;
        return node;
    }

    /* Function definition: function name [()] { ... } or name () { ... } */
    bool isFuncKw = tokenEquals(p->lex, p->pos, "function");
    if (isFuncKw ||
        (p->lex->tokens[p->pos].kind == PTOK_WORD &&
         p->pos + 2 < p->lex->count &&
         p->lex->tokens[p->pos + 1].kind == PTOK_LPAREN &&
         p->lex->tokens[p->pos + 2].kind == PTOK_RPAREN)) {
        int savedPos = p->pos;
        if (isFuncKw) p->pos++;
        if (p->pos < p->lex->count && p->lex->tokens[p->pos].kind == PTOK_WORD) {
            char *fname = sliceTokens(p->lex, p->pos, p->pos);
            p->pos++;
            if (p->lex->tokens[p->pos].kind == PTOK_LPAREN &&
                p->lex->tokens[p->pos + 1].kind == PTOK_RPAREN) {
                p->pos += 2;
            }
            skipNewlines(p);
            if (tokenEquals(p->lex, p->pos, "{")) {
                p->pos++;
                int bodyStart = p->pos;
                int braceDepth = 1;
                while (p->pos < p->lex->count && p->lex->tokens[p->pos].kind != PTOK_EOF &&
                       braceDepth > 0) {
                    if (tokenEquals(p->lex, p->pos, "{")) braceDepth++;
                    else if (tokenEquals(p->lex, p->pos, "}")) braceDepth--;
                    if (braceDepth > 0) p->pos++;
                }
                if (braceDepth == 0) {
                    int bodyEnd = p->pos - 1;
                    p->pos++; /* consume '}' */
                    PosixAstNode *node = calloc(1, sizeof(PosixAstNode));
                    node->kind = AST_FUNCTION;
                    node->u.funcDef.name = fname;
                    node->u.funcDef.bodyText = sliceTokens(p->lex, bodyStart, bodyEnd);
                    p->depth--;
                    return node;
                }
            }
            free(fname);
        }
        p->pos = savedPos;
    }

    /* Simple command (including [[ ... ]] and (( ... ))) */
    int startTok = p->pos;
    int endTok = startTok - 1;
    if (tokenIsRawText(p->lex, p->pos, "[[")) {
        int bDepth = 1;
        endTok = p->pos;
        p->pos++;
        while (p->pos < p->lex->count && p->lex->tokens[p->pos].kind != PTOK_EOF && bDepth > 0) {
            if (tokenIsRawText(p->lex, p->pos, "[[")) bDepth++;
            else if (tokenIsRawText(p->lex, p->pos, "]]")) bDepth--;
            endTok = p->pos;
            p->pos++;
        }
    } else {
        while (p->pos < p->lex->count) {
            PosixTokenKind tk = p->lex->tokens[p->pos].kind;
            if (tk == PTOK_EOF || tk == PTOK_NEWLINE || tk == PTOK_SEMI ||
                tk == PTOK_AMP || tk == PTOK_AND_IF || tk == PTOK_OR_IF ||
                tk == PTOK_PIPE || tk == PTOK_RPAREN ||
                tk == PTOK_DSEMI || tk == PTOK_SEMI_AND || tk == PTOK_DSEMI_AND)
                break;
            endTok = p->pos;
            p->pos++;
        }
    }
    if (endTok < startTok) {
        p->depth--;
        return NULL;
    }
    PosixAstNode *node = calloc(1, sizeof(PosixAstNode));
    node->kind = AST_SIMPLE;
    node->u.simple.text = sliceTokens(p->lex, startTok, endTok);
    p->depth--;
    return node;
}

static PosixAstNode *parsePipeline(PosixParser *p) {
    skipNewlines(p);
    bool negated = false;
    if (tokenEquals(p->lex, p->pos, "!")) {
        negated = true;
        p->pos++;
    }
    int startTok = p->pos;
    PosixAstNode *first = parseCommand(p);
    if (!first) return NULL;
    if (p->lex->tokens[p->pos].kind != PTOK_PIPE && !negated) return first;
    PosixAstNode *node = calloc(1, sizeof(PosixAstNode));
    node->kind = AST_PIPELINE;
    node->u.pipeline.negated = negated;
    int cap = 4;
    node->u.pipeline.stages = calloc((size_t)cap, sizeof(PosixAstNode *));
    node->u.pipeline.stages[node->u.pipeline.count++] = first;
    int endTok = p->pos - 1;
    while (p->lex->tokens[p->pos].kind == PTOK_PIPE) {
        p->pos++;
        skipNewlines(p);
        PosixAstNode *stage = parseCommand(p);
        if (!stage) {
            freePosixAst(node);
            p->error = true;
            return NULL;
        }
        if (node->u.pipeline.count == cap) {
            cap *= 2;
            node->u.pipeline.stages = realloc(node->u.pipeline.stages,
                                              (size_t)cap * sizeof(PosixAstNode *));
        }
        node->u.pipeline.stages[node->u.pipeline.count++] = stage;
        endTok = p->pos - 1;
    }
    node->u.pipeline.rawPipeline = sliceTokens(p->lex, startTok, endTok);
    return node;
}

static PosixAstNode *parseAndOr(PosixParser *p) {
    PosixAstNode *first = parsePipeline(p);
    if (!first) return NULL;
    if (p->lex->tokens[p->pos].kind != PTOK_AND_IF &&
        p->lex->tokens[p->pos].kind != PTOK_OR_IF)
        return first;
    PosixAstNode *node = calloc(1, sizeof(PosixAstNode));
    node->kind = AST_ANDOR;
    int cap = 4;
    node->u.andOr.items = calloc((size_t)cap, sizeof(PosixAstNode *));
    node->u.andOr.isAnd = calloc((size_t)cap, sizeof(bool));
    node->u.andOr.items[node->u.andOr.count++] = first;
    while (p->lex->tokens[p->pos].kind == PTOK_AND_IF ||
           p->lex->tokens[p->pos].kind == PTOK_OR_IF) {
        bool isAnd = p->lex->tokens[p->pos].kind == PTOK_AND_IF;
        p->pos++;
        skipNewlines(p);
        PosixAstNode *next = parsePipeline(p);
        if (!next) {
            freePosixAst(node);
            p->error = true;
            return NULL;
        }
        if (node->u.andOr.count == cap) {
            cap *= 2;
            node->u.andOr.items = realloc(node->u.andOr.items, (size_t)cap * sizeof(PosixAstNode *));
            node->u.andOr.isAnd = realloc(node->u.andOr.isAnd, (size_t)cap * sizeof(bool));
        }
        node->u.andOr.isAnd[node->u.andOr.count - 1] = isAnd;
        node->u.andOr.items[node->u.andOr.count++] = next;
    }
    return node;
}

static PosixAstNode *parseCompoundList(PosixParser *p, const char *stopKeywords[]) {
    PosixAstNode *node = calloc(1, sizeof(PosixAstNode));
    node->kind = AST_LIST;
    int cap = 8;
    node->u.list.items = calloc((size_t)cap, sizeof(PosixAstNode *));
    node->u.list.background = calloc((size_t)cap, sizeof(bool));
    node->u.list.rawSlices = calloc((size_t)cap, sizeof(char *));
    for (;;) {
        while (p->pos < p->lex->count &&
               (p->lex->tokens[p->pos].kind == PTOK_NEWLINE ||
                p->lex->tokens[p->pos].kind == PTOK_SEMI))
            p->pos++;
        if (isListStopToken(p, stopKeywords)) break;
        int itemStart = p->pos;
        PosixAstNode *item = parseAndOr(p);
        if (!item) break;
        int itemEnd = p->pos - 1;
        bool bg = false;
        if (p->lex->tokens[p->pos].kind == PTOK_AMP) {
            bg = true;
            p->pos++;
        } else if (p->lex->tokens[p->pos].kind == PTOK_SEMI ||
                   p->lex->tokens[p->pos].kind == PTOK_NEWLINE) {
            p->pos++;
        }
        if (node->u.list.count == cap) {
            cap *= 2;
            node->u.list.items = realloc(node->u.list.items, (size_t)cap * sizeof(PosixAstNode *));
            node->u.list.background = realloc(node->u.list.background, (size_t)cap * sizeof(bool));
            node->u.list.rawSlices = realloc(node->u.list.rawSlices, (size_t)cap * sizeof(char *));
        }
        node->u.list.items[node->u.list.count] = item;
        node->u.list.background[node->u.list.count] = bg;
        node->u.list.rawSlices[node->u.list.count] = sliceTokens(p->lex, itemStart, itemEnd);
        node->u.list.count++;
    }
    return node;
}

static int evalPosixAstNode(ShellContext *ctx, const PosixAstNode *node, bool allowErrexit);

static int evalWithRedirections(ShellContext *ctx, const PosixAstNode *node,
                                bool allowErrexit, int (*fn)(ShellContext *, const PosixAstNode *, bool)) {
    if (!node->redirections || !node->redirections[0]) {
        return fn(ctx, node, allowErrexit);
    }
    /* Apply trailing compound redirections by running in a subshell-style or temp wrapper */
    char cmd[MAX_INPUT_BUFFER];
    char *redir = node->redirections;
    /* For simple >file / >>file / <file redirections on compound commands, use PosixExec fd logic?
     * Easiest & safest: handle > / >> / < / 2> / 2>&1 via a small recursive helper or xshRedirectAndExecute
     * by evaluating without redir if no redir, else redirecting stdout/stdin/stderr. */
    (void)cmd;
    int saved[10];
    for (int d = 0; d < 10; d++) saved[d] = -2;
    char copy[MAX_INPUT_BUFFER];
    snprintf(copy, sizeof(copy), "%s", redir);
    char *tokens[MAX_ARGS];
    int tcount = parsePosixArguments(copy, tokens);
    for (int i = 0; i < tcount; i++) {
        char *tok = tokens[i];
        int fdNum = -1;
        char *op = tok;
        if (isdigit((unsigned char)op[0]) && (op[1] == '>' || op[1] == '<')) {
            fdNum = op[0] - '0';
            op++;
        } else if (op[0] == '>') fdNum = 1;
        else if (op[0] == '<') fdNum = 0;
        else continue;
        bool append = (op[0] == '>' && op[1] == '>');
        const char *target = op + (append ? 2 : 1);
        if (op[0] == '>' && op[1] == '|') target = op + 2;
        if (op[0] == '>' && op[1] == '&') {
            int targetFd = atoi(op + 2);
            if (saved[fdNum] == -2) saved[fdNum] = _dup(fdNum);
            _dup2(targetFd, fdNum);
            continue;
        }
        if (!target[0] && i + 1 < tcount) target = tokens[++i];
        char expandedTarget[MAX_PATH] = "";
        if (strchr(target, '$') || strchr(target, '`') || target[0] == '~') {
            xshExpandPosixLine(ctx, target, expandedTarget, sizeof(expandedTarget));
            target = stripQuotes(expandedTarget);
        }
        if (_stricmp(target, "/dev/null") == 0) target = "NUL";
        int fd = -1;
        if (op[0] == '<') {
            _sopen_s(&fd, target, _O_RDONLY | _O_BINARY, _SH_DENYNO, _S_IREAD);
        } else {
            int flags = _O_WRONLY | _O_CREAT | (append ? _O_APPEND : _O_TRUNC);
            _sopen_s(&fd, target, flags | _O_BINARY, _SH_DENYNO, _S_IREAD | _S_IWRITE);
        }
        if (fd >= 0) {
            fflush(stdout);
            fflush(stderr);
            if (saved[fdNum] == -2) saved[fdNum] = _dup(fdNum);
            _dup2(fd, fdNum);
            _close(fd);
        }
    }
    int res = fn(ctx, node, allowErrexit);
    fflush(stdout);
    fflush(stderr);
    for (int d = 0; d < 10; d++) {
        if (saved[d] >= 0) {
            _dup2(saved[d], d);
            _close(saved[d]);
        } else if (saved[d] == -1 && d > 2) {
            _close(d);
        }
    }
    return res;
}

static int evalAstCompoundBody(ShellContext *ctx, const PosixAstNode *node, bool allowErrexit) {
    int result = 0;
    switch (node->kind) {
        case AST_BRACE_GROUP:
            return evalPosixAstNode(ctx, node->u.braceGroup.body, allowErrexit);
        case AST_SUBSHELL:
            return executePosixSubshell(ctx, node->u.subshell.bodyText);
        case AST_IF: {
            bool matched = false;
            for (int i = 0; i < node->u.ifStmt.branchCount; i++) {
                if (evalPosixAstNode(ctx, node->u.ifStmt.conds[i], false) == 0) {
                    result = evalPosixAstNode(ctx, node->u.ifStmt.bodies[i], allowErrexit);
                    matched = true;
                    break;
                }
            }
            if (!matched && node->u.ifStmt.elseBody) {
                result = evalPosixAstNode(ctx, node->u.ifStmt.elseBody, allowErrexit);
            }
            return result;
        }
        case AST_WHILE: {
            while ((evalPosixAstNode(ctx, node->u.whileStmt.cond, false) == 0) !=
                   node->u.whileStmt.isUntil) {
                ctx->loop.breaks = 0;
                ctx->loop.continues = 0;
                result = evalPosixAstNode(ctx, node->u.whileStmt.body, allowErrexit);
                if (ctx->loop.breaks) {
                    ctx->loop.breaks--;
                    if (ctx->loop.breaks > 0) return result;
                    break;
                }
                if (ctx->loop.continues) {
                    ctx->loop.continues--;
                    if (ctx->loop.continues > 0) return result;
                    continue;
                }
                if (ctx->returnRequested || !ctx->running) return result;
            }
            return result;
        }
        case AST_FOR: {
            if (node->u.forStmt.isArith) {
                char cmd[MAX_INPUT_BUFFER];
                snprintf(cmd, sizeof(cmd), "let %s", node->u.forStmt.arithInit);
                executePosixSimpleLine(ctx, cmd);
                for (;;) {
                    bool valid = false;
                    double cond = floatingArithmeticValue(node->u.forStmt.arithCond, &valid);
                    if (!valid || cond == 0.0) break;
                    ctx->loop.breaks = 0;
                    ctx->loop.continues = 0;
                    result = evalPosixAstNode(ctx, node->u.forStmt.body, allowErrexit);
                    if (ctx->loop.breaks) {
                        ctx->loop.breaks--;
                        if (ctx->loop.breaks > 0) return result;
                        break;
                    }
                    if (ctx->loop.continues) {
                        ctx->loop.continues--;
                        if (ctx->loop.continues > 0) return result;
                    }
                    if (ctx->returnRequested || !ctx->running) return result;
                    snprintf(cmd, sizeof(cmd), "let %s", node->u.forStmt.arithStep);
                    executePosixSimpleLine(ctx, cmd);
                }
                return result;
            }
            if (!node->u.forStmt.hasIn) {
                int argCount = ctx->batch ? ctx->batch->argumentCount : 0;
                for (int item = 1; item < argCount; item++) {
                    setPosixScalar(node->u.forStmt.varName, ctx->batch->arguments[item]);
                    ctx->loop.breaks = 0;
                    ctx->loop.continues = 0;
                    result = evalPosixAstNode(ctx, node->u.forStmt.body, allowErrexit);
                    if (ctx->loop.breaks) {
                        ctx->loop.breaks--;
                        if (ctx->loop.breaks > 0) return result;
                        break;
                    }
                    if (ctx->loop.continues) {
                        ctx->loop.continues--;
                        if (ctx->loop.continues > 0) return result;
                        continue;
                    }
                    if (ctx->returnRequested || !ctx->running) return result;
                }
                return result;
            }
            char expandedList[MAX_INPUT_BUFFER] = "";
            if (!xshExpandPosixLine(ctx, node->u.forStmt.wordsText,
                                    expandedList, sizeof(expandedList)))
                return 2;
            char *tokens[MAX_ARGS];
            int count = parsePosixArguments(expandedList, tokens);
            char globStorage[MAX_ARGS][MAX_PATH];
            char *globbed[MAX_ARGS];
            count = xshExpandPosixGlobs(ctx, count, tokens, globStorage, globbed);
            if (count < 0) return 1;
            for (int item = 0; item < count; item++) {
                xshRestoreQuotedGlobCharacters(globbed[item]);
                setPosixScalar(node->u.forStmt.varName, globbed[item]);
                ctx->loop.breaks = 0;
                ctx->loop.continues = 0;
                result = evalPosixAstNode(ctx, node->u.forStmt.body, allowErrexit);
                if (ctx->loop.breaks) {
                    ctx->loop.breaks--;
                    if (ctx->loop.breaks > 0) return result;
                    break;
                }
                if (ctx->loop.continues) {
                    ctx->loop.continues--;
                    if (ctx->loop.continues > 0) return result;
                    continue;
                }
                if (ctx->returnRequested || !ctx->running) return result;
            }
            return result;
        }
        case AST_CASE: {
            char expandedVal[MAX_INPUT_BUFFER] = "";
            xshExpandPosixLine(ctx, node->u.caseStmt.wordText,
                               expandedVal, sizeof(expandedVal));
            char *exprArgs[MAX_ARGS];
            if (parsePosixArguments(expandedVal, exprArgs) > 0) {
                memmove(expandedVal, exprArgs[0], strlen(exprArgs[0]) + 1);
                xshRestoreQuotedGlobCharacters(expandedVal);
            }
            bool unconditional = false;
            for (int i = 0; i < node->u.caseStmt.armCount; i++) {
                const PosixCaseArm *arm = &node->u.caseStmt.arms[i];
                bool matched = unconditional;
                if (!matched) {
                    for (int pIdx = 0; pIdx < arm->patternCount; pIdx++) {
                        char expandedPat[MAX_INPUT_BUFFER] = "";
                        xshExpandPosixLine(ctx, arm->patterns[pIdx],
                                           expandedPat, sizeof(expandedPat));
                        if (xshGlobMatches(expandedPat, expandedVal)) {
                            matched = true;
                            break;
                        }
                    }
                }
                if (matched) {
                    result = evalPosixAstNode(ctx, arm->body, allowErrexit);
                    if (ctx->loop.breaks || ctx->loop.continues ||
                        ctx->returnRequested || !ctx->running)
                        return result;
                    if (arm->termKind == 2) unconditional = false;
                    else if (arm->termKind == 1) unconditional = true;
                    else break;
                }
            }
            return result;
        }
        case AST_SELECT: {
            char expandedList[MAX_INPUT_BUFFER] = "";
            if (node->u.selectStmt.hasIn && node->u.selectStmt.wordsText) {
                xshExpandPosixLine(ctx, node->u.selectStmt.wordsText,
                                   expandedList, sizeof(expandedList));
            }
            char *items[MAX_ARGS];
            int count = node->u.selectStmt.hasIn
                ? parsePosixArguments(expandedList, items)
                : 0;
            for (;;) {
                for (int item = 0; item < count; item++)
                    printf("%d) %s\n", item + 1, items[item]);
                printf("#? ");
                fflush(stdout);
                char response[64];
                if (!fgets(response, sizeof(response), stdin)) break;
                int selected = atoi(response) - 1;
                setPosixScalar("REPLY", response);
                if (selected < 0 || selected >= count) continue;
                setPosixScalar(node->u.selectStmt.varName, items[selected]);
                result = evalPosixAstNode(ctx, node->u.selectStmt.body, allowErrexit);
                if (ctx->loop.breaks || !ctx->running) {
                    if (ctx->loop.breaks) ctx->loop.breaks--;
                    break;
                }
            }
            return result;
        }
        default:
            return 0;
    }
}

static int evalPosixAstNode(ShellContext *ctx, const PosixAstNode *node, bool allowErrexit) {
    if (!node || !ctx->running) return ctx->lastExitCode;
    int result = 0;
    switch (node->kind) {
        case AST_LIST:
            for (int i = 0; i < node->u.list.count; i++) {
                if (node->u.list.background[i]) {
                    result = spawnBackgroundJob(ctx, node->u.list.rawSlices[i]) ? 0 : 127;
                    ctx->lastExitCode = result;
                } else {
                    result = evalPosixAstNode(ctx, node->u.list.items[i], allowErrexit);
                    ctx->lastExitCode = result;
                    if (allowErrexit && result != 0) {
                        char errexit[8] = "";
                        if (getEnvironmentValue("XSH_SET_e", errexit, sizeof(errexit)))
                            return result;
                    }
                }
                if (ctx->loop.breaks || ctx->loop.continues ||
                    ctx->returnRequested || !ctx->running)
                    return result;
            }
            return result;
        case AST_ANDOR: {
            result = evalPosixAstNode(ctx, node->u.andOr.items[0], false);
            for (int i = 1; i < node->u.andOr.count; i++) {
                bool isAnd = node->u.andOr.isAnd[i - 1];
                if ((isAnd && result == 0) || (!isAnd && result != 0)) {
                    bool isLast = (i == node->u.andOr.count - 1);
                    result = evalPosixAstNode(ctx, node->u.andOr.items[i],
                                              isLast ? allowErrexit : false);
                }
            }
            ctx->lastExitCode = result;
            return result;
        }
        case AST_PIPELINE: {
            if (node->u.pipeline.count == 1) {
                result = evalPosixAstNode(ctx, node->u.pipeline.stages[0],
                                          node->u.pipeline.negated ? false : allowErrexit);
            } else {
                char pipeBuf[MAX_INPUT_BUFFER];
                snprintf(pipeBuf, sizeof(pipeBuf), "%s", node->u.pipeline.rawPipeline);
                result = executePosixPipelineString(ctx, pipeBuf);
            }
            if (node->u.pipeline.negated) {
                result = (result == 0) ? 1 : 0;
            }
            ctx->lastExitCode = result;
            return result;
        }
        case AST_SIMPLE: {
            char cmdBuf[MAX_INPUT_BUFFER];
            snprintf(cmdBuf, sizeof(cmdBuf), "%s", node->u.simple.text);
            result = executePosixSimpleLine(ctx, cmdBuf);
            ctx->lastExitCode = result;
            return result;
        }
        case AST_FUNCTION:
            return installFunction(ctx, node->u.funcDef.name,
                                   node->u.funcDef.bodyText, false);
        default:
            result = evalWithRedirections(ctx, node, allowErrexit, evalAstCompoundBody);
            ctx->lastExitCode = result;
            return result;
    }
}

int executePosixAst(ShellContext *ctx, const char *source) {
    if (!source || !*source) return 0;
    PosixLexer lex;
    if (!tokenizePosixSource(source, &lex)) {
        free(lex.tokens);
        return 2;
    }
    PosixParser parser = {&lex, 0, 0, false};
    PosixAstNode *root = parseCompoundList(&parser, NULL);
    int result = 0;
    if (parser.error || lex.tokens[parser.pos].kind != PTOK_EOF) {
        fprintf(stderr, "xsh: syntax error\n");
        result = 2;
        ctx->lastExitCode = 2;
    } else {
        result = evalPosixAstNode(ctx, root, true);
    }
    freePosixAst(root);
    free(lex.tokens);
    return result;
}

int executePosixBlock(ShellContext *ctx, char **lines, int first, int last) {
    if (first > last) return 0;
    size_t total = 1;
    for (int i = first; i <= last; i++) {
        total += strlen(lines[i]) + 1;
    }
    char *joined = malloc(total);
    if (!joined) return 1;
    joined[0] = '\0';
    size_t offset = 0;
    for (int i = first; i <= last; i++) {
        size_t len = strlen(lines[i]);
        memcpy(joined + offset, lines[i], len);
        offset += len;
        if (i < last) joined[offset++] = '\n';
    }
    joined[offset] = '\0';
    int result = executePosixAst(ctx, joined);
    free(joined);
    return result;
}

int ExecutePosixScript(ShellContext *ctx, const char *path, int argc, char **argv) {
    BatchContext *batch = calloc(1, sizeof(BatchContext));
    snprintf(batch->path, sizeof(batch->path), "%s", path);
    batch->parameters[0] = _strdup(path);
    batch->argumentCount = argc > 0 ? argc : 1;
    batch->arguments = calloc((size_t)batch->argumentCount, sizeof(char *));
    batch->arguments[0] = _strdup(path);
    size_t allLength = 1;
    for (int i = 1; i < argc; i++) allLength += strlen(argv[i]) + 1;
    batch->allParameters = calloc(allLength, 1);
    for (int i = 1; i < argc && i < 10; i++) batch->parameters[i] = _strdup(argv[i]);
    for (int i = 1; i < argc; i++) batch->arguments[i] = _strdup(argv[i]);
    for (int i = 1; i < argc; i++) {
        if (i > 1) strcat_s(batch->allParameters, allLength, " ");
        strcat_s(batch->allParameters, allLength, argv[i]);
    }
    BatchContext *previous = ctx->batch;
    ctx->batch = batch;
    if (readTextFile(path, &batch->lines, &batch->lineCount) != 0) {
        ctx->batch = previous;
        releaseBatch(batch);
        return 127;
    }
    char heredocFiles[64][MAX_PATH];
    int heredocCount = 0;
    for (int i = 0; i < batch->lineCount; i++) {
        char *here = strstr(batch->lines[i], "<<");
        if (!here) continue;
        if (here[2] == '<') continue;
        bool stripTabs = here[2] == '-';
        char delimiter[MAX_PATH] = "";
        char *delimiterStart = here + 2 + (stripTabs ? 1 : 0);
        while (*delimiterStart == ' ' || *delimiterStart == '\t') delimiterStart++;
        snprintf(delimiter, sizeof(delimiter), "%s", delimiterStart);
        char *delimiterEnd = strpbrk(delimiter, " \t");
        if (delimiterEnd) *delimiterEnd = '\0';
        bool quotedDelimiter = delimiter[0] == '\'' || delimiter[0] == '"';
        size_t delimiterLength = strlen(delimiter);
        if (quotedDelimiter && delimiterLength >= 2 &&
            delimiter[delimiterLength - 1] == delimiter[0]) {
            delimiter[delimiterLength - 1] = '\0';
            memmove(delimiter, delimiter + 1, delimiterLength - 1);
        }
        char tempDirectory[MAX_PATH] = "";
        GetTempPathA(sizeof(tempDirectory), tempDirectory);
        if (heredocCount >= 64 ||
            !GetTempFileNameA(tempDirectory, quotedDelimiter ? "xhq" : "xhd", 0,
                              heredocFiles[heredocCount]))
            continue;
        FILE *document = NULL;
        if (fopen_s(&document, heredocFiles[heredocCount], "w") != 0) continue;
        int line = i + 1;
        for (; line < batch->lineCount; line++) {
            char *candidate = batch->lines[line];
            char *comparison = stripTabs ? candidate : candidate;
            if (stripTabs) while (*comparison == '\t') comparison++;
            if (strcmp(comparison, delimiter) == 0) break;
            fprintf(document, "%s\n", candidate);
            batch->lines[line][0] = '\0';
        }
        fclose(document);
        *here = '\0';
        char command[MAX_INPUT_BUFFER];
        snprintf(command, sizeof(command), "%s <%s", batch->lines[i],
                 heredocFiles[heredocCount]);
        free(batch->lines[i]);
        batch->lines[i] = _strdup(command);
        if (line < batch->lineCount) batch->lines[line][0] = '\0';
        heredocCount++;
    }
    int first = batch->lineCount && strncmp(batch->lines[0], "#!", 2) == 0 ? 1 : 0;
    int result = executePosixBlock(ctx, batch->lines, first, batch->lineCount - 1);
    for (int i = 0; i < heredocCount; i++) DeleteFileA(heredocFiles[i]);
    ctx->batch = previous;
    releaseBatch(batch);
    return result;
}

