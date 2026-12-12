#include "xsh_internal.h"
#include "xsh_expansion.h"
#include "xsh_parser.h"
#include "xsh_process.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define XSH_ASSERT(cond, label)                                                \
    do {                                                                       \
        if (!(cond)) {                                                         \
            fprintf(stderr, "FAIL xsh self-test: %s\n", (label));              \
            return 1;                                                          \
        }                                                                      \
    } while (0)

int xshRunSelfTest(ShellContext *ctx) {
    if (!ctx) return 1;

    /* 1. Arithmetic evaluator */
    bool valid = false;
    long long arith = arithmeticValue("6 * 7 + 3", &valid);
    XSH_ASSERT(valid && arith == 45, "integer arithmetic");

    /* 2. UTF-8 <-> UTF-16 Win32 boundary */
    WCHAR wide[64];
    char utf8Back[64];
    const char *sampleUtf8 = "caf\xC3\xA9-\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E";
    XSH_ASSERT(xshUtf8ToWide(sampleUtf8, wide, 64), "utf8 to wide");
    XSH_ASSERT(xshWideToUtf8(wide, utf8Back, sizeof(utf8Back)), "wide to utf8");
    XSH_ASSERT(strcmp(sampleUtf8, utf8Back) == 0, "utf8 round-trip");

    /* 3. Windows drive-relative and UNC path translation */
    char winPath[MAX_PATH] = "";
    char posixPath[MAX_PATH] = "";
    ctx->mode = SHELL_MODE_POSIX;
    XSH_ASSERT(toWindowsPath(ctx, "C:Work\\sub", winPath, sizeof(winPath)) &&
               strcmp(winPath, "C:Work\\sub") == 0, "drive-relative toWindowsPath");
    XSH_ASSERT(toWindowsPath(ctx, "//server/share/dir", winPath, sizeof(winPath)) &&
               strcmp(winPath, "\\\\server\\share\\dir") == 0, "UNC toWindowsPath");
    XSH_ASSERT(toPosixPath(ctx, "\\\\server\\share\\dir", posixPath, sizeof(posixPath)) &&
               strcmp(posixPath, "//server/share/dir") == 0, "UNC toPosixPath");

    /* 4. Globbing (case-sensitive & nocaseglob) */
    XSH_ASSERT(!xshGlobMatchesCase("*.txt", "Report.TXT", false), "glob case-sensitive");
    XSH_ASSERT(xshGlobMatchesCase("*.txt", "Report.TXT", true), "glob nocaseglob");

    /* 5. Windows argv quoting & POSIX parser hardening */
    char cmdLine[512] = "";
    char *quoteArgs[] = {"tool.exe", "two words", "a\"b\\", NULL};
    XSH_ASSERT(xshBuildWindowsCommandLine(3, quoteArgs, 0, cmdLine, sizeof(cmdLine)),
               "windows command-line quoting");
    XSH_ASSERT(strstr(cmdLine, "\"two words\"") != NULL &&
               strstr(cmdLine, "\"a\\\"b\\\\\"") != NULL,
               "windows escaping of spaces/quotes/backslashes");

    char parseBuf[128];
    snprintf(parseBuf, sizeof(parseBuf), "echo 'hello world' \"a b\"");
    char *parsed[MAX_ARGS];
    int parsedCount = xshParsePosixArguments(parseBuf, parsed, MAX_ARGS);
    XSH_ASSERT(parsedCount == 3 &&
               strcmp(parsed[0], "echo") == 0 &&
               strcmp(parsed[1], "hello world") == 0 &&
               strcmp(parsed[2], "a b") == 0,
               "posix argument parsing");

    /* 6. POSIX environment, mixed-case PATH normalization, and child block */
    ctx->posixChildEnvironmentMode = POSIX_CHILD_ENV_WINDOWS;
    setPosixVar(ctx, "PATH", "C:\\Windows/System32:C:\\Windows", 1);
    setPosixVar(ctx, "XSH_TEST_UNEXPORTED", "local_only", 0);
    char *envBlock = NULL;
    XSH_ASSERT(xshBuildPosixEnvironmentBlock(ctx, &envBlock) && envBlock != NULL,
               "build posix child environment block");
    bool sawConvertedPath = false;
    bool sawUnexported = false;
    for (const char *item = envBlock; *item; item += strlen(item) + 1) {
        if (_stricmp(item, "PATH=C:\\Windows\\System32;C:\\Windows") == 0)
            sawConvertedPath = true;
        if (strncmp(item, "XSH_TEST_UNEXPORTED=", 20) == 0)
            sawUnexported = true;
    }
    free(envBlock);
    XSH_ASSERT(sawConvertedPath && !sawUnexported, "child PATH conversion & export isolation");

    /* 7. Fork-free subshell snapshot round-trip */
    HANDLE snap = xshCreateSubshellSnapshot(ctx);
    XSH_ASSERT(snap != NULL, "create subshell snapshot");
    ShellContext child = {0};
    XSH_ASSERT(xshLoadSubshellSnapshot(&child, snap), "load subshell snapshot");
    char childVal[64] = "";
    bool foundUnexported = false;
    for (int i = 0; i < child.posixVarCount; i++) {
        if (strcmp(child.posixVars[i].name, "XSH_TEST_UNEXPORTED") == 0 &&
            child.posixVars[i].value) {
            snprintf(childVal, sizeof(childVal), "%s", child.posixVars[i].value);
            foundUnexported = true;
            break;
        }
    }
    freePosixVars(&child);
    if (child.batch) releaseBatch(child.batch);
    XSH_ASSERT(foundUnexported && strcmp(childVal, "local_only") == 0 &&
               child.rootPid == (ctx->rootPid ? ctx->rootPid : GetCurrentProcessId()),
               "subshell snapshot preserves non-exported vars & rootPid");

    /* 8. Built-in override toggle */
    SetEnvironmentVariableA("XSH_OVERRIDE_BUILTINS", "printf");
    bool overridden = xshPosixBuiltinOverridden("printf") &&
                      !xshPosixBuiltinOverridden("echo");
    SetEnvironmentVariableA("XSH_OVERRIDE_BUILTINS", NULL);
    XSH_ASSERT(overridden, "XSH_OVERRIDE_BUILTINS");

    /* 9. End-to-end POSIX ExecuteLine: set --, brace group, subshell, and mixed-case env */
    ctx->mode = SHELL_MODE_POSIX;
    char cmdBuf[256];
    snprintf(cmdBuf, sizeof(cmdBuf), "set -- alpha beta");
    XSH_ASSERT(ctx->ExecuteLine(ctx, cmdBuf) == 0, "set -- execution");
    XSH_ASSERT(ctx->batch && ctx->batch->argumentCount == 3 &&
               strcmp(ctx->batch->arguments[1], "alpha") == 0 &&
               strcmp(ctx->batch->arguments[2], "beta") == 0,
               "set -- positional arguments");

    snprintf(cmdBuf, sizeof(cmdBuf), "{ XSH_BRACE_VAR=ok; test \"$XSH_BRACE_VAR\" = ok; }");
    XSH_ASSERT(ctx->ExecuteLine(ctx, cmdBuf) == 0, "POSIX brace group execution");
    char braceVal[32] = "";
    XSH_ASSERT(getEnvironmentValue("XSH_BRACE_VAR", braceVal, sizeof(braceVal)) &&
               strcmp(braceVal, "ok") == 0,
               "POSIX brace group shares shell state");

    snprintf(cmdBuf, sizeof(cmdBuf), "( XSH_BRACE_VAR=isolated; test \"$XSH_BRACE_VAR\" = isolated )");
    XSH_ASSERT(ctx->ExecuteLine(ctx, cmdBuf) == 0, "POSIX subshell execution");
    braceVal[0] = '\0';
    XSH_ASSERT(getEnvironmentValue("XSH_BRACE_VAR", braceVal, sizeof(braceVal)) &&
               strcmp(braceVal, "ok") == 0,
               "POSIX subshell isolates parent state");

    /* 10. End-to-end CMD ExecuteLine & Unicode readFileBytes */
    ctx->mode = SHELL_MODE_CMD;
    snprintf(cmdBuf, sizeof(cmdBuf), "set XSH_CMD_SELF=hello");
    XSH_ASSERT(ctx->ExecuteLine(ctx, cmdBuf) == 0, "CMD mode SET execution");
    snprintf(cmdBuf, sizeof(cmdBuf), "if \"%%XSH_CMD_SELF%%\"==\"hello\" (set XSH_CMD_OUT=yes)");
    XSH_ASSERT(ctx->ExecuteLine(ctx, cmdBuf) == 0, "CMD mode IF execution");
    char cmdOut[32] = "";
    XSH_ASSERT(GetEnvironmentVariableA("XSH_CMD_OUT", cmdOut, sizeof(cmdOut)) > 0 &&
               strcmp(cmdOut, "yes") == 0, "CMD mode IF branch result");
    SetEnvironmentVariableA("XSH_CMD_SELF", NULL);
    SetEnvironmentVariableA("XSH_CMD_OUT", NULL);
    ctx->mode = SHELL_MODE_POSIX;

    char tempDir[MAX_PATH] = "";
    GetTempPathA(sizeof(tempDir), tempDir);
    char uniFile[MAX_PATH] = "";
    snprintf(uniFile, sizeof(uniFile), "%sxsh_self_caf\xC3\xA9_%lu.txt",
             tempDir, GetCurrentProcessId());
    FILE *fp = NULL;
    XSH_ASSERT(openFileUtf8(&fp, uniFile, "wb") == 0 && fp != NULL, "openFileUtf8 write");
    fwrite("uni-ok", 1, 6, fp);
    fclose(fp);
    BYTE *fileBytes = NULL;
    DWORD fileSize = 0;
    bool readOk = readFileBytes(uniFile, &fileBytes, &fileSize) &&
                  fileSize == 6 && memcmp(fileBytes, "uni-ok", 6) == 0;
    free(fileBytes);
    WCHAR wideUni[MAX_PATH * 2];
    if (xshUtf8ToWide(uniFile, wideUni, (int)(sizeof(wideUni) / sizeof(wideUni[0])))) {
        DeleteFileW(wideUni);
    }
    XSH_ASSERT(readOk, "Unicode readFileBytes");

    /* 11. Redirection (>, 2>&1), pipeline (|), and #! shebang execution */
    char pipeOut[MAX_PATH] = "";
    char shebangScript[MAX_PATH] = "";
    char shebangOut[MAX_PATH] = "";
    snprintf(pipeOut, sizeof(pipeOut), "%sxsh_self_pipe_%lu.txt",
             tempDir, GetCurrentProcessId());
    snprintf(shebangScript, sizeof(shebangScript), "%sxsh_self_sb_%lu",
             tempDir, GetCurrentProcessId());
    snprintf(shebangOut, sizeof(shebangOut), "%sxsh_self_sb_%lu.txt",
             tempDir, GetCurrentProcessId());
    for (char *p = shebangScript; *p; p++) if (*p == '\\') *p = '/';
    for (char *p = shebangOut; *p; p++) if (*p == '\\') *p = '/';

    char pipeCmd[MAX_INPUT_BUFFER];
    snprintf(pipeCmd, sizeof(pipeCmd),
             "echo pipe-self-ok | findstr /R \"pipe-self-ok\" >\"%s\" 2>&1", pipeOut);
    XSH_ASSERT(ctx->ExecuteLine(ctx, pipeCmd) == 0, "POSIX pipeline & redirection");
    BYTE *pipeBytes = NULL;
    DWORD pipeSize = 0;
    bool pipeOk = readFileBytes(pipeOut, &pipeBytes, &pipeSize) &&
                  pipeBytes != NULL &&
                  strstr((const char *)pipeBytes, "pipe-self-ok") != NULL;
    free(pipeBytes);
    WCHAR widePipeOut[MAX_PATH * 2];
    if (xshUtf8ToWide(pipeOut, widePipeOut, (int)(sizeof(widePipeOut) / sizeof(widePipeOut[0]))))
        DeleteFileW(widePipeOut);
    XSH_ASSERT(pipeOk, "POSIX pipeline output file verification");

    FILE *sbFile = NULL;
    XSH_ASSERT(openFileUtf8(&sbFile, shebangScript, "wb") == 0 && sbFile != NULL,
               "create #! shebang test script");
    fprintf(sbFile, "#!/bin/sh\necho \"sb-$1\" > \"%s\"\n", shebangOut);
    fclose(sbFile);
    char sbCmd[MAX_INPUT_BUFFER];
    snprintf(sbCmd, sizeof(sbCmd), "\"%s\" selfarg", shebangScript);
    int sbRc = ctx->ExecuteLine(ctx, sbCmd);
    BYTE *sbBytes = NULL;
    DWORD sbSize = 0;
    bool sbOk = (sbRc == 0) && readFileBytes(shebangOut, &sbBytes, &sbSize) &&
                sbBytes != NULL && strstr((const char *)sbBytes, "sb-selfarg") != NULL;
    free(sbBytes);
    WCHAR wideSb[MAX_PATH * 2], wideSbOut[MAX_PATH * 2];
    if (xshUtf8ToWide(shebangScript, wideSb, (int)(sizeof(wideSb) / sizeof(wideSb[0]))))
        DeleteFileW(wideSb);
    if (xshUtf8ToWide(shebangOut, wideSbOut, (int)(sizeof(wideSbOut) / sizeof(wideSbOut[0]))))
        DeleteFileW(wideSbOut);
    XSH_ASSERT(sbOk, "#! shebang script execution");

    printf("PASS xsh self-test (arithmetic, utf8, paths, glob, parser, env/PATH, subshell snapshot, overrides, CMD/POSIX exec, pipes/redir, #!)\n");
    return 0;
}
