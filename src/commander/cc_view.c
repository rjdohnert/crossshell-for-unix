#include "commander.h"

static void ViewFreeLines(ViewState *v) {
    if (v->lines) {
        for (int i = 0; i < v->line_count; i++) free(v->lines[i]);
        free(v->lines);
        v->lines = NULL;
    }
    v->line_count = 0;
    v->cap = 0;
}

void ViewFreeAll(CommanderApp *app) {
    ViewState *v = &app->view;
    ViewFreeLines(v);
    free(v->raw);
    v->raw = NULL;
    v->raw_size = 0;
    v->total_size = 0;
    v->chunk_offset = 0;
    v->searching = false;
}

static void ViewAddLine(ViewState *v, WCHAR *line) {
    if (!line) return;
    if (v->line_count >= v->cap) {
        int next = v->cap ? v->cap * 2 : 128;
        WCHAR **grown = realloc(v->lines, (size_t)next * sizeof(WCHAR *));
        if (!grown) { free(line); return; }
        v->lines = grown;
        v->cap = next;
    }
    v->lines[v->line_count++] = line;
}

static void ViewRebuildLines(ViewState *v) {
    ViewFreeLines(v);
    v->scroll = 0;
    v->scroll_x = 0;
    if (!v->raw || v->raw_size == 0) {
        WCHAR *empty = malloc(32 * sizeof(WCHAR));
        if (empty) { wcscpy_s(empty, 32, L"(empty file)"); ViewAddLine(v, empty); }
        return;
    }
    if (v->hex_mode) {
        for (DWORD off = 0; off < v->raw_size; off += 16) {
            WCHAR *hline = malloc(128 * sizeof(WCHAR));
            if (!hline) break;
            ULONGLONG abs_off = v->chunk_offset + off;
            int pos = swprintf_s(hline, 128, L"%08llX: ", abs_off);
            for (DWORD j = 0; j < 16; j++) {
                if (off + j < v->raw_size) pos += swprintf_s(hline + pos, 128 - (size_t)pos, L"%02X ", v->raw[off + j]);
                else pos += swprintf_s(hline + pos, 128 - (size_t)pos, L"   ");
                if (j == 7) pos += swprintf_s(hline + pos, 128 - (size_t)pos, L" ");
            }
            pos += swprintf_s(hline + pos, 128 - (size_t)pos, L"| ");
            for (DWORD j = 0; j < 16 && off + j < v->raw_size; j++) {
                BYTE b = v->raw[off + j];
                hline[pos++] = (b >= 32 && b < 127) ? (WCHAR)b : L'.';
            }
            hline[pos] = L'\0';
            ViewAddLine(v, hline);
        }
        return;
    }

    DWORD pos = (v->chunk_offset == 0 && v->raw_size >= 3 &&
                 v->raw[0] == 0xEF && v->raw[1] == 0xBB && v->raw[2] == 0xBF) ? 3 : 0;
    while (pos < v->raw_size) {
        DWORD start = pos;
        while (pos < v->raw_size && v->raw[pos] != '\n') pos++;
        DWORD len = pos - start;
        if (len > 0 && v->raw[start + len - 1] == '\r') len--;
        char *line_utf8 = malloc((size_t)len + 1);
        if (!line_utf8) break;
        for (DWORD k = 0; k < len; k++) {
            BYTE ch = v->raw[start + k];
            line_utf8[k] = (ch == '\t') ? ' ' : (ch < 32 ? '.' : (char)ch);
        }
        line_utf8[len] = '\0';
        int wlen = len > 0 ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, line_utf8, -1, NULL, 0) : 1;
        UINT cp = CP_UTF8;
        if (len > 0 && wlen <= 0) { cp = CP_ACP; wlen = MultiByteToWideChar(cp, 0, line_utf8, -1, NULL, 0); }
        WCHAR *wline = malloc((size_t)(wlen > 0 ? wlen : 1) * sizeof(WCHAR));
        if (!wline) { free(line_utf8); break; }
        if (len == 0) wline[0] = L'\0';
        else MultiByteToWideChar(cp, 0, line_utf8, -1, wline, wlen);
        free(line_utf8);
        ViewAddLine(v, wline);
        if (pos < v->raw_size && v->raw[pos] == '\n') pos++;
    }
    if (v->line_count == 0) {
        WCHAR *empty = malloc(32 * sizeof(WCHAR));
        if (empty) { wcscpy_s(empty, 32, L"(empty file)"); ViewAddLine(v, empty); }
    }
}

static bool ViewLoadChunk(CommanderApp *app, ULONGLONG offset) {
    ViewState *v = &app->view;
    HANDLE h_file = CreateFileW(v->path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h_file == INVALID_HANDLE_VALUE) { SetWin32Status(app, L"View file", GetLastError()); return false; }

    LARGE_INTEGER fsize = {0};
    GetFileSizeEx(h_file, &fsize);
    v->total_size = (ULONGLONG)fsize.QuadPart;
    if (offset >= v->total_size && v->total_size > 0) {
        offset = (v->total_size > VIEW_CHUNK_BYTES) ? (v->total_size - VIEW_CHUNK_BYTES) : 0;
    }

    LARGE_INTEGER seek_pos;
    seek_pos.QuadPart = (LONGLONG)offset;
    SetFilePointerEx(h_file, seek_pos, NULL, FILE_BEGIN);

    ULONGLONG remaining = (v->total_size > offset) ? (v->total_size - offset) : 0;
    DWORD to_read = (remaining > VIEW_CHUNK_BYTES) ? VIEW_CHUNK_BYTES : (DWORD)remaining;

    free(v->raw);
    v->raw = malloc(to_read ? to_read : 1);
    if (!v->raw) { CloseHandle(h_file); SetStatus(app, L"Out of memory"); return false; }

    DWORD bytes_read = 0;
    BOOL read_ok = (to_read == 0) ? TRUE : ReadFile(h_file, v->raw, to_read, &bytes_read, NULL);
    CloseHandle(h_file);
    if (!read_ok) { ViewFreeAll(app); SetWin32Status(app, L"Read file", GetLastError()); return false; }

    v->chunk_offset = offset;
    v->raw_size = bytes_read;
    ViewRebuildLines(v);
    return true;
}

static bool ViewFindNext(ViewState *v) {
    if (!v->search_buf[0] || v->line_count <= 0) return false;
    size_t nlen = wcslen(v->search_buf);
    for (int pass = 0; pass < 2; pass++) {
        int start_i = (pass == 0) ? v->scroll + 1 : 0;
        int end_i = (pass == 0) ? v->line_count : v->scroll + 1;
        for (int i = start_i; i < end_i; i++) {
            const WCHAR *line = v->lines[i];
            int llen = (int)wcslen(line);
            for (int x = 0; x <= llen - (int)nlen; x++) {
                if (_wcsnicmp(line + x, v->search_buf, nlen) == 0) {
                    v->scroll = i;
                    return true;
                }
            }
        }
    }
    return false;
}

void OpenViewerForSelected(CommanderApp *app, Panel *active) {
    if (active->selected_idx < 0 || active->selected_idx >= active->item_count) return;
    FileItem *item = &active->items[active->selected_idx];
    if (item->is_dir) { SetStatus(app, L"Select a file to view"); return; }

    JoinPath(active->current_path, item->name, app->view.path, MAX_PATH_LEN);
    wcsncpy_s(app->view.title, MAX_PATH, item->name, _TRUNCATE);
    app->view.hex_mode = false;
    app->view.searching = false;
    if (ViewLoadChunk(app, 0)) app->modal = MODAL_VIEW;
}

void DrawViewModal(CommanderApp *app, int scr_w, int scr_h) {
    const ViewState *v = &app->view;
    const CommanderTheme *th = GetTheme(app);
    int box_w = scr_w - 4, box_h = scr_h - 4, inner = box_w - 2, body_h = box_h - 3;
    ConPrint(app, L"%ls\x1b[3;3H╔═ View: %-*ls╗", th->panel, inner - 8, v->title);
    for (int r = 0; r < body_h; r++) {
        int line_idx = v->scroll + r;
        ConPrint(app, L"\x1b[%d;3H║", 4 + r);
        if (line_idx < v->line_count) {
            const WCHAR *src = v->lines[line_idx];
            int slen = (int)wcslen(src);
            if (v->scroll_x < slen) {
                WCHAR clipped[512];
                int max_c = inner < 511 ? inner : 511;
                wcsncpy_s(clipped, 512, src + v->scroll_x, (size_t)max_c);
                clipped[max_c] = L'\0';
                ConPrint(app, L"%-*ls", inner, clipped);
            } else {
                ConPrint(app, L"%*ls", inner, L"");
            }
        } else {
            ConPrint(app, L"%*ls", inner, L"");
        }
        ConPrint(app, L"║");
    }
    ConPrint(app, L"\x1b[%d;3H╠", 3 + box_h - 2);
    for (int i = 0; i < inner; i++) ConPrint(app, L"═");
    ConPrint(app, L"╣");
    WCHAR footer[160];
    if (v->searching) {
        swprintf_s(footer, 160, L" Search: %ls", v->search_buf);
    } else if (v->total_size > VIEW_CHUNK_BYTES) {
        swprintf_s(footer, 160,
                   L" Line %d/%d (%ls) @%lluKB/%lluKB | [F4/H] Hex [F5/F6] 1MB [F7] Find [Esc]",
                   v->line_count > 0 ? v->scroll + 1 : 0, v->line_count,
                   v->hex_mode ? L"HEX" : L"TEXT",
                   v->chunk_offset / 1024, v->total_size / 1024);
    } else {
        swprintf_s(footer, 160,
                   L" Line %d/%d (%ls) | [F4/H] Hex  [F7] Search  [n] Next  [Esc/F3] Close",
                   v->line_count > 0 ? v->scroll + 1 : 0, v->line_count,
                   v->hex_mode ? L"HEX" : L"TEXT");
    }
    if ((int)wcslen(footer) > inner) footer[inner] = L'\0';
    ConPrint(app, L"\x1b[%d;3H║%ls%-*ls%ls║", 3 + box_h - 1, th->panel_sel_active, inner, footer, th->panel);
}

void ViewScrollLines(CommanderApp *app, int delta) {
    int cols = 80, lines = 25;
    GetTerminalSize(app, &cols, &lines);
    int view_h = lines - 7;
    int max_scroll = app->view.line_count - view_h;
    if (max_scroll < 0) max_scroll = 0;
    app->view.scroll += delta;
    if (app->view.scroll < 0) app->view.scroll = 0;
    if (app->view.scroll > max_scroll) app->view.scroll = max_scroll;
}

void HandleViewKey(CommanderApp *app, WORD vk, WCHAR ch) {
    ViewState *v = &app->view;
    int cols = 80, lines = 25;
    GetTerminalSize(app, &cols, &lines);
    int view_h = lines - 7;

    if (v->searching) {
        if (vk == VK_ESCAPE) { v->searching = false; return; }
        if (vk == VK_BACK) {
            if (v->search_len > 0) v->search_buf[--v->search_len] = L'\0';
            return;
        }
        if (vk == VK_RETURN) {
            v->searching = false;
            ViewFindNext(v);
            return;
        }
        if (ch >= 32 && v->search_len < 127) {
            v->search_buf[v->search_len++] = ch;
            v->search_buf[v->search_len] = L'\0';
        }
        return;
    }

    if (vk == VK_ESCAPE || vk == VK_F3) { ViewFreeAll(app); app->modal = MODAL_NONE; }
    else if (vk == VK_F4 || ch == L'h' || ch == L'H') { v->hex_mode = !v->hex_mode; ViewRebuildLines(v); }
    else if (vk == VK_F7 || ch == L'/') {
        v->searching = true;
        v->search_buf[0] = L'\0';
        v->search_len = 0;
    } else if (ch == L'n' || ch == L'N') {
        ViewFindNext(v);
    } else if (vk == VK_F5 && v->chunk_offset > 0) {
        ULONGLONG prev = (v->chunk_offset > VIEW_CHUNK_BYTES) ? (v->chunk_offset - VIEW_CHUNK_BYTES) : 0;
        ViewLoadChunk(app, prev);
    } else if (vk == VK_F6 && v->chunk_offset + v->raw_size < v->total_size) {
        ViewLoadChunk(app, v->chunk_offset + VIEW_CHUNK_BYTES);
    }
    else if (vk == VK_UP) ViewScrollLines(app, -1);
    else if (vk == VK_DOWN) ViewScrollLines(app, 1);
    else if (vk == VK_LEFT) { if (v->scroll_x > 0) v->scroll_x -= 4; if (v->scroll_x < 0) v->scroll_x = 0; }
    else if (vk == VK_RIGHT) { v->scroll_x += 4; }
    else if (vk == VK_HOME) { v->scroll_x = 0; }
    else if (vk == VK_PRIOR) ViewScrollLines(app, -view_h);
    else if (vk == VK_NEXT) ViewScrollLines(app, view_h);
}

bool ViewSelfTest(void) {
    CommanderApp app = {0};
    WCHAR tmp_root[MAX_PATH_LEN];
    if (GetTempPathW(MAX_PATH_LEN, tmp_root) == 0) return false;
    swprintf_s(app.view.path, MAX_PATH_LEN, L"%lscc_view_test_%lu.bin",
               tmp_root, GetCurrentProcessId());
    HANDLE hf = CreateFileW(app.view.path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                            FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) return false;
    DWORD sz = VIEW_CHUNK_BYTES + 64;
    BYTE *buf = malloc(sz);
    if (!buf) { CloseHandle(hf); DeleteFileW(app.view.path); return false; }
    memset(buf, 'A', sz);
    buf[VIEW_CHUNK_BYTES] = 'Z';
    DWORD w = 0;
    WriteFile(hf, buf, sz, &w, NULL);
    CloseHandle(hf);
    free(buf);

    app.view.hex_mode = true;
    bool ok = ViewLoadChunk(&app, 0) && app.view.raw_size == VIEW_CHUNK_BYTES &&
              ViewLoadChunk(&app, VIEW_CHUNK_BYTES) && app.view.raw_size == 64 &&
              app.view.raw[0] == 'Z' && app.view.line_count == 4;
    if (ok) {
        app.view.hex_mode = false;
        HandleViewKey(&app, VK_RIGHT, 0);
        ok = (app.view.scroll_x == 4);
        HandleViewKey(&app, VK_HOME, 0);
        ok = ok && (app.view.scroll_x == 0);
    }
    ViewFreeAll(&app);
    DeleteFileW(app.view.path);
    return ok;
}
