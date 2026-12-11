#include "commander.h"

static void EditFreeLines(EditState *e) {
    if (e->lines) {
        for (int i = 0; i < e->count; i++) free(e->lines[i]);
        free(e->lines);
        e->lines = NULL;
    }
    e->count = 0;
    e->cap = 0;
}

static void EditFreeUndoStack(UndoSnapshot *stack, int *depth) {
    for (int s = 0; s < *depth; s++) {
        if (stack[s].lines) {
            for (int i = 0; i < stack[s].count; i++) free(stack[s].lines[i]);
            free(stack[s].lines);
            stack[s].lines = NULL;
        }
        stack[s].count = 0;
    }
    *depth = 0;
}

static void EditFreeUndo(EditState *e) {
    EditFreeUndoStack(e->undo_stack, &e->undo_depth);
    EditFreeUndoStack(e->redo_stack, &e->redo_depth);
}

void EditFreeAll(CommanderApp *app) {
    EditFreeUndo(&app->edit);
    EditFreeLines(&app->edit);
}

static bool EditEnsureCap(EditState *e, int needed) {
    if (needed <= e->cap) return true;
    int next = e->cap ? e->cap * 2 : 64;
    while (next < needed) next *= 2;
    WCHAR **grown = realloc(e->lines, (size_t)next * sizeof(WCHAR *));
    if (!grown) return false;
    e->lines = grown;
    e->cap = next;
    return true;
}

static WCHAR *EditDupSlice(const WCHAR *src, size_t len) {
    WCHAR *dst = malloc((len + 1) * sizeof(WCHAR));
    if (!dst) return NULL;
    if (len > 0) memcpy(dst, src, len * sizeof(WCHAR));
    dst[len] = L'\0';
    return dst;
}

static bool EditPushSnapshot(EditState *e, UndoSnapshot *stack, int *depth) {
    if (e->count <= 0) return false;
    if (*depth == MAX_UNDO_STEPS) {
        if (stack[0].lines) {
            for (int i = 0; i < stack[0].count; i++) free(stack[0].lines[i]);
            free(stack[0].lines);
        }
        memmove(&stack[0], &stack[1], (MAX_UNDO_STEPS - 1) * sizeof(UndoSnapshot));
        (*depth)--;
    }
    UndoSnapshot *snap = &stack[*depth];
    snap->lines = malloc((size_t)e->count * sizeof(WCHAR *));
    if (!snap->lines) return false;
    for (int i = 0; i < e->count; i++) {
        snap->lines[i] = EditDupSlice(e->lines[i], wcslen(e->lines[i]));
        if (!snap->lines[i]) {
            for (int j = 0; j < i; j++) free(snap->lines[j]);
            free(snap->lines);
            snap->lines = NULL;
            return false;
        }
    }
    snap->count = e->count;
    snap->cur_y = e->cur_y;
    snap->cur_x = e->cur_x;
    (*depth)++;
    return true;
}

static void EditSaveUndo(EditState *e) {
    EditFreeUndoStack(e->redo_stack, &e->redo_depth);
    EditPushSnapshot(e, e->undo_stack, &e->undo_depth);
}

static bool EditRestoreUndo(EditState *e) {
    if (e->undo_depth <= 0) return false;
    EditPushSnapshot(e, e->redo_stack, &e->redo_depth);
    UndoSnapshot *snap = &e->undo_stack[--e->undo_depth];
    EditFreeLines(e);
    e->lines = snap->lines;
    e->count = snap->count;
    e->cap = snap->count;
    snap->lines = NULL;
    snap->count = 0;
    e->cur_y = snap->cur_y;
    e->cur_x = snap->cur_x;
    e->dirty = true;
    swprintf_s(e->status, 128, L"Undid change (%d undo, %d redo)", e->undo_depth, e->redo_depth);
    return true;
}

static bool EditRedo(EditState *e) {
    if (e->redo_depth <= 0) return false;
    EditPushSnapshot(e, e->undo_stack, &e->undo_depth);
    UndoSnapshot *snap = &e->redo_stack[--e->redo_depth];
    EditFreeLines(e);
    e->lines = snap->lines;
    e->count = snap->count;
    e->cap = snap->count;
    snap->lines = NULL;
    snap->count = 0;
    e->cur_y = snap->cur_y;
    e->cur_x = snap->cur_x;
    e->dirty = true;
    swprintf_s(e->status, 128, L"Redid change (%d redo left)", e->redo_depth);
    return true;
}

static void EditEnsureVisible(CommanderApp *app) {
    EditState *e = &app->edit;
    int cols = 80, lines = 25;
    GetTerminalSize(app, &cols, &lines);
    int body_h = lines - 2;
    if (body_h < 1) body_h = 1;
    if (e->cur_y < 0) e->cur_y = 0;
    if (e->cur_y >= e->count) e->cur_y = e->count - 1;
    int line_len = (int)wcslen(e->lines[e->cur_y]);
    if (e->cur_x < 0) e->cur_x = 0;
    if (e->cur_x > line_len) e->cur_x = line_len;
    if (e->cur_y < e->scroll_y) e->scroll_y = e->cur_y;
    else if (e->cur_y >= e->scroll_y + body_h) e->scroll_y = e->cur_y - body_h + 1;
    if (e->cur_x < e->scroll_x) e->scroll_x = e->cur_x;
    else if (e->cur_x >= e->scroll_x + cols) e->scroll_x = e->cur_x - cols + 1;
}

static bool EditSaveFile(EditState *e) {
    HANDLE hf = CreateFileW(e->path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                            FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) {
        swprintf_s(e->status, 128, L"Save failed (error %lu)", GetLastError());
        return false;
    }
    const char *eol = e->crlf ? "\r\n" : "\n";
    DWORD eol_len = e->crlf ? 2 : 1;
    bool ok = true;
    for (int i = 0; i < e->count; i++) {
        int wlen = (int)wcslen(e->lines[i]);
        if (wlen > 0) {
            int bytes = WideCharToMultiByte(CP_UTF8, 0, e->lines[i], wlen, NULL, 0, NULL, NULL);
            if (bytes > 0) {
                char *u8 = malloc((size_t)bytes);
                if (!u8) { ok = false; break; }
                WideCharToMultiByte(CP_UTF8, 0, e->lines[i], wlen, u8, bytes, NULL, NULL);
                DWORD written = 0;
                if (!WriteFile(hf, u8, (DWORD)bytes, &written, NULL)) ok = false;
                free(u8);
                if (!ok) break;
            }
        }
        if (i + 1 < e->count) {
            DWORD written = 0;
            if (!WriteFile(hf, eol, eol_len, &written, NULL)) { ok = false; break; }
        }
    }
    CloseHandle(hf);
    if (ok) {
        e->dirty = false;
        swprintf_s(e->status, 128, L"Saved %ls (%ls)", e->name, e->crlf ? L"CRLF" : L"LF");
    } else {
        swprintf_s(e->status, 128, L"Write error (%lu)", GetLastError());
    }
    return ok;
}

static void EditClose(CommanderApp *app) {
    EditFreeAll(app);
    app->modal = MODAL_NONE;
    ConPrint(app, L"\x1b[?25l");
    RefreshBothPanels(app);
}

static bool EditFindNext(CommanderApp *app, const WCHAR *needle) {
    EditState *e = &app->edit;
    if (!needle || !needle[0]) return false;
    size_t nlen = wcslen(needle);
    for (int pass = 0; pass < 2; pass++) {
        int start_y = (pass == 0) ? e->cur_y : 0;
        int end_y = (pass == 0) ? e->count : e->cur_y + 1;
        for (int y = start_y; y < end_y; y++) {
            const WCHAR *line = e->lines[y];
            int llen = (int)wcslen(line);
            int start_x = (pass == 0 && y == e->cur_y) ? e->cur_x + 1 : 0;
            for (int x = start_x; x <= llen - (int)nlen; x++) {
                if (_wcsnicmp(line + x, needle, nlen) == 0) {
                    e->cur_y = y;
                    e->cur_x = x;
                    EditEnsureVisible(app);
                    return true;
                }
            }
        }
    }
    return false;
}

static void EditInsertLineAt(EditState *e, int index, WCHAR *line) {
    if (!EditEnsureCap(e, e->count + 1)) { free(line); return; }
    if (index < e->count) {
        memmove(&e->lines[index + 1], &e->lines[index],
                (size_t)(e->count - index) * sizeof(WCHAR *));
    }
    e->lines[index] = line;
    e->count++;
}

static void EditDeleteLineAt(EditState *e, int index) {
    if (e->count <= 1) {
        free(e->lines[0]);
        e->lines[0] = EditDupSlice(L"", 0);
        e->cur_x = 0;
        e->dirty = true;
        return;
    }
    free(e->lines[index]);
    if (index + 1 < e->count) {
        memmove(&e->lines[index], &e->lines[index + 1],
                (size_t)(e->count - index - 1) * sizeof(WCHAR *));
    }
    e->count--;
    if (e->cur_y >= e->count) e->cur_y = e->count - 1;
    e->dirty = true;
}

static void EditLoadBuffer(EditState *e, const BYTE *raw, DWORD read_bytes) {
    EditFreeUndo(e);
    EditFreeLines(e);
    e->cur_y = 0; e->cur_x = 0;
    e->scroll_y = 0; e->scroll_x = 0;
    e->insert_mode = true; e->dirty = false;
    e->crlf = true;
    e->mark_start = -1; e->mark_end = -1;
    e->submode = EDIT_SUB_NONE;
    e->status[0] = L'\0';

    DWORD pos = (read_bytes >= 3 && raw[0] == 0xEF && raw[1] == 0xBB && raw[2] == 0xBF) ? 3 : 0;
    bool eol_detected = false;
    while (pos < read_bytes) {
        DWORD start = pos;
        while (pos < read_bytes && raw[pos] != '\n') pos++;
        DWORD len = pos - start;
        if (pos < read_bytes && raw[pos] == '\n' && !eol_detected) {
            e->crlf = (len > 0 && raw[start + len - 1] == '\r');
            eol_detected = true;
        }
        if (len > 0 && raw[start + len - 1] == '\r') len--;
        int wlen = len > 0 ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                                 (const char *)(raw + start), (int)len, NULL, 0) : 0;
        UINT cp = CP_UTF8;
        if (len > 0 && wlen <= 0) {
            cp = CP_ACP;
            wlen = MultiByteToWideChar(cp, 0, (const char *)(raw + start), (int)len, NULL, 0);
        }
        WCHAR *wline = malloc(((size_t)wlen + 1) * sizeof(WCHAR));
        if (!wline) break;
        if (wlen > 0) MultiByteToWideChar(cp, 0, (const char *)(raw + start), (int)len, wline, wlen);
        wline[wlen] = L'\0';
        EditInsertLineAt(e, e->count, wline);
        if (pos < read_bytes && raw[pos] == '\n') pos++;
    }
    if (e->count == 0) EditInsertLineAt(e, 0, EditDupSlice(L"", 0));
}

void OpenEditorForPath(CommanderApp *app, const WCHAR *path, const WCHAR *name) {
    HANDLE hf = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    wcscpy_s(app->edit.path, MAX_PATH_LEN, path);
    wcsncpy_s(app->edit.name, MAX_PATH, name, _TRUNCATE);
    if (hf == INVALID_HANDLE_VALUE) {
        if (GetLastError() == ERROR_FILE_NOT_FOUND) {
            EditLoadBuffer(&app->edit, (const BYTE *)"", 0);
            swprintf_s(app->edit.status, 128, L"New file: %ls", name);
            app->modal = MODAL_EDIT;
            return;
        }
        SetWin32Status(app, L"Open in CC Edit", GetLastError());
        return;
    }

    LARGE_INTEGER fsize = {0};
    GetFileSizeEx(hf, &fsize);
    if (fsize.QuadPart > 8 * 1024 * 1024) {
        CloseHandle(hf);
        SetStatus(app, L"File too large for CC Edit (>8 MB)");
        return;
    }
    DWORD size = (DWORD)fsize.QuadPart;
    BYTE *raw = malloc(size ? size : 1);
    if (!raw) { CloseHandle(hf); SetStatus(app, L"Out of memory"); return; }
    DWORD read_bytes = 0;
    BOOL ok = (size == 0) ? TRUE : ReadFile(hf, raw, size, &read_bytes, NULL);
    CloseHandle(hf);
    if (!ok) { free(raw); SetWin32Status(app, L"Read file", GetLastError()); return; }

    EditLoadBuffer(&app->edit, raw, read_bytes);
    free(raw);
    app->modal = MODAL_EDIT;
}

void OpenEditorForSelected(CommanderApp *app, Panel *active) {
    if (active->selected_idx < 0 || active->selected_idx >= active->item_count) return;
    FileItem *item = &active->items[active->selected_idx];
    if (item->is_dir) { SetStatus(app, L"Select a file to edit"); return; }

    WCHAR path[MAX_PATH_LEN];
    JoinPath(active->current_path, item->name, path, MAX_PATH_LEN);
    OpenEditorForPath(app, path, item->name);
}

static void EditCopyToClipboard(EditState *e) {
    int lo = e->cur_y, hi = e->cur_y;
    if (e->mark_start >= 0) {
        lo = e->mark_end >= 0 ? (e->mark_start < e->mark_end ? e->mark_start : e->mark_end) : e->mark_start;
        hi = e->mark_end >= 0 ? (e->mark_start > e->mark_end ? e->mark_start : e->mark_end) : e->mark_start;
    }
    size_t total_chars = 1;
    for (int i = lo; i <= hi; i++) total_chars += wcslen(e->lines[i]) + 2;
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, total_chars * sizeof(WCHAR));
    if (!mem) return;
    WCHAR *dst = (WCHAR *)GlobalLock(mem);
    if (!dst) { GlobalFree(mem); return; }
    dst[0] = L'\0';
    for (int i = lo; i <= hi; i++) {
        wcscat_s(dst, total_chars, e->lines[i]);
        if (i < hi) wcscat_s(dst, total_chars, L"\r\n");
    }
    GlobalUnlock(mem);
    if (OpenClipboard(NULL)) {
        EmptyClipboard();
        if (!SetClipboardData(CF_UNICODETEXT, mem)) GlobalFree(mem);
        CloseClipboard();
        swprintf_s(e->status, 128, L"Copied %d line(s) to clipboard", hi - lo + 1);
    } else {
        GlobalFree(mem);
    }
}

static void EditPasteFromClipboard(CommanderApp *app) {
    EditState *e = &app->edit;
    if (!OpenClipboard(NULL)) return;
    HANDLE data = GetClipboardData(CF_UNICODETEXT);
    if (!data) { CloseClipboard(); return; }
    const WCHAR *text = (const WCHAR *)GlobalLock(data);
    if (!text) { CloseClipboard(); return; }

    EditSaveUndo(e);
    for (const WCHAR *p = text; *p; p++) {
        if (*p == L'\r') continue;
        if (*p == L'\n') {
            WCHAR *line = e->lines[e->cur_y];
            WCHAR *head = EditDupSlice(line, (size_t)e->cur_x);
            WCHAR *tail = EditDupSlice(line + e->cur_x, wcslen(line + e->cur_x));
            if (head && tail) {
                free(line);
                e->lines[e->cur_y] = head;
                EditInsertLineAt(e, e->cur_y + 1, tail);
                e->cur_y++;
                e->cur_x = 0;
                e->dirty = true;
            } else { free(head); free(tail); }
        } else if (*p == L'\t' || *p >= 32) {
            WCHAR ch = (*p == L'\t') ? L' ' : *p;
            WCHAR *line = e->lines[e->cur_y];
            size_t len = wcslen(line);
            WCHAR *grown = realloc(line, (len + 2) * sizeof(WCHAR));
            if (grown) {
                e->lines[e->cur_y] = grown;
                memmove(&grown[e->cur_x + 1], &grown[e->cur_x],
                        (len - (size_t)e->cur_x + 1) * sizeof(WCHAR));
                grown[e->cur_x++] = ch;
                e->dirty = true;
            }
        }
    }
    GlobalUnlock(data);
    CloseClipboard();
    EditEnsureVisible(app);
    swprintf_s(e->status, 128, L"Pasted from clipboard");
}

void DrawEditView(CommanderApp *app, int scr_w, int scr_h) {
    const EditState *e = &app->edit;
    const CommanderTheme *th = GetTheme(app);
    int body_h = scr_h - 2;
    if (body_h < 1) body_h = 1;

    WCHAR left_hdr[MAX_PATH + 32];
    swprintf_s(left_hdr, MAX_PATH + 32, L" CC Edit: %ls%ls",
               e->name, e->dirty ? L" *" : L"");
    WCHAR right_hdr[64];
    swprintf_s(right_hdr, 64, L"Line %-5d Col %-4d %ls %ls ",
               e->cur_y + 1, e->cur_x + 1,
               e->crlf ? L"CRLF" : L"LF",
               e->insert_mode ? L"INS" : L"OVR");
    int right_len = (int)wcslen(right_hdr);
    int left_space = scr_w - right_len;
    if (left_space < 10) left_space = 10;
    if ((int)wcslen(left_hdr) > left_space) left_hdr[left_space] = L'\0';
    ConPrint(app, L"\x1b[1;1H%ls%-*ls%ls", th->edit_hdr, left_space, left_hdr, right_hdr);

    int mark_lo = -1, mark_hi = -1;
    if (e->mark_start >= 0 && e->mark_end >= 0) {
        mark_lo = e->mark_start < e->mark_end ? e->mark_start : e->mark_end;
        mark_hi = e->mark_start > e->mark_end ? e->mark_start : e->mark_end;
    } else if (e->mark_start >= 0) {
        mark_lo = mark_hi = e->mark_start;
    }

    for (int r = 0; r < body_h; r++) {
        int line_idx = e->scroll_y + r;
        ConPrint(app, L"\x1b[%d;1H", 2 + r);
        if (line_idx < e->count) {
            bool marked = (mark_lo >= 0 && line_idx >= mark_lo && line_idx <= mark_hi);
            ConPrint(app, marked ? th->edit_mark : th->edit_body);
            const WCHAR *src = e->lines[line_idx];
            int slen = (int)wcslen(src);
            if (e->scroll_x < slen) {
                WCHAR vis[512];
                int copy = scr_w < 511 ? scr_w : 511;
                wcsncpy_s(vis, 512, src + e->scroll_x, (size_t)copy);
                vis[copy] = L'\0';
                ConPrint(app, L"%-*ls", scr_w, vis);
            } else {
                ConPrint(app, L"%*ls", scr_w, L"");
            }
        } else {
            ConPrint(app, L"%ls%*ls", th->panel, scr_w, L"");
        }
    }

    if (e->submode == EDIT_SUB_SEARCH || e->submode == EDIT_SUB_REPLACE_FIND ||
        e->submode == EDIT_SUB_REPLACE_WITH || e->submode == EDIT_SUB_SAVE_CONFIRM) {
        const WCHAR *label = e->submode == EDIT_SUB_SEARCH ? L"Search: " :
                             e->submode == EDIT_SUB_REPLACE_FIND ? L"Find: " :
                             e->submode == EDIT_SUB_REPLACE_WITH ? L"Replace ([Enter]=Next [F4]=All): " :
                             L"File modified. Save changes? [Y/N/Esc] ";
        ConPrint(app, L"\x1b[%d;1H%ls%ls", scr_h, th->modal, label);
        if (e->submode != EDIT_SUB_SAVE_CONFIRM) {
            ConPrint(app, L"%ls%-*ls", th->input_field, scr_w - (int)wcslen(label), e->prompt_buf);
        } else {
            ConPrint(app, L"%*ls", scr_w - (int)wcslen(label), L"");
        }
    } else if (e->status[0]) {
        ConPrint(app, L"\x1b[%d;1H%ls %-*ls", scr_h, th->modal, scr_w - 1, e->status);
    } else {
        ConPrint(app, L"\x1b[%d;1H\x1b[40;37m", scr_h);
        static const struct { int num; const WCHAR *label; } efkeys[] = {
            {1, L"Help"}, {2, L"Save"}, {3, L"Mark"}, {4, L"Repl"},
            {5, L"Copy"}, {6, L"Move"}, {7, L"Search"}, {8, L"DelLn"},
            {9, L"Unmark"}, {10, L"Quit"}
        };
        int slot_w = scr_w / 10;
        if (slot_w < 8) slot_w = 8;
        int label_w = slot_w - 3;
        if (label_w < 6) label_w = 6;
        for (int i = 0; i < 10; i++) {
            ConPrint(app, L"%ls%2d%ls %-*ls\x1b[40;37m ",
                     th->fkey_num, efkeys[i].num, th->fkey_label, label_w - 1, efkeys[i].label);
        }
        ConPrint(app, L"\x1b[K");
    }

    if (e->submode == EDIT_SUB_HELP) {
        int box_w = 66, box_h = 14;
        int sx = (scr_w - box_w) / 2 + 1, sy = (scr_h - box_h) / 2 + 1;
        DrawBoxModal(app, scr_w, scr_h, box_w, box_h, L"CC Edit Help");
        static const WCHAR *hlines[] = {
            L"F2 / Ctrl+S  Save file         F7 / Ctrl+F  Search text",
            L"F3           Mark block        F4           Search & Replace",
            L"F5 / F6      Copy / Move block Ctrl+C/V     Clipboard Copy/Paste",
            L"F8 / Ctrl+Y  Delete line       F9           Unmark block",
            L"Ctrl+Z / R   Undo / Redo       Insert       Toggle INS/OVR",
            L"F10 / Esc    Quit CC Edit (prompts to save if modified)",
            L"",
            L"                 Press [Esc] or [F1] to resume"
        };
        for (int i = 0; i < 8; i++) {
            ConPrint(app, L"\x1b[%d;%dH%ls%-60ls", sy + 2 + i, sx + 3, th->modal, hlines[i]);
        }
        ConPrint(app, L"\x1b[?25l");
    } else {
        int cur_screen_y = 2 + (e->cur_y - e->scroll_y);
        int cur_screen_x = 1 + (e->cur_x - e->scroll_x);
        if (cur_screen_y < 2) cur_screen_y = 2;
        if (cur_screen_y > scr_h - 1) cur_screen_y = scr_h - 1;
        if (cur_screen_x < 1) cur_screen_x = 1;
        if (cur_screen_x > scr_w) cur_screen_x = scr_w;
        ConPrint(app, L"\x1b[%d;%dH\x1b[?25h", cur_screen_y, cur_screen_x);
    }
}

void EditScrollLines(CommanderApp *app, int delta) {
    EditState *e = &app->edit;
    int cols = 80, lines = 25;
    GetTerminalSize(app, &cols, &lines);
    int body_h = lines - 2;
    int max_scroll = e->count - body_h;
    if (max_scroll < 0) max_scroll = 0;
    e->scroll_y += delta;
    if (e->scroll_y < 0) e->scroll_y = 0;
    if (e->scroll_y > max_scroll) e->scroll_y = max_scroll;
}

void HandleEditKey(CommanderApp *app, WORD vk, WCHAR ch, DWORD ctrl_state) {
    EditState *e = &app->edit;
    bool ctrl = (ctrl_state & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
    e->status[0] = L'\0';

    if (e->submode == EDIT_SUB_HELP) {
        if (vk == VK_ESCAPE || vk == VK_F1) e->submode = EDIT_SUB_NONE;
        return;
    }
    if (e->submode == EDIT_SUB_SAVE_CONFIRM) {
        if (vk == VK_ESCAPE) { e->submode = EDIT_SUB_NONE; return; }
        if (ch == L'y' || ch == L'Y' || vk == VK_RETURN) {
            e->submode = EDIT_SUB_NONE;
            if (EditSaveFile(e)) EditClose(app);
            return;
        }
        if (ch == L'n' || ch == L'N') {
            e->submode = EDIT_SUB_NONE;
            EditClose(app);
            return;
        }
        return;
    }
    if (e->submode == EDIT_SUB_SEARCH || e->submode == EDIT_SUB_REPLACE_FIND ||
        e->submode == EDIT_SUB_REPLACE_WITH) {
        if (vk == VK_ESCAPE) { e->submode = EDIT_SUB_NONE; return; }
        if (vk == VK_BACK) {
            if (e->prompt_len > 0) e->prompt_buf[--e->prompt_len] = L'\0';
            return;
        }
        if (vk == VK_RETURN || (e->submode == EDIT_SUB_REPLACE_WITH && vk == VK_F4)) {
            if (e->submode == EDIT_SUB_SEARCH) {
                wcscpy_s(e->search, 256, e->prompt_buf);
                e->submode = EDIT_SUB_NONE;
                if (!EditFindNext(app, e->search)) wcscpy_s(e->status, 128, L"Not found");
            } else if (e->submode == EDIT_SUB_REPLACE_FIND) {
                wcscpy_s(e->search, 256, e->prompt_buf);
                e->submode = EDIT_SUB_REPLACE_WITH;
                wcscpy_s(e->prompt_buf, 256, e->replace);
                e->prompt_len = (int)wcslen(e->prompt_buf);
            } else {
                bool replace_all = (vk == VK_F4);
                wcscpy_s(e->replace, 256, e->prompt_buf);
                e->submode = EDIT_SUB_NONE;
                if (!e->search[0]) return;
                EditSaveUndo(e);
                int replaced = 0;
                size_t slen = wcslen(e->search), rlen = wcslen(e->replace);
                if (replace_all) {
                    for (int y = 0; y < e->count; y++) {
                        int x = 0;
                        for (;;) {
                            WCHAR *line = e->lines[y];
                            int olen = (int)wcslen(line);
                            if (x > olen - (int)slen) break;
                            if (_wcsnicmp(line + x, e->search, slen) == 0) {
                                WCHAR *updated = malloc(((size_t)olen - slen + rlen + 1) * sizeof(WCHAR));
                                if (!updated) break;
                                memcpy(updated, line, (size_t)x * sizeof(WCHAR));
                                memcpy(updated + x, e->replace, rlen * sizeof(WCHAR));
                                wcscpy_s(updated + x + rlen, (size_t)olen - (size_t)x - slen + 1,
                                         line + x + slen);
                                free(line);
                                e->lines[y] = updated;
                                x += (int)rlen;
                                replaced++;
                                e->dirty = true;
                            } else {
                                x++;
                            }
                        }
                    }
                    swprintf_s(e->status, 128, L"Replaced %d occurrence(s)", replaced);
                } else if (EditFindNext(app, e->search)) {
                    WCHAR *line = e->lines[e->cur_y];
                    size_t olen = wcslen(line);
                    WCHAR *updated = malloc((olen - slen + rlen + 1) * sizeof(WCHAR));
                    if (updated) {
                        memcpy(updated, line, (size_t)e->cur_x * sizeof(WCHAR));
                        memcpy(updated + e->cur_x, e->replace, rlen * sizeof(WCHAR));
                        wcscpy_s(updated + e->cur_x + rlen, olen - e->cur_x - slen + 1,
                                 line + e->cur_x + slen);
                        free(line);
                        e->lines[e->cur_y] = updated;
                        e->cur_x += (int)rlen;
                        e->dirty = true;
                        EditEnsureVisible(app);
                    }
                } else {
                    wcscpy_s(e->status, 128, L"Not found");
                }
            }
            return;
        }
        if (ch >= 32 && e->prompt_len < 255) {
            e->prompt_buf[e->prompt_len++] = ch;
            e->prompt_buf[e->prompt_len] = L'\0';
        }
        return;
    }

    int cols = 80, lines = 25;
    GetTerminalSize(app, &cols, &lines);
    int body_h = lines - 2;

    if (ctrl && (vk == 'Z' || ch == 26)) { if (EditRestoreUndo(e)) EditEnsureVisible(app); return; }
    if (ctrl && (vk == 'R' || ch == 18)) { if (EditRedo(e)) EditEnsureVisible(app); return; }
    if (ctrl && (vk == 'S' || ch == 19)) { EditSaveFile(e); return; }
    if (ctrl && (vk == 'C' || ch == 3)) { EditCopyToClipboard(e); return; }
    if (ctrl && (vk == 'V' || ch == 22)) { EditPasteFromClipboard(app); return; }
    if (ctrl && (vk == 'F' || ch == 6)) { vk = VK_F7; }
    if (ctrl && (vk == 'Y' || ch == 25)) { vk = VK_F8; }

    switch (vk) {
        case VK_F1: e->submode = EDIT_SUB_HELP; return;
        case VK_F2: EditSaveFile(e); return;
        case VK_F3:
            if (e->mark_start < 0 || e->mark_end >= 0) {
                e->mark_start = e->cur_y;
                e->mark_end = -1;
            } else {
                e->mark_end = e->cur_y;
            }
            return;
        case VK_F9: e->mark_start = -1; e->mark_end = -1; return;
        case VK_F5:
        case VK_F6: {
            if (e->mark_start < 0) return;
            int lo = e->mark_end >= 0 ? (e->mark_start < e->mark_end ? e->mark_start : e->mark_end) : e->mark_start;
            int hi = e->mark_end >= 0 ? (e->mark_start > e->mark_end ? e->mark_start : e->mark_end) : e->mark_start;
            int n = hi - lo + 1;
            if (vk == VK_F6 && e->cur_y >= lo && e->cur_y <= hi) return;
            EditSaveUndo(e);
            WCHAR **tmp = malloc((size_t)n * sizeof(WCHAR *));
            if (!tmp) return;
            for (int i = 0; i < n; i++) tmp[i] = EditDupSlice(e->lines[lo + i], wcslen(e->lines[lo + i]));
            int dst = e->cur_y;
            for (int i = 0; i < n; i++) EditInsertLineAt(e, dst + i, tmp[i]);
            free(tmp);
            if (vk == VK_F6) {
                int del_start = (dst <= lo) ? lo + n : lo;
                for (int i = 0; i < n; i++) EditDeleteLineAt(e, del_start);
                if (dst > lo) e->cur_y -= n;
            }
            e->mark_start = -1; e->mark_end = -1;
            e->dirty = true;
            EditEnsureVisible(app);
            return;
        }
        case VK_F7:
            e->submode = EDIT_SUB_SEARCH;
            wcscpy_s(e->prompt_buf, 256, e->search);
            e->prompt_len = (int)wcslen(e->prompt_buf);
            return;
        case VK_F4:
            e->submode = EDIT_SUB_REPLACE_FIND;
            wcscpy_s(e->prompt_buf, 256, e->search);
            e->prompt_len = (int)wcslen(e->prompt_buf);
            return;
        case VK_F8:
            EditSaveUndo(e);
            EditDeleteLineAt(e, e->cur_y);
            EditEnsureVisible(app);
            return;
        case VK_F10:
        case VK_ESCAPE:
            if (e->dirty) e->submode = EDIT_SUB_SAVE_CONFIRM;
            else EditClose(app);
            return;
        case VK_INSERT: e->insert_mode = !e->insert_mode; return;
        case VK_UP: e->cur_y--; EditEnsureVisible(app); return;
        case VK_DOWN: e->cur_y++; EditEnsureVisible(app); return;
        case VK_LEFT:
            if (ctrl) {
                const WCHAR *line = e->lines[e->cur_y];
                while (e->cur_x > 0 && !iswalnum((wint_t)line[e->cur_x - 1]) && line[e->cur_x - 1] != L'_') e->cur_x--;
                while (e->cur_x > 0 && (iswalnum((wint_t)line[e->cur_x - 1]) || line[e->cur_x - 1] == L'_')) e->cur_x--;
            } else {
                if (e->cur_x > 0) e->cur_x--;
                else if (e->cur_y > 0) { e->cur_y--; e->cur_x = (int)wcslen(e->lines[e->cur_y]); }
            }
            EditEnsureVisible(app);
            return;
        case VK_RIGHT: {
            int len = (int)wcslen(e->lines[e->cur_y]);
            if (ctrl) {
                const WCHAR *line = e->lines[e->cur_y];
                while (e->cur_x < len && (iswalnum((wint_t)line[e->cur_x]) || line[e->cur_x] == L'_')) e->cur_x++;
                while (e->cur_x < len && !iswalnum((wint_t)line[e->cur_x]) && line[e->cur_x] != L'_') e->cur_x++;
            } else {
                if (e->cur_x < len) e->cur_x++;
                else if (e->cur_y + 1 < e->count) { e->cur_y++; e->cur_x = 0; }
            }
            EditEnsureVisible(app);
            return;
        }
        case VK_HOME:
            if (ctrl) e->cur_y = 0;
            e->cur_x = 0;
            EditEnsureVisible(app);
            return;
        case VK_END:
            if (ctrl) e->cur_y = e->count - 1;
            e->cur_x = (int)wcslen(e->lines[e->cur_y]);
            EditEnsureVisible(app);
            return;
        case VK_PRIOR: e->cur_y -= body_h; EditEnsureVisible(app); return;
        case VK_NEXT: e->cur_y += body_h; EditEnsureVisible(app); return;
        case VK_RETURN: {
            EditSaveUndo(e);
            WCHAR *line = e->lines[e->cur_y];
            WCHAR *head = EditDupSlice(line, (size_t)e->cur_x);
            WCHAR *tail = EditDupSlice(line + e->cur_x, wcslen(line + e->cur_x));
            if (head && tail) {
                free(line);
                e->lines[e->cur_y] = head;
                EditInsertLineAt(e, e->cur_y + 1, tail);
                e->cur_y++;
                e->cur_x = 0;
                e->dirty = true;
                EditEnsureVisible(app);
            } else { free(head); free(tail); }
            return;
        }
        case VK_BACK: {
            EditSaveUndo(e);
            WCHAR *line = e->lines[e->cur_y];
            if (e->cur_x > 0) {
                size_t len = wcslen(line);
                memmove(&line[e->cur_x - 1], &line[e->cur_x],
                        (len - (size_t)e->cur_x + 1) * sizeof(WCHAR));
                e->cur_x--;
                e->dirty = true;
            } else if (e->cur_y > 0) {
                WCHAR *prev = e->lines[e->cur_y - 1];
                size_t plen = wcslen(prev), clen = wcslen(line);
                WCHAR *joined = malloc((plen + clen + 1) * sizeof(WCHAR));
                if (joined) {
                    memcpy(joined, prev, plen * sizeof(WCHAR));
                    memcpy(joined + plen, line, (clen + 1) * sizeof(WCHAR));
                    free(prev);
                    e->lines[e->cur_y - 1] = joined;
                    EditDeleteLineAt(e, e->cur_y);
                    e->cur_y--;
                    e->cur_x = (int)plen;
                }
            }
            EditEnsureVisible(app);
            return;
        }
        case VK_DELETE: {
            EditSaveUndo(e);
            WCHAR *line = e->lines[e->cur_y];
            size_t len = wcslen(line);
            if ((size_t)e->cur_x < len) {
                memmove(&line[e->cur_x], &line[e->cur_x + 1],
                        (len - (size_t)e->cur_x) * sizeof(WCHAR));
                e->dirty = true;
            } else if (e->cur_y + 1 < e->count) {
                WCHAR *next = e->lines[e->cur_y + 1];
                size_t nlen = wcslen(next);
                WCHAR *joined = malloc((len + nlen + 1) * sizeof(WCHAR));
                if (joined) {
                    memcpy(joined, line, len * sizeof(WCHAR));
                    memcpy(joined + len, next, (nlen + 1) * sizeof(WCHAR));
                    free(line);
                    e->lines[e->cur_y] = joined;
                    EditDeleteLineAt(e, e->cur_y + 1);
                }
            }
            EditEnsureVisible(app);
            return;
        }
        default:
            break;
    }

    if (vk == VK_TAB || ch >= 32) {
        EditSaveUndo(e);
        int spaces = (vk == VK_TAB) ? (4 - (e->cur_x % 4)) : 1;
        WCHAR *line = e->lines[e->cur_y];
        size_t len = wcslen(line);
        if (vk != VK_TAB && !e->insert_mode && (size_t)e->cur_x < len) {
            line[e->cur_x++] = ch;
            e->dirty = true;
        } else {
            WCHAR *grown = realloc(line, (len + (size_t)spaces + 1) * sizeof(WCHAR));
            if (grown) {
                e->lines[e->cur_y] = grown;
                memmove(&grown[e->cur_x + spaces], &grown[e->cur_x],
                        (len - (size_t)e->cur_x + 1) * sizeof(WCHAR));
                for (int s = 0; s < spaces; s++) {
                    grown[e->cur_x + s] = (vk == VK_TAB) ? L' ' : ch;
                }
                e->cur_x += spaces;
                e->dirty = true;
            }
        }
        EditEnsureVisible(app);
    }
}

void EditMouseClick(CommanderApp *app, int x, int y, int cols, int lines) {
    EditState *e = &app->edit;
    if (y == lines) {
        int slot_w = cols / 10;
        if (slot_w < 8) slot_w = 8;
        int fn = (x - 1) / slot_w + 1;
        if (fn >= 1 && fn <= 10) HandleEditKey(app, (WORD)(VK_F1 + fn - 1), 0, 0);
    } else if (y >= 2 && y <= lines - 1) {
        e->cur_y = e->scroll_y + (y - 2);
        e->cur_x = e->scroll_x + (x - 1);
        EditEnsureVisible(app);
    }
}

bool EditSelfTest(void) {
    CommanderApp app = {0};
    const BYTE lf_sample[] = "one\ntwo";
    EditLoadBuffer(&app.edit, lf_sample, (DWORD)strlen((const char *)lf_sample));
    if (app.edit.crlf || app.edit.count != 2) { EditFreeAll(&app); return false; }

    WCHAR tmp_root[MAX_PATH_LEN];
    if (GetTempPathW(MAX_PATH_LEN, tmp_root) == 0) { EditFreeAll(&app); return false; }
    swprintf_s(app.edit.path, MAX_PATH_LEN, L"%lscc_edit_lf_%lu.txt", tmp_root, GetCurrentProcessId());
    if (!EditSaveFile(&app.edit)) { EditFreeAll(&app); return false; }

    HANDLE hf = CreateFileW(app.edit.path, GENERIC_READ, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) { EditFreeAll(&app); return false; }
    char saved[32] = "";
    DWORD r = 0;
    ReadFile(hf, saved, sizeof(saved) - 1, &r, NULL);
    CloseHandle(hf);
    DeleteFileW(app.edit.path);
    if (r != 7 || memcmp(saved, "one\ntwo", 7) != 0) { EditFreeAll(&app); return false; }

    app.edit.cur_y = 0;
    app.edit.cur_x = 3;
    EditSaveUndo(&app.edit);
    HandleEditKey(&app, VK_RETURN, L'\r', 0);
    HandleEditKey(&app, 0, L'x', 0);
    if (app.edit.count != 3 || !EditRestoreUndo(&app.edit) || !EditRestoreUndo(&app.edit)) {
        EditFreeAll(&app);
        return false;
    }
    bool ok = (app.edit.count == 2 && wcscmp(app.edit.lines[0], L"one") == 0);
    if (ok) {
        ok = EditRedo(&app.edit) && app.edit.count == 3;
    }
    EditFreeAll(&app);
    return ok;
}
