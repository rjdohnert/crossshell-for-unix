#include "repository_add.h"
#include "winget_dispatch.h"

int Yum_RepoAdd(const YumContext* ctx, const wchar_t* name, const wchar_t* url) {
    const wchar_t* args[7];
    size_t count = 0;
    args[count++] = L"source";
    args[count++] = L"add";
    args[count++] = L"--name";
    args[count++] = name;
    args[count++] = L"--arg";
    args[count++] = url;
    if (ctx->assume_yes) args[count++] = L"--accept-source-agreements";
    return ExecuteWinget(ctx, args, count);
}
