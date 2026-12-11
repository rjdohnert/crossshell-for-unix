#include "package_clean.h"
#include "winget_dispatch.h"

int Yum_Clean(const YumContext* ctx, const wchar_t* target) {
    wprintf(L"Loaded plugins: fastestmirror, native-wua, native-rpm\n");

    if (!target || _wcsicmp(target, L"all") == 0) {
        wprintf(L"Cleaning repos: all\n");
        wprintf(L"Resetting repository metadata sources...\n");
        const wchar_t* resetArgs[] = { L"source", L"reset", L"--force" };
        int status = ExecuteWinget(ctx, resetArgs, 3);
        if (status != 0) {
            fwprintf(stderr, L"Error: Failed to reset repository metadata sources (exit %d).\n", status);
            return status;
        }
        wprintf(L"No downloaded-package cache is managed by this adapter; none was removed.\n");
        wprintf(L"Cleaning complete.\n");
        return 0;
    } else if (_wcsicmp(target, L"metadata") == 0 || _wcsicmp(target, L"expire-cache") == 0) {
        wprintf(L"Cleaning repos: metadata\n");
        wprintf(L"Refreshing repository metadata sources...\n");
        const wchar_t* updateArgs[] = { L"source", L"update" };
        int status = ExecuteWinget(ctx, updateArgs, 2);
        if (status != 0) {
            fwprintf(stderr, L"Error: Failed to refresh repository metadata sources (exit %d).\n", status);
            return status;
        }
        wprintf(L"Metadata cache refreshed.\n");
        return 0;
    } else if (_wcsicmp(target, L"packages") == 0 || _wcsicmp(target, L"cache") == 0) {
        wprintf(L"Cleaning repos: packages\n");
        wprintf(L"No cached installer packages are managed by this adapter.\n");
        wprintf(L"0 package files removed\n");
        return 0;
    }

    fwprintf(stderr, L"Error: Unknown clean argument: %ls (valid: all, metadata, packages, cache)\n", target);
    return 1;
}
