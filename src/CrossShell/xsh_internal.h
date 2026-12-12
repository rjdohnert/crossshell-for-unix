#ifndef XSH_INTERNAL_H
#define XSH_INTERNAL_H

#include <stddef.h>
#include <stdio.h>
#include "xsh_types.h"
#include "xsh_cmd.h"
#include "xsh_posix.h"

/* xsh_selftest.c */
int xshRunSelfTest(ShellContext *ctx);

/* xsh_core.c */
bool windowsVersion(DWORD *major, DWORD *minor, DWORD *build);
bool appendText(char *out, size_t outSize, const char *text);
char *trim(char *text);
char *stripQuotes(char *text);
bool fileExists(const char *path);
bool xshUtf8ToWide(const char *utf8, WCHAR *wide, int wideCount);
bool xshWideToUtf8(const WCHAR *wide, char *utf8, int utf8Count);
bool makeHomePath(char *out, size_t outSize, const char *home, const char *name);
ShellMode loadConfiguredMode(const char *configPath);
bool configuredBoolean(const char *configPath, const char *section,
                       const char *key, bool defaultValue);
bool ensureUserFile(const char *path, const char *contents);
void ensureConfigSection(const char *path, const char *section,
                         const char *contents);
void loadHistory(ShellContext *ctx);
void appendHistory(ShellContext *ctx, const char *line);
void joinArguments(char **argv, int start, char *out, size_t outSize);
bool parseHexDigit(char c, int *value);
bool commandNeedsHelp(int argc, char **argv);
int printSyntaxError(const char *command);
int printWin32Error(const char *operation, const char *path, DWORD error);
void clearConsole(void);
bool readFileBytes(const char *path, BYTE **data, DWORD *size);
int openFileUtf8(FILE **file, const char *path, const char *mode);

/* xsh_arith.c */
long long arithmeticValue(const char *text, bool *valid);
double floatingArithmeticValue(const char *text, bool *valid);
bool formatArithmeticResult(char *out, size_t outSize, double value);

/* xsh_env.c */
void encodeCaseKey(const char *src, char *dst, size_t dstSize);
void decodeCaseKey(const char *src, char *dst, size_t dstSize);
void setArrayValue(const char *name, const char *index, const char *value);
bool getArrayValue(const char *name, const char *index,
                   char *out, size_t outSize);
int collectArrayEntries(const char *name, ArrayEntry *entries, int maximum);
int arrayLength(const char *name);
void unsetArray(const char *name);
void unsetArrayKey(const char *name, const char *index);
bool getEnvironmentValue(const char *name, char *value, size_t valueSize);
bool setPosixScalar(const char *name, const char *value);
void setPosixVar(ShellContext *ctx, const char *name, const char *value, int exportedFlag);
void unsetPosixVar(ShellContext *ctx, const char *name);
void clonePosixVars(const ShellContext *src, ShellContext *dst);
void freePosixVars(ShellContext *ctx);
bool xshBuildPosixEnvironmentBlock(const ShellContext *ctx, char **block);
HANDLE xshCreateSubshellSnapshot(const ShellContext *ctx);
bool xshLoadSubshellSnapshot(ShellContext *ctx, HANDLE mappingHandle);
void xshSeedPosixVarsFromEnvironment(ShellContext *ctx);
bool expandVariableName(ShellContext *ctx, const char *name,
                        char *out, size_t outSize);
char *scopeEnvironmentCopy(void);
void restoreEnvironment(char *snapshot);

/* xsh_path.c */
bool resolveCmdExecutable(const char *command, char *resolved, size_t size);
bool resolvePosixExecutable(const ShellContext *ctx, const char *command,
                            char *resolved, size_t resolvedSize);
bool getWildcardParts(const char *pattern, char *directory, size_t directorySize,
                      char *mask, size_t maskSize);
bool makePath(char *out, size_t outSize, const char *directory, const char *file);
void normalizeNativePath(char *path);
bool canonicalPath(const char *path, char *out, size_t outSize);
bool handlePath(HANDLE handle, char *out, size_t outSize);
bool pathInsideRoot(const char *path, const char *root);
bool pathHasReparseComponent(const char *path);
bool secureDeletePath(const char *path, const char *root, bool force);
bool isDotEntry(const char *name);
int enumerateWildcard(const char *pattern,
                      int (*callback)(const WIN32_FIND_DATAA *, const char *, void *),
                      void *opaque);
void updateCurrentDirectory(ShellContext *ctx);
bool normalizePosixMountName(const char *path, char *out, size_t outSize);
void setPosixMount(ShellContext *ctx, const char *logical, const char *native);
void loadPosixMounts(ShellContext *ctx);
bool toWindowsPath(const ShellContext *ctx, const char *path,
                   char *out, size_t outSize);
bool toPosixPath(const ShellContext *ctx, const char *path,
                 char *out, size_t outSize);
bool xshConvertPosixPathList(const ShellContext *ctx, const char *value,
                             char *out, size_t outSize);
bool removeDirectoryTree(const char *path, bool quiet);

/* xsh_jobs.c */
ShellFunction *findFunction(ShellContext *ctx, const char *name);
int installFunction(ShellContext *ctx, const char *name, const char *body,
                    bool autoload);
DWORD WINAPI captureCommandThread(void *opaque);
int executeFunction(ShellContext *ctx, ShellFunction *function,
                    int argc, char **argv);
ShellJob *findJob(ShellContext *ctx, int id);
ShellJob *currentJob(ShellContext *ctx);
ShellJob *resolveJob(ShellContext *ctx, const char *specification);
void refreshJob(ShellJob *job);
void refreshJobs(ShellContext *ctx);
void waitForJobCompletion(ShellJob *job);
void removeJob(ShellContext *ctx, ShellJob *job);
bool suspendJob(ShellJob *job);
bool resumeJob(ShellJob *job);
bool terminateJobProcesses(ShellJob *job, UINT exitCode);
ShellJob *spawnBackgroundJobHandles(ShellContext *ctx, const char *commandLine,
                                    HANDLE childRead, HANDLE childWrite,
                                    HANDLE parentRead, HANDLE parentWrite,
                                    bool coproc, const char *coprocName);
ShellJob *spawnBackgroundJob(ShellContext *ctx, const char *commandLine);

/* xsh_script.c */
int readTextFile(const char *path, char ***outLines, int *count);
void releaseBatch(BatchContext *batch);
int findBatchLabel(BatchContext *batch, const char *label);
int commandParenthesisBalance(const char *line);
int ExecuteBatch(ShellContext *ctx, const char *path, int argc, char **argv,
                 bool asCall);
int executePosixBlock(ShellContext *ctx, char **lines, int first, int last);
int executePosixAst(ShellContext *ctx, const char *source);
int ExecutePosixScript(ShellContext *ctx, const char *path, int argc, char **argv);

int ExecuteLineImpl(ShellContext *self, char *line);
int executePosixSimpleLine(ShellContext *self, char *line);
int executePosixPipelineString(ShellContext *self, char *line);
int parseArguments(char *command, char **argv);
int parsePosixArguments(char *command, char **argv);
bool parseFunctionDefinition(ShellContext *ctx, const char *line);
bool regexSearchMatch(const char *pattern, const char *text,
                      char matches[][MAX_PATH], int *matchCount);
int enumerateEnvironment(const char *prefix);
int executePosixSingleCommand(ShellContext *ctx, char *line);
int executePosixSubshell(ShellContext *ctx, const char *command);
bool xshPosixBuiltinOverridden(const char *name);

extern Command g_Commands[];
extern Command g_PosixCommands[];
extern ShellContext *g_ConsoleShell;

#endif
