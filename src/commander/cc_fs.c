#include "commander.h"

void JoinPath(const WCHAR *base, const WCHAR *name, WCHAR *out, size_t out_len) {
    size_t len = wcslen(base);
    if (len > 0 && base[len - 1] == L'\\') swprintf_s(out, out_len, L"%ls%ls", base, name);
    else swprintf_s(out, out_len, L"%ls\\%ls", base, name);
}

bool IsDriveRoot(const WCHAR *path) {
    return wcslen(path) == 3 && path[1] == L':' && path[2] == L'\\';
}

bool PanelEnsureCap(Panel *p, int needed) {
    if (needed <= p->item_cap) return true;
    int next = p->item_cap ? p->item_cap * 2 : 256;
    while (next < needed) next *= 2;
    FileItem *grown = realloc(p->items, (size_t)next * sizeof(FileItem));
    if (!grown) return false;
    p->items = grown;
    p->item_cap = next;
    return true;
}

void PanelFree(Panel *p) {
    free(p->items);
    p->items = NULL;
    p->item_count = 0;
    p->item_cap = 0;
}

void EnsureSelectionVisible(const CommanderApp *app, Panel *p) {
    int list_h = GetPanelListHeight(app);
    if (p->selected_idx < 0) p->selected_idx = 0;
    if (p->item_count > 0 && p->selected_idx >= p->item_count) p->selected_idx = p->item_count - 1;
    if (p->selected_idx < p->scroll_offset) p->scroll_offset = p->selected_idx;
    else if (p->selected_idx >= p->scroll_offset + list_h) p->scroll_offset = p->selected_idx - list_h + 1;
    if (p->scroll_offset < 0) p->scroll_offset = 0;
}

static const WCHAR *GetFileExt(const WCHAR *name) {
    const WCHAR *dot = wcsrchr(name, L'.');
    return (dot && dot != name) ? dot + 1 : L"";
}

static int __cdecl CompareItemsCtx(void *ctx, const void *a, const void *b) {
    const Panel *p = (const Panel *)ctx;
    const FileItem *ia = (const FileItem *)a;
    const FileItem *ib = (const FileItem *)b;
    if (wcscmp(ia->name, L"..") == 0) return -1;
    if (wcscmp(ib->name, L"..") == 0) return 1;
    if (ia->is_dir && !ib->is_dir) return -1;
    if (!ia->is_dir && ib->is_dir) return 1;

    int cmp = 0;
    if (p->sort_mode == SORT_EXT) {
        cmp = _wcsicmp(GetFileExt(ia->name), GetFileExt(ib->name));
    } else if (p->sort_mode == SORT_SIZE) {
        cmp = (ia->size < ib->size) ? -1 : (ia->size > ib->size ? 1 : 0);
    } else if (p->sort_mode == SORT_TIME) {
        cmp = CompareFileTime(&ia->write_time, &ib->write_time);
    }
    if (cmp == 0) cmp = _wcsicmp(ia->name, ib->name);
    return p->sort_desc ? -cmp : cmp;
}

void PanelSort(Panel *p) {
    if (p->item_count > 1) {
        qsort_s(p->items, (size_t)p->item_count, sizeof(FileItem), CompareItemsCtx, p);
    }
}

void RefreshPanelKeepSelection(CommanderApp *app, Panel *p, const WCHAR *select_name) {
    p->item_count = 0;
    p->selected_idx = 0;
    p->scroll_offset = 0;

    if (!IsDriveRoot(p->current_path)) {
        if (PanelEnsureCap(p, p->item_count + 1)) {
            FileItem *up = &p->items[p->item_count++];
            ZeroMemory(up, sizeof(*up));
            wcscpy_s(up->name, MAX_PATH, L"..");
            up->is_dir = true;
        }
    }

    WCHAR search_query[MAX_PATH_LEN];
    JoinPath(p->current_path, L"*", search_query, MAX_PATH_LEN);

    WIN32_FIND_DATAW find_data;
    HANDLE h_find = FindFirstFileW(search_query, &find_data);
    if (h_find != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(find_data.cFileName, L".") == 0 ||
                wcscmp(find_data.cFileName, L"..") == 0) continue;
            if (app && !app->show_hidden &&
                (find_data.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) {
                continue;
            }
            if (!PanelEnsureCap(p, p->item_count + 1)) break;

            FileItem *item = &p->items[p->item_count++];
            ZeroMemory(item, sizeof(*item));
            wcscpy_s(item->name, MAX_PATH, find_data.cFileName);
            item->attrs = find_data.dwFileAttributes;
            item->is_dir = (find_data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            item->is_reparse = (find_data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
            item->size_known = !item->is_dir;
            ULARGE_INTEGER uli;
            uli.LowPart = find_data.nFileSizeLow;
            uli.HighPart = find_data.nFileSizeHigh;
            item->size = uli.QuadPart;
            item->write_time = find_data.ftLastWriteTime;
        } while (FindNextFileW(h_find, &find_data));
        FindClose(h_find);
    } else {
        DWORD err = GetLastError();
        if (err != ERROR_FILE_NOT_FOUND) SetWin32Status(app, L"Read directory", err);
    }

    PanelSort(p);
    if (select_name && select_name[0]) {
        for (int i = 0; i < p->item_count; i++) {
            if (_wcsicmp(p->items[i].name, select_name) == 0) { p->selected_idx = i; break; }
        }
    }
    EnsureSelectionVisible(app, p);
}

void RefreshPanel(CommanderApp *app, Panel *p) {
    WCHAR prev_name[MAX_PATH] = L"";
    if (p->selected_idx >= 0 && p->selected_idx < p->item_count) {
        wcscpy_s(prev_name, MAX_PATH, p->items[p->selected_idx].name);
    }
    RefreshPanelKeepSelection(app, p, prev_name);
}

void RefreshBothPanels(CommanderApp *app) {
    RefreshPanel(app, app->panels[0]);
    RefreshPanel(app, app->panels[1]);
}

void EnterDirectory(CommanderApp *app, Panel *p) {
    if (p->selected_idx < 0 || p->selected_idx >= p->item_count) return;
    FileItem *item = &p->items[p->selected_idx];
    if (!item->is_dir) return;

    WCHAR prev_dir[MAX_PATH] = L"";
    if (wcscmp(item->name, L"..") == 0) {
        WCHAR *last_slash = wcsrchr(p->current_path, L'\\');
        if (last_slash != NULL) {
            wcscpy_s(prev_dir, MAX_PATH, last_slash + 1);
            if (last_slash == wcschr(p->current_path, L'\\')) *(last_slash + 1) = L'\0';
            else *last_slash = L'\0';
        }
        RefreshPanelKeepSelection(app, p, prev_dir);
        return;
    }

    WCHAR next_path[MAX_PATH_LEN];
    JoinPath(p->current_path, item->name, next_path, MAX_PATH_LEN);
    DWORD attrs = GetFileAttributesW(next_path);
    if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY)) {
        SetWin32Status(app, L"Open directory", GetLastError());
        return;
    }
    wcscpy_s(p->current_path, MAX_PATH_LEN, next_path);
    RefreshPanelKeepSelection(app, p, NULL);
}

bool CopyDirectoryRecursive(const WCHAR *src, const WCHAR *dst) {
    DWORD src_attrs = GetFileAttributesW(src);
    if (src_attrs == INVALID_FILE_ATTRIBUTES) return false;
    if (src_attrs & FILE_ATTRIBUTE_REPARSE_POINT) { SetLastError(ERROR_REPARSE_TAG_INVALID); return false; }
    if (!CreateDirectoryW(dst, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) return false;

    WCHAR query[MAX_PATH_LEN];
    JoinPath(src, L"*", query, MAX_PATH_LEN);
    WIN32_FIND_DATAW data;
    HANDLE h_find = FindFirstFileW(query, &data);
    if (h_find == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;

    bool ok = true;
    do {
        if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0) continue;
        if (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
        WCHAR sub_src[MAX_PATH_LEN], sub_dst[MAX_PATH_LEN];
        JoinPath(src, data.cFileName, sub_src, MAX_PATH_LEN);
        JoinPath(dst, data.cFileName, sub_dst, MAX_PATH_LEN);
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!CopyDirectoryRecursive(sub_src, sub_dst)) { ok = false; break; }
        } else {
            if (!CopyFileW(sub_src, sub_dst, FALSE)) { ok = false; break; }
        }
    } while (FindNextFileW(h_find, &data));
    DWORD err = GetLastError();
    FindClose(h_find);
    if (!ok) SetLastError(err);
    return ok;
}

bool RemoveDirectoryRecursive(const WCHAR *path) {
    DWORD attrs = GetFileAttributesW(path);
    if (attrs == INVALID_FILE_ATTRIBUTES) return false;
    if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) return RemoveDirectoryW(path) != FALSE;

    WCHAR query[MAX_PATH_LEN];
    JoinPath(path, L"*", query, MAX_PATH_LEN);
    WIN32_FIND_DATAW data;
    HANDLE h_find = FindFirstFileW(query, &data);
    if (h_find != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0) continue;
            WCHAR child[MAX_PATH_LEN];
            JoinPath(path, data.cFileName, child, MAX_PATH_LEN);
            if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (!RemoveDirectoryRecursive(child)) {
                    DWORD err = GetLastError(); FindClose(h_find); SetLastError(err); return false;
                }
            } else {
                if (data.dwFileAttributes & FILE_ATTRIBUTE_READONLY)
                    SetFileAttributesW(child, data.dwFileAttributes & ~FILE_ATTRIBUTE_READONLY);
                if (!DeleteFileW(child)) {
                    DWORD err = GetLastError(); FindClose(h_find); SetLastError(err); return false;
                }
            }
        } while (FindNextFileW(h_find, &data));
        FindClose(h_find);
    }
    return RemoveDirectoryW(path) != FALSE;
}

int CountTaggedItems(const Panel *p) {
    int count = 0;
    for (int i = 0; i < p->item_count; i++) {
        if (p->items[i].tagged && wcscmp(p->items[i].name, L"..") != 0) count++;
    }
    return count;
}

bool IsExecutableName(const WCHAR *name) {
    const WCHAR *ext = wcsrchr(name, L'.');
    if (!ext) return false;
    return _wcsicmp(ext, L".exe") == 0 || _wcsicmp(ext, L".bat") == 0 ||
           _wcsicmp(ext, L".cmd") == 0 || _wcsicmp(ext, L".com") == 0;
}

bool WildcardMatchI(const WCHAR *pat, const WCHAR *str) {
    while (*pat) {
        if (*pat == L'*') {
            while (*pat == L'*') pat++;
            if (!*pat) return true;
            while (*str) { if (WildcardMatchI(pat, str++)) return true; }
            return WildcardMatchI(pat, str);
        }
        if (*pat == L'?') {
            if (!*str) return false;
            pat++; str++;
            continue;
        }
        if (towlower((wint_t)*pat) != towlower((wint_t)*str)) return false;
        pat++; str++;
    }
    return *str == L'\0';
}

int ApplyWildcardSelection(Panel *p, const WCHAR *mask, bool select_flag) {
    if (!mask || !mask[0]) return 0;
    int changed = 0;
    for (int i = 0; i < p->item_count; i++) {
        if (wcscmp(p->items[i].name, L"..") == 0) continue;
        if (WildcardMatchI(mask, p->items[i].name)) {
            p->items[i].tagged = select_flag;
            changed++;
        }
    }
    return changed;
}

static ULONGLONG CalculateDirSizeDepth(const WCHAR *path, int depth) {
    if (depth > 32) return 0;
    DWORD attrs = GetFileAttributesW(path);
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) return 0;

    WCHAR query[MAX_PATH_LEN];
    JoinPath(path, L"*", query, MAX_PATH_LEN);
    WIN32_FIND_DATAW data;
    HANDLE hf = FindFirstFileW(query, &data);
    if (hf == INVALID_HANDLE_VALUE) return 0;

    ULONGLONG total = 0;
    do {
        if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0) continue;
        if (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            WCHAR sub[MAX_PATH_LEN];
            JoinPath(path, data.cFileName, sub, MAX_PATH_LEN);
            total += CalculateDirSizeDepth(sub, depth + 1);
        } else {
            ULARGE_INTEGER uli;
            uli.LowPart = data.nFileSizeLow;
            uli.HighPart = data.nFileSizeHigh;
            total += uli.QuadPart;
        }
    } while (FindNextFileW(hf, &data));
    FindClose(hf);
    return total;
}

ULONGLONG CalculateDirSize(const WCHAR *path) {
    return CalculateDirSizeDepth(path, 0);
}

bool GetDriveFreeBytes(const WCHAR *path, ULONGLONG *free_bytes, ULONGLONG *total_bytes) {
    ULARGE_INTEGER avail = {0}, total = {0}, free_tot = {0};
    if (!GetDiskFreeSpaceExW(path, &avail, &total, &free_tot)) return false;
    if (free_bytes) *free_bytes = avail.QuadPart;
    if (total_bytes) *total_bytes = total.QuadPart;
    return true;
}

void FormatSize(ULONGLONG size, WCHAR *out, size_t out_len) {
    if (size >= 1073741824ULL) swprintf_s(out, out_len, L"%6.2f GB", (double)size / 1073741824.0);
    else if (size >= 1048576ULL) swprintf_s(out, out_len, L"%6.2f MB", (double)size / 1048576.0);
    else if (size >= 1024ULL) swprintf_s(out, out_len, L"%6.2f KB", (double)size / 1024.0);
    else swprintf_s(out, out_len, L"%7llu B", size);
}

void FormatFileTime(const FILETIME *ft, WCHAR *date_out, WCHAR *time_out) {
    FILETIME local_ft;
    FileTimeToLocalFileTime(ft, &local_ft);
    SYSTEMTIME st;
    FileTimeToSystemTime(&local_ft, &st);
    swprintf_s(date_out, 12, L"%04d-%02d-%02d", st.wYear, st.wMonth, st.wDay);
    swprintf_s(time_out, 10, L"%02d:%02d:%02d", st.wHour, st.wMinute, st.wSecond);
}

void SaveCommanderConfig(const CommanderApp *app) {
    if (!app || !app->config_path[0]) return;
    FILE *f = NULL;
    if (_wfopen_s(&f, app->config_path, L"w, ccs=UTF-8") != 0 || !f) return;
    fwprintf(f,
             L"[commander]\n"
             L"theme=%d\n"
             L"show_hidden=%d\n"
             L"info_panel=%d\n"
             L"left_sort=%d\n"
             L"left_desc=%d\n"
             L"right_sort=%d\n"
             L"right_desc=%d\n",
             (int)app->theme,
             app->show_hidden ? 1 : 0,
             app->info_panel ? 1 : 0,
             (int)app->panel_storage[0].sort_mode,
             app->panel_storage[0].sort_desc ? 1 : 0,
             (int)app->panel_storage[1].sort_mode,
             app->panel_storage[1].sort_desc ? 1 : 0);
    fclose(f);
}

void LoadCommanderConfig(CommanderApp *app) {
    if (!app) return;
    if (!app->config_path[0]) {
        WCHAR home[MAX_PATH_LEN] = L"";
        if (GetEnvironmentVariableW(L"USERPROFILE", home, MAX_PATH_LEN) > 0 && home[0]) {
            JoinPath(home, L"commander.ini", app->config_path, MAX_PATH_LEN);
        }
    }
    if (!app->config_path[0]) return;

    FILE *f = NULL;
    if (_wfopen_s(&f, app->config_path, L"r, ccs=UTF-8") != 0 || !f) {
        SaveCommanderConfig(app);
        return;
    }

    WCHAR line[256];
    while (fgetws(line, 256, f)) {
        WCHAR *eq = wcschr(line, L'=');
        if (!eq) continue;
        *eq++ = L'\0';
        int val = _wtoi(eq);
        if (_wcsicmp(line, L"theme") == 0 && val >= 0 && val < THEME_COUNT) {
            app->theme = (ThemeId)val;
        } else if (_wcsicmp(line, L"show_hidden") == 0) {
            app->show_hidden = (val != 0);
        } else if (_wcsicmp(line, L"info_panel") == 0) {
            app->info_panel = (val != 0);
        } else if (_wcsicmp(line, L"left_sort") == 0 && val >= 0 && val <= SORT_TIME) {
            app->panel_storage[0].sort_mode = (SortMode)val;
        } else if (_wcsicmp(line, L"left_desc") == 0) {
            app->panel_storage[0].sort_desc = (val != 0);
        } else if (_wcsicmp(line, L"right_sort") == 0 && val >= 0 && val <= SORT_TIME) {
            app->panel_storage[1].sort_mode = (SortMode)val;
        } else if (_wcsicmp(line, L"right_desc") == 0) {
            app->panel_storage[1].sort_desc = (val != 0);
        }
    }
    fclose(f);
}

bool FsSelfTest(void) {
    Panel p = {0};
    if (!PanelEnsureCap(&p, 5000)) return false;
    for (int i = 0; i < 5000; i++) {
        ZeroMemory(&p.items[i], sizeof(FileItem));
        swprintf_s(p.items[i].name, MAX_PATH, (i % 2 == 0) ? L"f%04d.txt" : L"f%04d.log", i);
        p.items[i].size = (ULONGLONG)(5000 - i);
    }
    p.item_count = 5000;

    p.sort_mode = SORT_SIZE;
    p.sort_desc = false;
    PanelSort(&p);
    if (p.items[0].size != 1 || p.items[4999].size != 5000) { PanelFree(&p); return false; }

    p.sort_mode = SORT_EXT;
    PanelSort(&p);
    if (_wcsicmp(GetFileExt(p.items[0].name), L"log") != 0) { PanelFree(&p); return false; }

    int sel = ApplyWildcardSelection(&p, L"*.txt", true);
    int desel = ApplyWildcardSelection(&p, L"*0.txt", false);
    int tagged = CountTaggedItems(&p);
    PanelFree(&p);
    if (sel != 2500 || desel != 500 || tagged != 2000) return false;

    WCHAR tmp_root[MAX_PATH_LEN];
    if (GetTempPathW(MAX_PATH_LEN, tmp_root) == 0) return false;
    WCHAR src[MAX_PATH_LEN], dst[MAX_PATH_LEN], fpath[MAX_PATH_LEN];
    swprintf_s(src, MAX_PATH_LEN, L"%lscc_fs_src_%lu", tmp_root, GetCurrentProcessId());
    swprintf_s(dst, MAX_PATH_LEN, L"%lscc_fs_dst_%lu", tmp_root, GetCurrentProcessId());
    if (!CreateDirectoryW(src, NULL)) return false;
    JoinPath(src, L"sub.txt", fpath, MAX_PATH_LEN);
    HANDLE hf = CreateFileW(fpath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) { RemoveDirectoryRecursive(src); return false; }
    DWORD w = 0;
    WriteFile(hf, "ok", 2, &w, NULL);
    CloseHandle(hf);

    bool ok = CopyDirectoryRecursive(src, dst) &&
              GetFileAttributesW(dst) != INVALID_FILE_ATTRIBUTES &&
              CalculateDirSize(dst) == 2 &&
              RemoveDirectoryRecursive(src) &&
              RemoveDirectoryRecursive(dst);
    if (!ok) return false;

    CommanderApp cfg_app = {0};
    swprintf_s(cfg_app.config_path, MAX_PATH_LEN, L"%lscc_cfg_%lu.ini", tmp_root, GetCurrentProcessId());
    cfg_app.theme = THEME_GREEN;
    cfg_app.show_hidden = false;
    cfg_app.panel_storage[0].sort_mode = SORT_SIZE;
    SaveCommanderConfig(&cfg_app);

    CommanderApp loaded = {0};
    wcscpy_s(loaded.config_path, MAX_PATH_LEN, cfg_app.config_path);
    loaded.show_hidden = true;
    LoadCommanderConfig(&loaded);
    DeleteFileW(cfg_app.config_path);
    return loaded.theme == THEME_GREEN && !loaded.show_hidden &&
           loaded.panel_storage[0].sort_mode == SORT_SIZE;
}
