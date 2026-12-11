#include "commander.h"

void UiFreeAll(CommanderApp *app) {
    free(app->find.results);
    app->find.results = NULL;
    app->find.count = 0;
    app->find.sel = 0;
    app->find.scroll = 0;
}

static void FindFilesRecursiveWalk(FindState *f, const WCHAR *dir, const WCHAR *mask, int depth) {
    if (depth > 32 || f->count >= MAX_FIND_RESULTS) return;
    WCHAR query[MAX_PATH_LEN];
    JoinPath(dir, L"*", query, MAX_PATH_LEN);
    WIN32_FIND_DATAW data;
    HANDLE hf = FindFirstFileW(query, &data);
    if (hf == INVALID_HANDLE_VALUE) return;
    do {
        if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0) continue;
        if (WildcardMatchI(mask, data.cFileName)) {
            if (!f->results) {
                f->results = calloc(MAX_FIND_RESULTS, sizeof(FindMatch));
                if (!f->results) break;
            }
            if (f->count < MAX_FIND_RESULTS) {
                wcscpy_s(f->results[f->count].dir, MAX_PATH_LEN, dir);
                wcscpy_s(f->results[f->count].name, MAX_PATH, data.cFileName);
                f->count++;
            }
        }
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
            !(data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
            f->count < MAX_FIND_RESULTS) {
            WCHAR sub[MAX_PATH_LEN];
            JoinPath(dir, data.cFileName, sub, MAX_PATH_LEN);
            FindFilesRecursiveWalk(f, sub, mask, depth + 1);
        }
    } while (FindNextFileW(hf, &data) && f->count < MAX_FIND_RESULTS);
    FindClose(hf);
}

static const WCHAR *g_menu_headers[6] = {
    L"Left", L"File", L"Disk", L"Commands", L"Options", L"Right"
};

static const WCHAR *g_menu_items[6][4] = {
    { L"Sort: Name / Ext", L"Sort: Size / Time", L"Reverse Sort", L"Refresh Left" },
    { L"View (F3)", L"Edit (F4)", L"Copy (F5)", L"Delete (F8)" },
    { L"Drive (Left)", L"Drive (Right)", L"Refresh Both", L"Home Directory" },
    { L"Find Files (Alt+F7)", L"Rename/Move (F6)", L"Equalize Panels", L"User Menu (F2)" },
    { L"Color Theme (Alt+T)", L"Show Hidden (^H)", L"Console View (^O)", L"Quit (F10)" },
    { L"Sort: Name / Ext", L"Sort: Size / Time", L"Reverse Sort", L"Refresh Right" }
};

void DrawBoxModal(CommanderApp *app, int scr_w, int scr_h, int box_w, int box_h, const WCHAR *title) {
    const CommanderTheme *th = GetTheme(app);
    int start_x = (scr_w - box_w) / 2 + 1;
    int start_y = (scr_h - box_h) / 2 + 1;
    int inner = box_w - 2;
    ConPrint(app, L"%ls\x1b[%d;%dH╔", th->modal, start_y, start_x);
    int title_len = (int)wcslen(title);
    int left_pad = (inner - title_len - 2) / 2;
    if (left_pad < 1) left_pad = 1;
    for (int i = 0; i < left_pad; i++) ConPrint(app, L"═");
    ConPrint(app, L" %ls ", title);
    for (int i = left_pad + title_len + 2; i < inner; i++) ConPrint(app, L"═");
    ConPrint(app, L"╗");
    for (int r = 1; r < box_h - 1; r++) ConPrint(app, L"\x1b[%d;%dH║%*ls║", start_y + r, start_x, inner, L"");
    ConPrint(app, L"\x1b[%d;%dH╚", start_y + box_h - 1, start_x);
    for (int i = 0; i < inner; i++) ConPrint(app, L"═");
    ConPrint(app, L"╝");
}

static void DrawPanel(CommanderApp *app, const Panel *p, int start_x, int start_y,
                      int width, int height, bool is_active) {
    const CommanderTheme *th = GetTheme(app);
    int inner_w = width - 2;
    int file_list_h = height - 4;
    int name_col_w = inner_w - 35;
    if (name_col_w < 8) name_col_w = 8;
    int name_text_w = name_col_w - 1;

    ConPrint(app, L"\x1b[%d;%dH%ls", start_y, start_x, is_active ? th->panel_active_hdr : th->panel);

    WCHAR title[MAX_PATH_LEN];
    swprintf_s(title, MAX_PATH_LEN, L" %ls ", p->current_path);
    int max_title = inner_w - 4;
    if (max_title < 4) max_title = 4;
    if ((int)wcslen(title) > max_title) {
        size_t full_len = wcslen(p->current_path);
        size_t keep = (size_t)(max_title - 5);
        if (keep < full_len) {
            swprintf_s(title, MAX_PATH_LEN, L" ...%ls ", p->current_path + (full_len - keep));
        }
    }

    ConPrint(app, L"╔═%ls", title);
    for (int i = 2 + (int)wcslen(title); i < width - 1; i++) ConPrint(app, L"═");
    ConPrint(app, L"╗%ls", th->panel);

    int label_pad = name_text_w - 4;
    if (label_pad < 0) label_pad = 0;
    ConPrint(app, L"\x1b[%d;%dH║%ls Name%*ls│    Size    │    Date    │  Time  %ls║",
             start_y + 1, start_x, th->panel_col_hdr, label_pad, L"", th->panel);

    for (int r = 0; r < file_list_h; r++) {
        int idx = p->scroll_offset + r;
        ConPrint(app, L"\x1b[%d;%dH║", start_y + 2 + r, start_x);

        if (idx < p->item_count) {
            const FileItem *item = &p->items[idx];
            bool is_sel = (idx == p->selected_idx);

            if (is_sel && is_active) ConPrint(app, item->tagged ? th->panel_tagged_sel : th->panel_sel_active);
            else if (is_sel && !is_active) ConPrint(app, item->tagged ? th->panel_tagged_sel : th->panel_sel_inactive);
            else ConPrint(app, item->tagged ? th->panel_tagged : th->panel);

            WCHAR name_display[MAX_PATH];
            int copy_w = name_text_w < MAX_PATH - 1 ? name_text_w : MAX_PATH - 1;
            wcsncpy_s(name_display, MAX_PATH, item->name, (size_t)copy_w);
            name_display[copy_w] = L'\0';

            WCHAR size_buf[16];
            if (item->is_dir && !item->size_known) {
                swprintf_s(size_buf, 16, item->is_reparse ? L"  <LINK>   " : L"   <DIR>   ");
            } else {
                FormatSize(item->size, size_buf, 16);
            }

            WCHAR date_buf[12] = L"", time_buf[10] = L"";
            if (wcscmp(item->name, L"..") != 0) FormatFileTime(&item->write_time, date_buf, time_buf);

            ConPrint(app, L" %-*ls│%11ls │ %10ls │%8ls",
                     name_text_w, name_display, size_buf, date_buf, time_buf);
            ConPrint(app, L"%ls║", th->panel);
        } else {
            ConPrint(app, L"%*ls║", inner_w, L"");
        }
    }

    ConPrint(app, L"\x1b[%d;%dH╠", start_y + height - 2, start_x);
    for (int i = 0; i < inner_w; i++) ConPrint(app, L"═");
    ConPrint(app, L"╣");

    ConPrint(app, L"\x1b[%d;%dH║", start_y + height - 1, start_x);
    int tagged_count = 0;
    ULONGLONG tagged_bytes = 0;
    for (int i = 0; i < p->item_count; i++) {
        if (p->items[i].tagged) {
            tagged_count++;
            tagged_bytes += p->items[i].size;
        }
    }
    if (tagged_count > 0) {
        WCHAR summary[MAX_PATH_LEN];
        swprintf_s(summary, MAX_PATH_LEN, L" %d selected (%llu bytes)", tagged_count, tagged_bytes);
        if ((int)wcslen(summary) > inner_w) summary[inner_w] = L'\0';
        ConPrint(app, L"%ls%-*ls%ls", th->panel_tagged, inner_w, summary, th->panel);
    } else if (p->selected_idx < p->item_count) {
        const FileItem *cur = &p->items[p->selected_idx];
        ULONGLONG free_b = 0;
        WCHAR free_buf[24] = L"";
        if (GetDriveFreeBytes(p->current_path, &free_b, NULL)) {
            WCHAR sz[16];
            FormatSize(free_b, sz, 16);
            swprintf_s(free_buf, 24, L" | %ls free", sz);
        }
        WCHAR summary[MAX_PATH_LEN];
        if (cur->is_dir && !cur->size_known) swprintf_s(summary, MAX_PATH_LEN, L" %ls%ls", cur->name, free_buf);
        else swprintf_s(summary, MAX_PATH_LEN, L" %ls: %llu B%ls", cur->name, cur->size, free_buf);
        if ((int)wcslen(summary) > inner_w) summary[inner_w] = L'\0';
        ConPrint(app, L"%ls%-*ls%ls", th->panel_footer, inner_w, summary, th->panel);
    } else {
        ConPrint(app, L"%-*ls", inner_w, L" Empty");
    }
    ConPrint(app, L"║");

    ConPrint(app, L"\x1b[%d;%dH╚", start_y + height, start_x);
    for (int i = 0; i < inner_w; i++) ConPrint(app, L"═");
    ConPrint(app, L"╝");
}

static void DrawHelpOverlay(CommanderApp *app, int scr_w, int scr_h) {
    int box_w = 72, box_h = 17;
    int start_x = (scr_w - box_w) / 2 + 1, start_y = (scr_h - box_h) / 2 + 1;
    static const WCHAR *lines[] = {
        L"║ Keybindings & Navigation:                                            ║",
        L"║   [Tab] / [Ins]   Switch/Complete | Tag (+ / - masks, ^H hidden)     ║",
        L"║   [Up/Down/Pg]    Navigate (/ quick-search, Alt+F7 find, ^E history) ║",
        L"║   [Enter]         Open dir / run .exe / run typed command (^Enter)   ║",
        L"║   [F1] / [F2]     Help / User Menu (Execute, Run in PATH, Drives)    ║",
        L"║   [F3] / [F4]     Text/Hex Viewer (F7 Find) / CC Edit (Shift+F4 New) ║",
        L"║   [F5] / [F6]     Copy / Rename or Move (supports tagged batches)    ║",
        L"║   [F7] / [F8]     Mkdir / Delete with confirmation                   ║",
        L"║   [F9] / [F10]    Top menu bar / Quit (Ctrl+O toggles console view)  ║",
        L"║                                                                      ║",
        L"║ Engineering Highlights:                                              ║",
        L"║   • Modular Win32/VT architecture with dynamic heap-backed panels.   ║",
        L"║   • Synchronized frame buffering and reparse-safe file operations.   ║",
        L"║                                                                      ║",
        L"║                     Press [ESC] or [F1] to return                    ║"
    };
    ConPrint(app, L"\x1b[40;37m");
    ConPrint(app, L"\x1b[%d;%dH╔════════════════════ CrossShell Commander - Help ════════════════════╗",
             start_y, start_x);
    for (int i = 0; i < 15; i++) ConPrint(app, L"\x1b[%d;%dH%ls", start_y + 1 + i, start_x, lines[i]);
    ConPrint(app, L"\x1b[%d;%dH╚══════════════════════════════════════════════════════════════════════╝",
             start_y + 16, start_x);
}

static void DrawInputModal(CommanderApp *app, int scr_w, int scr_h) {
    const CommanderTheme *th = GetTheme(app);
    int box_w = 64, box_h = 7;
    int start_x = (scr_w - box_w) / 2 + 1, start_y = (scr_h - box_h) / 2 + 1;
    DrawBoxModal(app, scr_w, scr_h, box_w, box_h, app->modal_title);
    ConPrint(app, L"%ls\x1b[%d;%dH%-58ls", th->modal, start_y + 2, start_x + 3, app->modal_prompt);
    int len = (int)wcslen(app->modal_input);
    const WCHAR *visible = len > 57 ? app->modal_input + (len - 57) : app->modal_input;
    ConPrint(app, L"%ls\x1b[%d;%dH%-58ls", th->input_field, start_y + 3, start_x + 3, visible);
    ConPrint(app, L"%ls\x1b[%d;%dH[Enter] Confirm   [Esc] Cancel", th->modal, start_y + 5, start_x + 3);
}

static void DrawConfirmModal(CommanderApp *app, int scr_w, int scr_h) {
    const CommanderTheme *th = GetTheme(app);
    int box_w = 64, box_h = 6;
    int start_x = (scr_w - box_w) / 2 + 1, start_y = (scr_h - box_h) / 2 + 1;
    DrawBoxModal(app, scr_w, scr_h, box_w, box_h, app->modal_title);
    WCHAR msg[60];
    wcsncpy_s(msg, 60, app->modal_prompt, _TRUNCATE);
    ConPrint(app, L"%ls\x1b[%d;%dH%-58ls", th->modal, start_y + 2, start_x + 3, msg);
    ConPrint(app, L"\x1b[%d;%dH[Y / Enter] Yes    [N / Esc] No", start_y + 4, start_x + 3);
}

static void DrawMenuModal(CommanderApp *app) {
    const CommanderTheme *th = GetTheme(app);
    int col_x[6] = { 2, 8, 14, 20, 30, 39 };
    int x = col_x[app->menu_col];
    ConPrint(app, L"%ls\x1b[2;%dH┌──────────────────────┐", th->modal, x);
    for (int r = 0; r < 4; r++) {
        if (r == app->menu_row)
            ConPrint(app, L"\x1b[%d;%dH│%ls %-20ls %ls│", 3 + r, x, th->modal_sel, g_menu_items[app->menu_col][r], th->modal);
        else
            ConPrint(app, L"\x1b[%d;%dH│ %-20ls │", 3 + r, x, g_menu_items[app->menu_col][r]);
    }
    ConPrint(app, L"\x1b[7;%dH└──────────────────────┘", x);
}

static void DrawDriveModal(CommanderApp *app, int scr_w, int scr_h) {
    const CommanderTheme *th = GetTheme(app);
    int box_w = 42, box_h = app->drive_count + 5;
    if (box_h < 7) box_h = 7;
    if (box_h > scr_h - 4) box_h = scr_h - 4;
    int start_x = (scr_w - box_w) / 2 + 1, start_y = (scr_h - box_h) / 2 + 1;
    DrawBoxModal(app, scr_w, scr_h, box_w, box_h, L"Select Drive");
    for (int i = 0; i < box_h - 4 && i < app->drive_count; i++) {
        if (i == app->drive_sel)
            ConPrint(app, L"\x1b[%d;%dH%ls  %-34ls  %ls", start_y + 2 + i, start_x + 2, th->modal_sel, app->drives[i], th->modal);
        else
            ConPrint(app, L"\x1b[%d;%dH%ls  %-34ls  ", start_y + 2 + i, start_x + 2, th->modal, app->drives[i]);
    }
    ConPrint(app, L"\x1b[%d;%dH[Enter] Switch   [Esc] Cancel", start_y + box_h - 2, start_x + 3);
}

static void DrawUserMenuModal(CommanderApp *app, int scr_w, int scr_h) {
    const CommanderTheme *th = GetTheme(app);
    static const WCHAR *entries[7] = {
        L"1. Execute Selected File",
        L"2. Run Command (in PATH)",
        L"3. Swap Left <-> Right Panels",
        L"4. Equalize Opposite Panel to Active",
        L"5. Go to User Home (%USERPROFILE%)",
        L"6. Select Drive",
        L"7. Refresh Both Panels"
    };
    int box_w = 48, box_h = 12;
    int start_x = (scr_w - box_w) / 2 + 1, start_y = (scr_h - box_h) / 2 + 1;
    DrawBoxModal(app, scr_w, scr_h, box_w, box_h, L"User Menu");
    for (int i = 0; i < 7; i++) {
        if (i == app->user_sel)
            ConPrint(app, L"\x1b[%d;%dH%ls %-42ls %ls", start_y + 2 + i, start_x + 2, th->modal_sel, entries[i], th->modal);
        else
            ConPrint(app, L"\x1b[%d;%dH%ls %-42ls ", start_y + 2 + i, start_x + 2, th->modal, entries[i]);
    }
    ConPrint(app, L"\x1b[%d;%dH[Enter / 1-7] Run   [Esc] Cancel", start_y + 10, start_x + 3);
}

static void DrawThemeModal(CommanderApp *app, int scr_w, int scr_h) {
    const CommanderTheme *th = GetTheme(app);
    int box_w = 42, box_h = THEME_COUNT + 5;
    int start_x = (scr_w - box_w) / 2 + 1, start_y = (scr_h - box_h) / 2 + 1;
    DrawBoxModal(app, scr_w, scr_h, box_w, box_h, L"Color Theme");
    for (int i = 0; i < THEME_COUNT; i++) {
        const WCHAR *mark = (i == (int)app->theme) ? L"*" : L" ";
        if (i == app->theme_sel)
            ConPrint(app, L"\x1b[%d;%dH%ls %ls %-32ls %ls", start_y + 2 + i, start_x + 2,
                     th->modal_sel, mark, GetThemeName((ThemeId)i), th->modal);
        else
            ConPrint(app, L"\x1b[%d;%dH%ls %ls %-32ls ", start_y + 2 + i, start_x + 2,
                     th->modal, mark, GetThemeName((ThemeId)i));
    }
    ConPrint(app, L"\x1b[%d;%dH[Enter] Apply   [Esc] Cancel", start_y + box_h - 2, start_x + 3);
}

static void DrawFindResultsModal(CommanderApp *app, int scr_w, int scr_h) {
    const FindState *f = &app->find;
    const CommanderTheme *th = GetTheme(app);
    int box_w = scr_w - 6, box_h = scr_h - 6;
    int start_x = 4, start_y = 4;
    WCHAR title[64];
    swprintf_s(title, 64, L"Find Results (%d matches)", f->count);
    DrawBoxModal(app, scr_w, scr_h, box_w, box_h, title);

    int list_h = box_h - 4;
    int inner = box_w - 4;
    for (int r = 0; r < list_h; r++) {
        int idx = f->scroll + r;
        ConPrint(app, L"\x1b[%d;%dH", start_y + 2 + r, start_x + 2);
        if (idx < f->count) {
            WCHAR full[MAX_PATH_LEN];
            JoinPath(f->results[idx].dir, f->results[idx].name, full, MAX_PATH_LEN);
            if ((int)wcslen(full) > inner) full[inner] = L'\0';
            ConPrint(app, L"%ls%-*ls%ls", idx == f->sel ? th->modal_sel : th->modal,
                     inner, full, th->modal);
        } else {
            ConPrint(app, L"%ls%*ls", th->modal, inner, L"");
        }
    }
    ConPrint(app, L"\x1b[%d;%dH%ls[Enter] Go to File   [Esc] Close",
             start_y + box_h - 2, start_x + 2, th->modal);
}

static void DrawInfoPanel(CommanderApp *app, const Panel *active,
                          int start_x, int start_y, int width, int height) {
    const CommanderTheme *th = GetTheme(app);
    int inner_w = width - 2;
    int body_h = height - 2;
    ConPrint(app, L"\x1b[%d;%dH%ls╔═ Info ", start_y, start_x, th->panel);
    for (int i = 8; i < width - 1; i++) ConPrint(app, L"═");
    ConPrint(app, L"╗");

    WCHAR root[8] = L"C:\\";
    if (wcslen(active->current_path) >= 2 && active->current_path[1] == L':') {
        root[0] = active->current_path[0];
    }
    WCHAR vol_name[64] = L"(none)", fs_name[32] = L"Unknown";
    GetVolumeInformationW(root, vol_name, 64, NULL, NULL, NULL, fs_name, 32);
    ULONGLONG free_b = 0, total_b = 0;
    GetDriveFreeBytes(active->current_path, &free_b, &total_b);
    WCHAR free_sz[16] = L"?", tot_sz[16] = L"?";
    FormatSize(free_b, free_sz, 16);
    FormatSize(total_b, tot_sz, 16);

    WCHAR info_lines[10][128];
    ZeroMemory(info_lines, sizeof(info_lines));
    swprintf_s(info_lines[0], 128, L" Volume:     %ls (%ls)", vol_name[0] ? vol_name : L"(unlabeled)", fs_name);
    swprintf_s(info_lines[1], 128, L" Disk Free:  %ls / %ls", free_sz, tot_sz);
    swprintf_s(info_lines[2], 128, L" Directory:  %d entries", active->item_count);
    if (active->selected_idx >= 0 && active->selected_idx < active->item_count) {
        const FileItem *cur = &active->items[active->selected_idx];
        swprintf_s(info_lines[4], 128, L" Selected:   %ls", cur->name);
        swprintf_s(info_lines[5], 128, L" Size:       %llu bytes", cur->size);
        swprintf_s(info_lines[6], 128, L" Attributes: %c%c%c%c%c",
                   (cur->attrs & FILE_ATTRIBUTE_READONLY) ? L'R' : L'-',
                   (cur->attrs & FILE_ATTRIBUTE_HIDDEN) ? L'H' : L'-',
                   (cur->attrs & FILE_ATTRIBUTE_SYSTEM) ? L'S' : L'-',
                   (cur->attrs & FILE_ATTRIBUTE_ARCHIVE) ? L'A' : L'-',
                   (cur->attrs & FILE_ATTRIBUTE_REPARSE_POINT) ? L'L' : L'-');
    }

    for (int r = 0; r < body_h; r++) {
        ConPrint(app, L"\x1b[%d;%dH║", start_y + 1 + r, start_x);
        if (r < 10 && info_lines[r][0]) {
            if ((int)wcslen(info_lines[r]) > inner_w) info_lines[r][inner_w] = L'\0';
            ConPrint(app, L"%ls%-*ls%ls", th->panel_footer, inner_w, info_lines[r], th->panel);
        } else {
            ConPrint(app, L"%*ls", inner_w, L"");
        }
        ConPrint(app, L"║");
    }
    ConPrint(app, L"\x1b[%d;%dH╚", start_y + height, start_x);
    for (int i = 0; i < inner_w; i++) ConPrint(app, L"═");
    ConPrint(app, L"╝");
}

void RenderUI(CommanderApp *app) {
    int cols = 80, lines = 25;
    GetTerminalSize(app, &cols, &lines);

    BeginFrame(app);
    if (app->modal == MODAL_EDIT) {
        DrawEditView(app, cols, lines);
        EndFrame(app);
        return;
    }

    const CommanderTheme *th = GetTheme(app);
    ConPrint(app, L"\x1b[1;1H%ls ", th->menubar);
    int bar_len = 1;
    for (int i = 0; i < 6; i++) {
        if (app->modal == MODAL_MENU && app->menu_col == i)
            ConPrint(app, L"%ls %ls %ls ", th->menubar_active, g_menu_headers[i], th->menubar);
        else
            ConPrint(app, L" %ls  ", g_menu_headers[i]);
        bar_len += (int)wcslen(g_menu_headers[i]) + 3;
    }
    int rem = cols - bar_len;
    if (rem > 2) {
        WCHAR status_clip[128];
        wcsncpy_s(status_clip, 128, app->status_msg, (size_t)(rem - 1));
        status_clip[rem - 1] = L'\0';
        ConPrint(app, L"%*ls", rem, status_clip);
    }

    int panel_w = cols / 2;
    int panel_h = lines - 5;
    if (app->info_panel && app->active_panel == 1)
        DrawInfoPanel(app, app->panels[1], 1, 2, panel_w, panel_h);
    else
        DrawPanel(app, app->panels[0], 1, 2, panel_w, panel_h, app->active_panel == 0);
    if (app->info_panel && app->active_panel == 0)
        DrawInfoPanel(app, app->panels[0], panel_w + 1, 2, cols - panel_w, panel_h);
    else
        DrawPanel(app, app->panels[1], panel_w + 1, 2, cols - panel_w, panel_h, app->active_panel == 1);

    Panel *active = app->panels[app->active_panel];
    if (app->modal == MODAL_QUICK_SEARCH) {
        ConPrint(app, L"\x1b[%d;1H\x1b[46;30m Quick Search: %-*ls\x1b[K",
                 lines - 1, cols - 15, app->quick_buf);
    } else {
        ConPrint(app, L"\x1b[%d;1H\x1b[40;37m%ls> %ls\x1b[K",
                 lines - 1, active->current_path, app->cmd_buf);
    }

    ConPrint(app, L"\x1b[%d;1H\x1b[40;37m", lines);
    static const struct { int num; const WCHAR *label; } fkeys[] = {
        {1, L"Help"}, {2, L"User"}, {3, L"View"}, {4, L"Edit"},
        {5, L"Copy"}, {6, L"RenMov"}, {7, L"Mkdir"}, {8, L"Delete"},
        {9, L"Menu"}, {10, L"Quit"}
    };
    int slot_w = cols / 10;
    if (slot_w < 8) slot_w = 8;
    int label_w = slot_w - 3;
    if (label_w < 6) label_w = 6;
    for (int i = 0; i < 10; i++) {
        ConPrint(app, L"%ls%2d%ls %-*ls\x1b[40;37m ",
                 th->fkey_num, fkeys[i].num, th->fkey_label, label_w - 1, fkeys[i].label);
    }
    ConPrint(app, L"\x1b[K");

    switch (app->modal) {
        case MODAL_HELP: DrawHelpOverlay(app, cols, lines); break;
        case MODAL_INPUT: DrawInputModal(app, cols, lines); break;
        case MODAL_CONFIRM: DrawConfirmModal(app, cols, lines); break;
        case MODAL_VIEW: DrawViewModal(app, cols, lines); break;
        case MODAL_MENU: DrawMenuModal(app); break;
        case MODAL_DRIVE: DrawDriveModal(app, cols, lines); break;
        case MODAL_USER_MENU: DrawUserMenuModal(app, cols, lines); break;
        case MODAL_FIND_RESULTS: DrawFindResultsModal(app, cols, lines); break;
        case MODAL_THEME: DrawThemeModal(app, cols, lines); break;
        case MODAL_EDIT:
        case MODAL_QUICK_SEARCH:
        case MODAL_NONE: break;
    }

    EndFrame(app);
}

static void RecordCmdHistory(CommanderApp *app, const WCHAR *cmd) {
    if (!cmd || !cmd[0]) return;
    if (app->cmd_hist_count == MAX_CMD_HISTORY) {
        memmove(app->cmd_history[0], app->cmd_history[1],
                (MAX_CMD_HISTORY - 1) * sizeof(app->cmd_history[0]));
        app->cmd_hist_count--;
    }
    wcsncpy_s(app->cmd_history[app->cmd_hist_count++], MAX_CMD_LEN, cmd, _TRUNCATE);
    app->cmd_hist_pos = app->cmd_hist_count;
}

static void CompleteCmdToken(CommanderApp *app, const Panel *active) {
    int start = app->cmd_len;
    while (start > 0 && app->cmd_buf[start - 1] != L' ') start--;
    const WCHAR *prefix = app->cmd_buf + start;
    size_t plen = wcslen(prefix);
    if (plen == 0) return;
    for (int i = 0; i < active->item_count; i++) {
        const WCHAR *nm = active->items[i].name;
        if (wcscmp(nm, L"..") == 0) continue;
        if (_wcsnicmp(nm, prefix, plen) == 0) {
            bool has_space = wcschr(nm, L' ') != NULL;
            swprintf_s(app->cmd_buf + start, (size_t)(MAX_CMD_LEN - start),
                       has_space ? L"\"%ls\"" : L"%ls", nm);
            app->cmd_len = (int)wcslen(app->cmd_buf);
            return;
        }
    }
}

static void LaunchExternalCommand(CommanderApp *app, const WCHAR *command_line,
                                  const WCHAR *cwd, bool pause_after) {
    RestoreTerminal(app);
    STARTUPINFOW si = {0};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {0};
    WCHAR mutable_cmd[MAX_CMD_LEN + 64];
    wcsncpy_s(mutable_cmd, MAX_CMD_LEN + 64, command_line, _TRUNCATE);
    if (CreateProcessW(NULL, mutable_cmd, NULL, NULL, TRUE, 0, NULL, cwd, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, INFINITE);
        DWORD code = 0;
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        if (pause_after) {
            ConPrint(app, L"\n[Exit code %lu] Press any key to return to Commander...", code);
            FlushConsoleInputBuffer(app->h_stdin);
            INPUT_RECORD rec;
            DWORD n = 0;
            while (ReadConsoleInputW(app->h_stdin, &rec, 1, &n)) {
                if (rec.EventType == KEY_EVENT && rec.Event.KeyEvent.bKeyDown) break;
            }
        }
        swprintf_s(app->status_msg, 256, L"Command finished (exit %lu)", code);
    } else {
        SetWin32Status(app, L"Launch command", GetLastError());
    }
    InitTerminal(app);
    RefreshBothPanels(app);
}

void ExecuteSelectedFile(CommanderApp *app, Panel *active) {
    if (active->selected_idx < 0 || active->selected_idx >= active->item_count) return;
    FileItem *item = &active->items[active->selected_idx];
    if (item->is_dir) { SetStatus(app, L"Select an executable file to run"); return; }
    WCHAR path[MAX_PATH_LEN], cmd[MAX_CMD_LEN + 64];
    JoinPath(active->current_path, item->name, path, MAX_PATH_LEN);
    swprintf_s(cmd, MAX_CMD_LEN + 64, L"\"%ls\"", path);
    LaunchExternalCommand(app, cmd, active->current_path, true);
}

void ExecuteTypedCommand(CommanderApp *app, Panel *active) {
    if (app->cmd_len == 0) return;
    RecordCmdHistory(app, app->cmd_buf);
    WCHAR cmd[MAX_CMD_LEN + 64], self[MAX_PATH] = L"", xsh_path[MAX_PATH] = L"";
    bool use_xsh = false;
    if (GetModuleFileNameW(NULL, self, MAX_PATH)) {
        WCHAR *slash = wcsrchr(self, L'\\');
        if (slash) {
            *slash = L'\0';
            JoinPath(self, L"xsh.exe", xsh_path, MAX_PATH);
            if (GetFileAttributesW(xsh_path) != INVALID_FILE_ATTRIBUTES) use_xsh = true;
        }
    }
    if (use_xsh) swprintf_s(cmd, MAX_CMD_LEN + 64, L"\"%ls\" /D /Q /C \"%ls\"", xsh_path, app->cmd_buf);
    else swprintf_s(cmd, MAX_CMD_LEN + 64, L"cmd.exe /C \"%ls\"", app->cmd_buf);
    app->cmd_buf[0] = L'\0';
    app->cmd_len = 0;
    LaunchExternalCommand(app, cmd, active->current_path, true);
}

static void OpenInputPrompt(CommanderApp *app, InputAction action, const WCHAR *title,
                            const WCHAR *prompt, const WCHAR *initial) {
    app->input_action = action;
    wcsncpy_s(app->modal_title, 128, title, _TRUNCATE);
    wcsncpy_s(app->modal_prompt, MAX_PATH_LEN, prompt, _TRUNCATE);
    wcsncpy_s(app->modal_input, MAX_PATH_LEN, initial ? initial : L"", _TRUNCATE);
    app->modal_cursor = (int)wcslen(app->modal_input);
    app->modal = MODAL_INPUT;
}

static void OpenDrivePicker(CommanderApp *app) {
    DWORD mask = GetLogicalDrives();
    app->drive_count = 0;
    app->drive_sel = 0;
    Panel *active = app->panels[app->active_panel];
    for (int i = 0; i < 26; i++) {
        if (mask & (1u << i)) {
            swprintf_s(app->drives[app->drive_count], 8, L"%c:\\", L'A' + i);
            if (_wcsnicmp(active->current_path, app->drives[app->drive_count], 1) == 0) app->drive_sel = app->drive_count;
            app->drive_count++;
        }
    }
    app->modal = MODAL_DRIVE;
}

static void SwapPanels(CommanderApp *app) {
    Panel *tmp = app->panels[0];
    app->panels[0] = app->panels[1];
    app->panels[1] = tmp;
    app->active_panel = 1 - app->active_panel;
    SetStatus(app, L"Swapped panels");
}

static void EqualizePanels(CommanderApp *app) {
    Panel *active = app->panels[app->active_panel];
    Panel *other = app->panels[1 - app->active_panel];
    wcscpy_s(other->current_path, MAX_PATH_LEN, active->current_path);
    RefreshPanelKeepSelection(app, other, NULL);
    SetStatus(app, L"Equalized panels");
}

static void GoToHome(CommanderApp *app, Panel *p) {
    WCHAR home[MAX_PATH_LEN] = L"";
    if (GetEnvironmentVariableW(L"USERPROFILE", home, MAX_PATH_LEN) > 0 && home[0]) {
        wcscpy_s(p->current_path, MAX_PATH_LEN, home);
        RefreshPanelKeepSelection(app, p, NULL);
        SetStatus(app, L"Moved to home directory");
    }
}

static void ToggleConsoleOutput(CommanderApp *app) {
    RestoreTerminal(app);
    ConPrint(app, L"\n[CrossShell Commander - Console Output] Press any key to return...");
    FlushConsoleInputBuffer(app->h_stdin);
    INPUT_RECORD rec;
    DWORD n = 0;
    while (ReadConsoleInputW(app->h_stdin, &rec, 1, &n)) {
        if (rec.EventType == KEY_EVENT && rec.Event.KeyEvent.bKeyDown) break;
    }
    InitTerminal(app);
}

static void ToggleHiddenFiles(CommanderApp *app) {
    app->show_hidden = !app->show_hidden;
    SaveCommanderConfig(app);
    RefreshBothPanels(app);
    SetStatus(app, app->show_hidden ? L"Showing hidden/system files" : L"Hiding hidden/system files");
}

void TriggerFunctionKey(CommanderApp *app, int fn, bool shift) {
    Panel *active = app->panels[app->active_panel];
    Panel *other = app->panels[1 - app->active_panel];
    int tagged = CountTaggedItems(active);
    switch (fn) {
        case 1: app->modal = MODAL_HELP; break;
        case 2: app->user_sel = 0; app->modal = MODAL_USER_MENU; break;
        case 3: OpenViewerForSelected(app, active); break;
        case 4:
            if (shift) OpenInputPrompt(app, INPUT_NEW_FILE, L"New / Edit File", L"Filename:", L"");
            else OpenEditorForSelected(app, active);
            break;
        case 5:
            if (tagged > 0) {
                WCHAR prompt[64];
                swprintf_s(prompt, 64, L"Copy %d selected item(s) to:", tagged);
                OpenInputPrompt(app, INPUT_COPY, L"Copy Selected", prompt, other->current_path);
            } else if (active->selected_idx < active->item_count &&
                wcscmp(active->items[active->selected_idx].name, L"..") != 0) {
                WCHAR dest[MAX_PATH_LEN];
                JoinPath(other->current_path, active->items[active->selected_idx].name, dest, MAX_PATH_LEN);
                OpenInputPrompt(app, INPUT_COPY, L"Copy", L"Copy to:", dest);
            }
            break;
        case 6:
            if (tagged > 0) {
                WCHAR prompt[64];
                swprintf_s(prompt, 64, L"Move %d selected item(s) to:", tagged);
                OpenInputPrompt(app, INPUT_MOVE, L"Move Selected", prompt, other->current_path);
            } else if (active->selected_idx < active->item_count &&
                wcscmp(active->items[active->selected_idx].name, L"..") != 0) {
                WCHAR dest[MAX_PATH_LEN];
                JoinPath(other->current_path, active->items[active->selected_idx].name, dest, MAX_PATH_LEN);
                OpenInputPrompt(app, INPUT_MOVE, L"Rename / Move", L"Move/Rename to:", dest);
            }
            break;
        case 7: OpenInputPrompt(app, INPUT_MKDIR, L"Make Directory", L"Folder name:", L""); break;
        case 8:
            if (tagged > 0) {
                app->confirm_action = CONFIRM_DELETE;
                wcsncpy_s(app->modal_title, 128, L"Confirm Delete", _TRUNCATE);
                swprintf_s(app->modal_prompt, MAX_PATH_LEN, L"Delete %d selected item(s)?", tagged);
                app->modal = MODAL_CONFIRM;
            } else if (active->selected_idx < active->item_count &&
                wcscmp(active->items[active->selected_idx].name, L"..") != 0) {
                FileItem *item = &active->items[active->selected_idx];
                app->confirm_action = CONFIRM_DELETE;
                wcsncpy_s(app->modal_title, 128, L"Confirm Delete", _TRUNCATE);
                swprintf_s(app->modal_prompt, MAX_PATH_LEN, L"Delete %ls%ls?",
                           item->name, item->is_dir ? L" (folder)" : L"");
                app->modal = MODAL_CONFIRM;
            }
            break;
        case 9: app->menu_col = 0; app->menu_row = 0; app->modal = MODAL_MENU; break;
        case 10: app->running = false; break;
        default: break;
    }
}

static void ExecuteMenuSelection(CommanderApp *app, int col, int row) {
    app->modal = MODAL_NONE;
    if (col == 0 || col == 5) {
        Panel *target = app->panels[col == 0 ? 0 : 1];
        if (row == 0) {
            target->sort_mode = (target->sort_mode == SORT_NAME) ? SORT_EXT : SORT_NAME;
            RefreshPanel(app, target);
            SetStatus(app, target->sort_mode == SORT_NAME ? L"Sorted by Name" : L"Sorted by Extension");
        } else if (row == 1) {
            target->sort_mode = (target->sort_mode == SORT_SIZE) ? SORT_TIME : SORT_SIZE;
            RefreshPanel(app, target);
            SetStatus(app, target->sort_mode == SORT_SIZE ? L"Sorted by Size" : L"Sorted by Time");
        } else if (row == 2) {
            target->sort_desc = !target->sort_desc;
            RefreshPanel(app, target);
            SetStatus(app, target->sort_desc ? L"Sort: Descending" : L"Sort: Ascending");
        } else if (row == 3) {
            RefreshPanel(app, target);
        }
    } else if (col == 1) {
        if (row == 0) TriggerFunctionKey(app, 3, false);
        else if (row == 1) TriggerFunctionKey(app, 4, false);
        else if (row == 2) TriggerFunctionKey(app, 5, false);
        else if (row == 3) TriggerFunctionKey(app, 8, false);
    } else if (col == 2) {
        if (row == 0) { app->active_panel = 0; OpenDrivePicker(app); }
        else if (row == 1) { app->active_panel = 1; OpenDrivePicker(app); }
        else if (row == 2) RefreshBothPanels(app);
        else if (row == 3) GoToHome(app, app->panels[app->active_panel]);
    } else if (col == 3) {
        if (row == 0) OpenInputPrompt(app, INPUT_FIND_RECURSIVE, L"Find Files", L"File pattern (recursive):", L"*.*");
        else if (row == 1) TriggerFunctionKey(app, 6, false);
        else if (row == 2) EqualizePanels(app);
        else if (row == 3) TriggerFunctionKey(app, 2, false);
    } else if (col == 4) {
        if (row == 0) { app->theme_sel = (int)app->theme; app->modal = MODAL_THEME; }
        else if (row == 1) ToggleHiddenFiles(app);
        else if (row == 2) ToggleConsoleOutput(app);
        else if (row == 3) app->running = false;
    }
}

static void HandleInputModalKey(CommanderApp *app, WORD vk, WCHAR ch) {
    Panel *active = app->panels[app->active_panel];
    if (vk == VK_ESCAPE) { app->modal = MODAL_NONE; return; }
    if (vk == VK_BACK) {
        if (app->modal_cursor > 0) app->modal_input[--app->modal_cursor] = L'\0';
        return;
    }
    if (vk == VK_RETURN) {
        app->modal = MODAL_NONE;
        if (!app->modal_input[0]) return;
        if (app->input_action == INPUT_NEW_FILE) {
            WCHAR target[MAX_PATH_LEN];
            const WCHAR *base = wcsrchr(app->modal_input, L'\\');
            if (wcschr(app->modal_input, L'\\') || wcschr(app->modal_input, L':'))
                wcscpy_s(target, MAX_PATH_LEN, app->modal_input);
            else
                JoinPath(active->current_path, app->modal_input, target, MAX_PATH_LEN);
            OpenEditorForPath(app, target, base ? base + 1 : app->modal_input);
        } else if (app->input_action == INPUT_FIND_RECURSIVE) {
            app->find.count = 0;
            app->find.sel = 0;
            app->find.scroll = 0;
            FindFilesRecursiveWalk(&app->find, active->current_path, app->modal_input, 0);
            if (app->find.count == 0) SetStatus(app, L"No matching files found");
            else app->modal = MODAL_FIND_RESULTS;
        } else if (app->input_action == INPUT_SELECT_MASK || app->input_action == INPUT_DESELECT_MASK) {
            bool sel = (app->input_action == INPUT_SELECT_MASK);
            int n = ApplyWildcardSelection(active, app->modal_input, sel);
            swprintf_s(app->status_msg, 256, L"%ls %d item(s)", sel ? L"Selected" : L"Deselected", n);
        } else if (app->input_action == INPUT_RUN) {
            wcsncpy_s(app->cmd_buf, MAX_CMD_LEN, app->modal_input, _TRUNCATE);
            app->cmd_len = (int)wcslen(app->cmd_buf);
            ExecuteTypedCommand(app, active);
        } else if (app->input_action == INPUT_MKDIR) {
            WCHAR target[MAX_PATH_LEN];
            if (wcschr(app->modal_input, L'\\') || wcschr(app->modal_input, L':'))
                wcscpy_s(target, MAX_PATH_LEN, app->modal_input);
            else
                JoinPath(active->current_path, app->modal_input, target, MAX_PATH_LEN);
            if (CreateDirectoryW(target, NULL)) { SetStatus(app, L"Folder created"); RefreshBothPanels(app); }
            else SetWin32Status(app, L"Create folder", GetLastError());
        } else if (app->input_action == INPUT_COPY || app->input_action == INPUT_MOVE) {
            int tagged = CountTaggedItems(active);
            WCHAR base_dst[MAX_PATH_LEN];
            if (wcschr(app->modal_input, L'\\') || wcschr(app->modal_input, L':'))
                wcscpy_s(base_dst, MAX_PATH_LEN, app->modal_input);
            else
                JoinPath(active->current_path, app->modal_input, base_dst, MAX_PATH_LEN);

            if (tagged > 0) {
                int done = 0;
                for (int i = 0; i < active->item_count; i++) {
                    FileItem *item = &active->items[i];
                    if (!item->tagged || wcscmp(item->name, L"..") == 0) continue;
                    WCHAR src[MAX_PATH_LEN], dst[MAX_PATH_LEN];
                    JoinPath(active->current_path, item->name, src, MAX_PATH_LEN);
                    JoinPath(base_dst, item->name, dst, MAX_PATH_LEN);
                    bool ok = (app->input_action == INPUT_COPY)
                        ? (item->is_dir ? CopyDirectoryRecursive(src, dst) : (CopyFileW(src, dst, FALSE) != FALSE))
                        : (MoveFileExW(src, dst, MOVEFILE_COPY_ALLOWED) != FALSE);
                    if (!ok) { SetWin32Status(app, app->input_action == INPUT_COPY ? L"Copy" : L"Move", GetLastError()); RefreshBothPanels(app); return; }
                    done++;
                }
                swprintf_s(app->status_msg, 256, L"%ls %d item(s)",
                           app->input_action == INPUT_COPY ? L"Copied" : L"Moved", done);
                RefreshBothPanels(app);
                return;
            }

            if (active->selected_idx >= active->item_count) return;
            FileItem *item = &active->items[active->selected_idx];
            WCHAR src[MAX_PATH_LEN], dst[MAX_PATH_LEN];
            JoinPath(active->current_path, item->name, src, MAX_PATH_LEN);
            wcscpy_s(dst, MAX_PATH_LEN, base_dst);
            DWORD dst_attrs = GetFileAttributesW(dst);
            if (dst_attrs != INVALID_FILE_ATTRIBUTES && (dst_attrs & FILE_ATTRIBUTE_DIRECTORY)) {
                WCHAR combined[MAX_PATH_LEN];
                JoinPath(dst, item->name, combined, MAX_PATH_LEN);
                wcscpy_s(dst, MAX_PATH_LEN, combined);
            }
            if (app->input_action == INPUT_COPY) {
                bool ok = item->is_dir ? CopyDirectoryRecursive(src, dst) : (CopyFileW(src, dst, FALSE) != FALSE);
                if (ok) { SetStatus(app, L"Copy complete"); RefreshBothPanels(app); }
                else SetWin32Status(app, L"Copy", GetLastError());
            } else {
                if (MoveFileExW(src, dst, MOVEFILE_COPY_ALLOWED)) { SetStatus(app, L"Move/Rename complete"); RefreshBothPanels(app); }
                else SetWin32Status(app, L"Move/Rename", GetLastError());
            }
        }
        return;
    }
    if (ch >= 32 && app->modal_cursor < MAX_PATH_LEN - 1) {
        app->modal_input[app->modal_cursor++] = ch;
        app->modal_input[app->modal_cursor] = L'\0';
    }
}

static void HandleConfirmModalKey(CommanderApp *app, WORD vk, WCHAR ch) {
    Panel *active = app->panels[app->active_panel];
    if (vk == VK_ESCAPE || ch == L'n' || ch == L'N') { app->modal = MODAL_NONE; SetStatus(app, L"Cancelled"); return; }
    if (vk == VK_RETURN || ch == L'y' || ch == L'Y') {
        app->modal = MODAL_NONE;
        if (app->confirm_action == CONFIRM_DELETE) {
            int tagged = CountTaggedItems(active);
            if (tagged > 0) {
                int done = 0;
                for (int i = 0; i < active->item_count; i++) {
                    FileItem *item = &active->items[i];
                    if (!item->tagged || wcscmp(item->name, L"..") == 0) continue;
                    WCHAR target[MAX_PATH_LEN];
                    JoinPath(active->current_path, item->name, target, MAX_PATH_LEN);
                    bool ok = item->is_dir ? RemoveDirectoryRecursive(target) : (DeleteFileW(target) != FALSE);
                    if (!ok) { SetWin32Status(app, L"Delete", GetLastError()); RefreshBothPanels(app); return; }
                    done++;
                }
                swprintf_s(app->status_msg, 256, L"Deleted %d item(s)", done);
                RefreshBothPanels(app);
                return;
            }
            if (active->selected_idx < active->item_count) {
                FileItem *item = &active->items[active->selected_idx];
                if (wcscmp(item->name, L"..") != 0) {
                    WCHAR target[MAX_PATH_LEN];
                    JoinPath(active->current_path, item->name, target, MAX_PATH_LEN);
                    bool ok = item->is_dir ? RemoveDirectoryRecursive(target) : (DeleteFileW(target) != FALSE);
                    if (ok) { SetStatus(app, L"Deleted"); RefreshBothPanels(app); }
                    else SetWin32Status(app, L"Delete", GetLastError());
                }
            }
        }
    }
}

static void HandleMouseEvent(CommanderApp *app, const MOUSE_EVENT_RECORD *me) {
    int cols = 80, lines = 25;
    GetTerminalSize(app, &cols, &lines);
    if (me->dwEventFlags == MOUSE_WHEELED) {
        short delta_raw = (short)HIWORD(me->dwButtonState);
        int step = (delta_raw > 0) ? -3 : 3;
        if (app->modal == MODAL_VIEW) ViewScrollLines(app, step);
        else if (app->modal == MODAL_EDIT) EditScrollLines(app, step);
        else if (app->modal == MODAL_FIND_RESULTS) {
            int fview_h = lines - 10;
            if (fview_h < 1) fview_h = 1;
            app->find.sel += (delta_raw > 0) ? -1 : 1;
            if (app->find.sel < 0) app->find.sel = 0;
            if (app->find.count > 0 && app->find.sel >= app->find.count) app->find.sel = app->find.count - 1;
            if (app->find.sel < app->find.scroll) app->find.scroll = app->find.sel;
            else if (app->find.sel >= app->find.scroll + fview_h) app->find.scroll = app->find.sel - fview_h + 1;
        } else if (app->modal == MODAL_NONE) {
            Panel *active = app->panels[app->active_panel];
            active->selected_idx += step;
            EnsureSelectionVisible(app, active);
        }
        return;
    }

    int x = me->dwMousePosition.X + 1, y = me->dwMousePosition.Y + 1;
    if (app->modal == MODAL_EDIT) { EditMouseClick(app, x, y, cols, lines); return; }
    if (app->modal == MODAL_MENU) {
        if (me->dwEventFlags == 0 && (me->dwButtonState & FROM_LEFT_1ST_BUTTON_PRESSED)) {
            int col_x[6] = { 2, 8, 14, 20, 30, 39 };
            int x0 = col_x[app->menu_col];
            if (y >= 3 && y <= 6 && x >= x0 && x < x0 + 24) {
                ExecuteMenuSelection(app, app->menu_col, y - 3);
                return;
            }
            app->modal = MODAL_NONE;
        }
        return;
    }
    if (app->modal != MODAL_NONE) {
        if (me->dwEventFlags == 0 && (me->dwButtonState & FROM_LEFT_1ST_BUTTON_PRESSED)) app->modal = MODAL_NONE;
        return;
    }
    if (me->dwEventFlags == 0 && (me->dwButtonState & FROM_LEFT_1ST_BUTTON_PRESSED)) {
        if (y == 1) {
            if (x >= 2 && x <= 7) app->menu_col = 0;
            else if (x >= 8 && x <= 13) app->menu_col = 1;
            else if (x >= 14 && x <= 19) app->menu_col = 2;
            else if (x >= 20 && x <= 29) app->menu_col = 3;
            else if (x >= 30 && x <= 38) app->menu_col = 4;
            else if (x >= 39 && x <= 46) app->menu_col = 5;
            else return;
            app->menu_row = 0;
            app->modal = MODAL_MENU;
            return;
        }
        if (y == lines) {
            int slot_w = cols / 10;
            if (slot_w < 8) slot_w = 8;
            int fn = (x - 1) / slot_w + 1;
            if (fn >= 1 && fn <= 10) TriggerFunctionKey(app, fn, false);
            return;
        }
        int panel_w = cols / 2, list_h = GetPanelListHeight(app);
        if (y >= 4 && y < 4 + list_h) {
            app->active_panel = (x <= panel_w) ? 0 : 1;
            Panel *p = app->panels[app->active_panel];
            int idx = p->scroll_offset + (y - 4);
            if (idx >= 0 && idx < p->item_count) p->selected_idx = idx;
        }
    } else if (me->dwEventFlags == DOUBLE_CLICK) {
        Panel *active = app->panels[app->active_panel];
        if (active->selected_idx < active->item_count) {
            if (active->items[active->selected_idx].is_dir) EnterDirectory(app, active);
            else if (IsExecutableName(active->items[active->selected_idx].name)) ExecuteSelectedFile(app, active);
            else OpenViewerForSelected(app, active);
        }
    }
}

bool HandleInput(CommanderApp *app) {
    INPUT_RECORD ir[128];
    DWORD num_read = 0;
    if (!ReadConsoleInputW(app->h_stdin, ir, 128, &num_read)) return false;

    bool redraw = false;
    for (DWORD i = 0; i < num_read; i++) {
        if (ir[i].EventType == WINDOW_BUFFER_SIZE_EVENT) {
            EnsureSelectionVisible(app, app->panels[0]);
            EnsureSelectionVisible(app, app->panels[1]);
            redraw = true;
            continue;
        }
        if (ir[i].EventType == MOUSE_EVENT) {
            const MOUSE_EVENT_RECORD *me = &ir[i].Event.MouseEvent;
            if (me->dwEventFlags == 0 || me->dwEventFlags == DOUBLE_CLICK ||
                me->dwEventFlags == MOUSE_WHEELED) {
                HandleMouseEvent(app, me);
                redraw = true;
            }
            continue;
        }
        if (ir[i].EventType != KEY_EVENT || !ir[i].Event.KeyEvent.bKeyDown) continue;
        redraw = true;

        WORD vk = ir[i].Event.KeyEvent.wVirtualKeyCode;
        WCHAR ch = ir[i].Event.KeyEvent.uChar.UnicodeChar;
        DWORD ctrl_state = ir[i].Event.KeyEvent.dwControlKeyState;
        Panel *active = app->panels[app->active_panel];
        int list_h = GetPanelListHeight(app);

        if (app->modal == MODAL_HELP) { if (vk == VK_ESCAPE || vk == VK_F1) app->modal = MODAL_NONE; continue; }
        if (app->modal == MODAL_INPUT) { HandleInputModalKey(app, vk, ch); continue; }
        if (app->modal == MODAL_CONFIRM) { HandleConfirmModalKey(app, vk, ch); continue; }
        if (app->modal == MODAL_VIEW) { HandleViewKey(app, vk, ch); continue; }
        if (app->modal == MODAL_EDIT) { HandleEditKey(app, vk, ch, ctrl_state); continue; }
        if (app->modal == MODAL_FIND_RESULTS) {
            int cols = 80, lines = 25;
            GetTerminalSize(app, &cols, &lines);
            int fview_h = lines - 10;
            if (fview_h < 1) fview_h = 1;
            if (vk == VK_ESCAPE) app->modal = MODAL_NONE;
            else if (vk == VK_UP && app->find.sel > 0) {
                app->find.sel--;
                if (app->find.sel < app->find.scroll) app->find.scroll = app->find.sel;
            } else if (vk == VK_DOWN && app->find.sel + 1 < app->find.count) {
                app->find.sel++;
                if (app->find.sel >= app->find.scroll + fview_h) app->find.scroll = app->find.sel - fview_h + 1;
            } else if (vk == VK_RETURN && app->find.sel < app->find.count) {
                wcscpy_s(active->current_path, MAX_PATH_LEN, app->find.results[app->find.sel].dir);
                RefreshPanelKeepSelection(app, active, app->find.results[app->find.sel].name);
                app->modal = MODAL_NONE;
            }
            continue;
        }
        if (app->modal == MODAL_QUICK_SEARCH) {
            if (vk == VK_ESCAPE || vk == VK_RETURN) { app->modal = MODAL_NONE; continue; }
            if (vk == VK_BACK) {
                if (app->quick_len > 0) app->quick_buf[--app->quick_len] = L'\0';
            } else if (ch >= 32 && app->quick_len < 127) {
                app->quick_buf[app->quick_len++] = ch;
                app->quick_buf[app->quick_len] = L'\0';
            }
            if (app->quick_len > 0) {
                for (int k = 0; k < active->item_count; k++) {
                    if (_wcsnicmp(active->items[k].name, app->quick_buf, (size_t)app->quick_len) == 0) {
                        active->selected_idx = k;
                        EnsureSelectionVisible(app, active);
                        break;
                    }
                }
            }
            continue;
        }
        if (app->modal == MODAL_MENU) {
            if (vk == VK_ESCAPE || vk == VK_F9) app->modal = MODAL_NONE;
            else if (vk == VK_LEFT) app->menu_col = (app->menu_col + 5) % 6;
            else if (vk == VK_RIGHT) app->menu_col = (app->menu_col + 1) % 6;
            else if (vk == VK_UP) app->menu_row = (app->menu_row + 3) % 4;
            else if (vk == VK_DOWN) app->menu_row = (app->menu_row + 1) % 4;
            else if (vk == VK_RETURN) ExecuteMenuSelection(app, app->menu_col, app->menu_row);
            continue;
        }
        if (app->modal == MODAL_THEME) {
            if (vk == VK_ESCAPE) app->modal = MODAL_NONE;
            else if (vk == VK_UP && app->theme_sel > 0) app->theme_sel--;
            else if (vk == VK_DOWN && app->theme_sel + 1 < THEME_COUNT) app->theme_sel++;
            else if (vk == VK_RETURN) {
                app->theme = (ThemeId)app->theme_sel;
                SaveCommanderConfig(app);
                app->modal = MODAL_NONE;
                WCHAR msg[64];
                swprintf_s(msg, 64, L"Theme: %ls", GetThemeName(app->theme));
                SetStatus(app, msg);
            }
            continue;
        }
        if (app->modal == MODAL_DRIVE) {
            if (vk == VK_ESCAPE) app->modal = MODAL_NONE;
            else if (vk == VK_UP && app->drive_sel > 0) app->drive_sel--;
            else if (vk == VK_DOWN && app->drive_sel + 1 < app->drive_count) app->drive_sel++;
            else if (vk == VK_RETURN && app->drive_sel < app->drive_count) {
                wcscpy_s(active->current_path, MAX_PATH_LEN, app->drives[app->drive_sel]);
                app->modal = MODAL_NONE;
                RefreshPanelKeepSelection(app, active, NULL);
                SetStatus(app, L"Changed drive");
            }
            continue;
        }
        if (app->modal == MODAL_USER_MENU) {
            if (vk == VK_ESCAPE || vk == VK_F2) app->modal = MODAL_NONE;
            else if (vk == VK_UP && app->user_sel > 0) app->user_sel--;
            else if (vk == VK_DOWN && app->user_sel < 6) app->user_sel++;
            else if (ch >= L'1' && ch <= L'7') { app->user_sel = ch - L'1'; vk = VK_RETURN; }
            if (vk == VK_RETURN) {
                app->modal = MODAL_NONE;
                if (app->user_sel == 0) ExecuteSelectedFile(app, active);
                else if (app->user_sel == 1) OpenInputPrompt(app, INPUT_RUN, L"Run Command", L"Executable / command (in PATH):", L"");
                else if (app->user_sel == 2) SwapPanels(app);
                else if (app->user_sel == 3) EqualizePanels(app);
                else if (app->user_sel == 4) GoToHome(app, active);
                else if (app->user_sel == 5) OpenDrivePicker(app);
                else if (app->user_sel == 6) RefreshBothPanels(app);
            }
            continue;
        }

        bool ctrl = (ctrl_state & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
        bool alt = (ctrl_state & (LEFT_ALT_PRESSED | RIGHT_ALT_PRESSED)) != 0;
        bool shift = (ctrl_state & SHIFT_PRESSED) != 0;
        if (alt && vk == VK_F7) {
            OpenInputPrompt(app, INPUT_FIND_RECURSIVE, L"Find Files", L"File pattern (recursive):", L"*.*");
            continue;
        }
        if (alt && (vk == 'T' || ch == L't' || ch == L'T')) {
            app->theme_sel = (int)app->theme;
            app->modal = MODAL_THEME;
            continue;
        }
        if (alt && vk == VK_F8) {
            if (app->cmd_hist_count > 0) {
                if (app->cmd_hist_pos > 0) app->cmd_hist_pos--;
                else app->cmd_hist_pos = app->cmd_hist_count - 1;
                wcscpy_s(app->cmd_buf, MAX_CMD_LEN, app->cmd_history[app->cmd_hist_pos]);
                app->cmd_len = (int)wcslen(app->cmd_buf);
            }
            continue;
        }
        if (ctrl && (vk == 'O' || ch == 15)) { ToggleConsoleOutput(app); continue; }
        if (ctrl && (vk == 'H' || ch == 8)) { ToggleHiddenFiles(app); continue; }
        if (ctrl && (vk == 'L' || ch == 12)) { app->info_panel = !app->info_panel; continue; }
        if (ctrl && (vk == 'E' || ch == 5)) {
            if (app->cmd_hist_count > 0) {
                if (app->cmd_hist_pos > 0) app->cmd_hist_pos--;
                else app->cmd_hist_pos = app->cmd_hist_count - 1;
                wcscpy_s(app->cmd_buf, MAX_CMD_LEN, app->cmd_history[app->cmd_hist_pos]);
                app->cmd_len = (int)wcslen(app->cmd_buf);
            }
            continue;
        }

        switch (vk) {
            case VK_SPACE:
                if (app->cmd_len == 0 && active->selected_idx < active->item_count) {
                    FileItem *item = &active->items[active->selected_idx];
                    if (wcscmp(item->name, L"..") != 0) {
                        if (item->is_dir) {
                            WCHAR sub[MAX_PATH_LEN];
                            JoinPath(active->current_path, item->name, sub, MAX_PATH_LEN);
                            item->size = CalculateDirSize(sub);
                            item->size_known = true;
                        }
                        item->tagged = !item->tagged;
                    }
                } else if (app->cmd_len < MAX_CMD_LEN - 1) {
                    app->cmd_buf[app->cmd_len++] = L' ';
                    app->cmd_buf[app->cmd_len] = L'\0';
                }
                break;
            case VK_TAB:
                if (app->cmd_len > 0) CompleteCmdToken(app, active);
                else app->active_panel = 1 - app->active_panel;
                break;
            case VK_INSERT:
                if (active->selected_idx < active->item_count &&
                    wcscmp(active->items[active->selected_idx].name, L"..") != 0) {
                    active->items[active->selected_idx].tagged = !active->items[active->selected_idx].tagged;
                    if (active->selected_idx + 1 < active->item_count) {
                        active->selected_idx++;
                        EnsureSelectionVisible(app, active);
                    }
                }
                break;
            case VK_UP: if (active->selected_idx > 0) { active->selected_idx--; EnsureSelectionVisible(app, active); } break;
            case VK_DOWN: if (active->selected_idx + 1 < active->item_count) { active->selected_idx++; EnsureSelectionVisible(app, active); } break;
            case VK_PRIOR: active->selected_idx -= list_h; EnsureSelectionVisible(app, active); break;
            case VK_NEXT: active->selected_idx += list_h; EnsureSelectionVisible(app, active); break;
            case VK_HOME: active->selected_idx = 0; EnsureSelectionVisible(app, active); break;
            case VK_END: active->selected_idx = active->item_count > 0 ? active->item_count - 1 : 0; EnsureSelectionVisible(app, active); break;
            case VK_RETURN:
                if (ctrl && active->selected_idx < active->item_count &&
                    wcscmp(active->items[active->selected_idx].name, L"..") != 0) {
                    const WCHAR *nm = active->items[active->selected_idx].name;
                    bool has_space = wcschr(nm, L' ') != NULL;
                    size_t need = wcslen(nm) + (has_space ? 3 : 1);
                    if (app->cmd_len + (int)need < MAX_CMD_LEN - 1) {
                        swprintf_s(app->cmd_buf + app->cmd_len, (size_t)(MAX_CMD_LEN - app->cmd_len),
                                   has_space ? L"\"%ls\" " : L"%ls ", nm);
                        app->cmd_len = (int)wcslen(app->cmd_buf);
                    }
                } else if (app->cmd_len > 0) {
                    ExecuteTypedCommand(app, active);
                } else if (active->selected_idx < active->item_count) {
                    if (active->items[active->selected_idx].is_dir) EnterDirectory(app, active);
                    else if (IsExecutableName(active->items[active->selected_idx].name)) ExecuteSelectedFile(app, active);
                }
                break;
            case VK_BACK: if (app->cmd_len > 0) app->cmd_buf[--app->cmd_len] = L'\0'; break;
            case VK_F1: TriggerFunctionKey(app, 1, shift); break;
            case VK_F2: TriggerFunctionKey(app, 2, shift); break;
            case VK_F3: TriggerFunctionKey(app, 3, shift); break;
            case VK_F4: TriggerFunctionKey(app, 4, shift); break;
            case VK_F5: TriggerFunctionKey(app, 5, shift); break;
            case VK_F6: TriggerFunctionKey(app, 6, shift); break;
            case VK_F7: TriggerFunctionKey(app, 7, shift); break;
            case VK_F8: TriggerFunctionKey(app, 8, shift); break;
            case VK_F9: TriggerFunctionKey(app, 9, shift); break;
            case VK_F10: TriggerFunctionKey(app, 10, shift); break;
            default:
                if ((ch == L'q' || ch == L'Q') && app->cmd_len == 0) app->running = false;
                else if (ch == L'+' && app->cmd_len == 0) OpenInputPrompt(app, INPUT_SELECT_MASK, L"Select Files", L"Select wildcard mask:", L"*.*");
                else if (ch == L'-' && app->cmd_len == 0) OpenInputPrompt(app, INPUT_DESELECT_MASK, L"Deselect Files", L"Deselect wildcard mask:", L"*.*");
                else if (ch == L'/' && app->cmd_len == 0) { app->quick_buf[0] = L'\0'; app->quick_len = 0; app->modal = MODAL_QUICK_SEARCH; }
                else if (ch >= 32 && app->cmd_len < MAX_CMD_LEN - 1) {
                    app->cmd_buf[app->cmd_len++] = ch;
                    app->cmd_buf[app->cmd_len] = L'\0';
                }
                break;
        }
    }
    return redraw;
}

bool UiSelfTest(void) {
    CommanderApp app = {0};
    app.panels[0] = &app.panel_storage[0];
    app.panels[1] = &app.panel_storage[1];
    wcscpy_s(app.panels[0]->current_path, MAX_PATH_LEN, L"C:\\alpha");
    wcscpy_s(app.panels[1]->current_path, MAX_PATH_LEN, L"C:\\beta");

    RecordCmdHistory(&app, L"echo one");
    RecordCmdHistory(&app, L"echo two");
    if (app.cmd_hist_count != 2 || wcscmp(app.cmd_history[1], L"echo two") != 0) return false;

    Panel *p = app.panels[0];
    if (!PanelEnsureCap(p, 2)) return false;
    ZeroMemory(&p->items[0], sizeof(FileItem));
    wcscpy_s(p->items[0].name, MAX_PATH, L"report final.txt");
    p->item_count = 1;

    wcscpy_s(app.cmd_buf, MAX_CMD_LEN, L"cat rep");
    app.cmd_len = 7;
    CompleteCmdToken(&app, p);
    if (wcscmp(app.cmd_buf, L"cat \"report final.txt\"") != 0) { PanelFree(p); return false; }

    SwapPanels(&app);
    bool ok = (app.active_panel == 1 && wcscmp(app.panels[1]->current_path, L"C:\\alpha") == 0);
    app.theme = THEME_AMBER;
    ok = ok && (wcscmp(GetTheme(&app)->name, L"Amber CRT") == 0);
    PanelFree(&app.panel_storage[0]);
    PanelFree(&app.panel_storage[1]);
    return ok;
}
