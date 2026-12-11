#include "commander.h"

static const CommanderTheme g_themes[THEME_COUNT] = {
    {
        /* THEME_BLUE (Default: Classic Norton Commander) */
        L"Classic Blue",
        L"\x1b[44;37m", L"\x1b[44;97m", L"\x1b[44;33m",
        L"\x1b[46;30m", L"\x1b[47;30m",
        L"\x1b[44;93m", L"\x1b[46;93m", L"\x1b[44;36m",
        L"\x1b[47;30m", L"\x1b[46;30m",
        L"\x1b[47;30m", L"\x1b[46;30m", L"\x1b[44;97m",
        L"\x1b[47;30m", L"\x1b[46;30m",
        L"\x1b[46;30m", L"\x1b[44;97m", L"\x1b[46;30m"
    },
    {
        /* THEME_MIDNIGHT (Dark Midnight) */
        L"Dark Midnight",
        L"\x1b[48;5;234;38;5;252m", L"\x1b[48;5;234;97m", L"\x1b[48;5;234;38;5;75m",
        L"\x1b[48;5;24;97m", L"\x1b[48;5;238;38;5;252m",
        L"\x1b[48;5;234;38;5;220m", L"\x1b[48;5;24;38;5;220m", L"\x1b[48;5;234;38;5;110m",
        L"\x1b[48;5;236;38;5;254m", L"\x1b[48;5;24;97m",
        L"\x1b[48;5;236;38;5;254m", L"\x1b[48;5;24;97m", L"\x1b[48;5;234;97m",
        L"\x1b[48;5;238;97m", L"\x1b[48;5;24;97m",
        L"\x1b[48;5;24;97m", L"\x1b[48;5;234;38;5;252m", L"\x1b[48;5;24;97m"
    },
    {
        /* THEME_MONO (Monochrome High-Contrast) */
        L"Monochrome",
        L"\x1b[40;37m", L"\x1b[40;97m", L"\x1b[40;97m",
        L"\x1b[47;30m", L"\x1b[48;5;240;97m",
        L"\x1b[40;97m", L"\x1b[47;30m", L"\x1b[40;37m",
        L"\x1b[47;30m", L"\x1b[40;97m",
        L"\x1b[47;30m", L"\x1b[40;97m", L"\x1b[40;97m",
        L"\x1b[47;30m", L"\x1b[40;37m",
        L"\x1b[47;30m", L"\x1b[40;37m", L"\x1b[47;30m"
    },
    {
        /* THEME_AMBER (Amber CRT) */
        L"Amber CRT",
        L"\x1b[40;38;5;214m", L"\x1b[40;38;5;220m", L"\x1b[40;38;5;220m",
        L"\x1b[48;5;214;30m", L"\x1b[48;5;94;38;5;220m",
        L"\x1b[40;38;5;226m", L"\x1b[48;5;220;30m", L"\x1b[40;38;5;178m",
        L"\x1b[48;5;214;30m", L"\x1b[40;38;5;220m",
        L"\x1b[40;38;5;214m", L"\x1b[48;5;214;30m", L"\x1b[40;38;5;220m",
        L"\x1b[48;5;94;38;5;220m", L"\x1b[48;5;214;30m",
        L"\x1b[48;5;214;30m", L"\x1b[40;38;5;214m", L"\x1b[48;5;214;30m"
    },
    {
        /* THEME_GREEN (Green CRT) */
        L"Green CRT",
        L"\x1b[40;38;5;40m", L"\x1b[40;38;5;82m", L"\x1b[40;38;5;82m",
        L"\x1b[48;5;40;30m", L"\x1b[48;5;22;38;5;82m",
        L"\x1b[40;38;5;118m", L"\x1b[48;5;82;30m", L"\x1b[40;38;5;34m",
        L"\x1b[48;5;40;30m", L"\x1b[40;38;5;82m",
        L"\x1b[40;38;5;40m", L"\x1b[48;5;40;30m", L"\x1b[40;38;5;82m",
        L"\x1b[48;5;22;38;5;82m", L"\x1b[48;5;40;30m",
        L"\x1b[48;5;40;30m", L"\x1b[40;38;5;40m", L"\x1b[48;5;40;30m"
    }
};

const CommanderTheme *GetTheme(const CommanderApp *app) {
    int idx = (app && app->theme >= 0 && app->theme < THEME_COUNT) ? (int)app->theme : 0;
    return &g_themes[idx];
}

const WCHAR *GetThemeName(ThemeId id) {
    int idx = (id >= 0 && id < THEME_COUNT) ? (int)id : 0;
    return g_themes[idx].name;
}

static bool FrameEnsureCap(TermState *t, int needed) {
    if (needed <= t->frame_cap) return true;
    int next = t->frame_cap ? t->frame_cap * 2 : 65536;
    while (next < needed) next *= 2;
    WCHAR *grown = realloc(t->frame_buf, (size_t)next * sizeof(WCHAR));
    if (!grown) return false;
    t->frame_buf = grown;
    t->frame_cap = next;
    return true;
}

static void FlushConsoleText(CommanderApp *app, const WCHAR *text, int len) {
    if (len <= 0) return;
    HANDLE out = (app && app->h_stdout != NULL && app->h_stdout != INVALID_HANDLE_VALUE)
        ? app->h_stdout : GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    DWORD written = 0;
    if (GetConsoleMode(out, &mode)) {
        WriteConsoleW(out, text, (DWORD)len, &written, NULL);
    } else {
        int needed = WideCharToMultiByte(CP_UTF8, 0, text, len, NULL, 0, NULL, NULL);
        if (needed > 0) {
            char *utf8 = malloc((size_t)needed);
            if (utf8) {
                WideCharToMultiByte(CP_UTF8, 0, text, len, utf8, needed, NULL, NULL);
                WriteFile(out, utf8, (DWORD)needed, &written, NULL);
                free(utf8);
            }
        }
    }
}

void TermFreeAll(CommanderApp *app) {
    if (!app) return;
    free(app->term.frame_buf);
    app->term.frame_buf = NULL;
    app->term.frame_len = 0;
    app->term.frame_cap = 0;
    app->term.frame_buffering = false;
}

void BeginFrame(CommanderApp *app) {
    TermState *t = &app->term;
    t->frame_len = 0;
    t->frame_buffering = true;
    const WCHAR sync_start[] = L"\x1b[?2026h";
    int start_len = (int)(sizeof(sync_start) / sizeof(WCHAR)) - 1;
    if (FrameEnsureCap(t, start_len + 1)) {
        memcpy(t->frame_buf, sync_start, (size_t)start_len * sizeof(WCHAR));
        t->frame_len = start_len;
    }
}

void EndFrame(CommanderApp *app) {
    TermState *t = &app->term;
    const WCHAR sync_end[] = L"\x1b[?2026l";
    int end_len = (int)(sizeof(sync_end) / sizeof(WCHAR)) - 1;
    if (FrameEnsureCap(t, t->frame_len + end_len + 1)) {
        memcpy(t->frame_buf + t->frame_len, sync_end, (size_t)end_len * sizeof(WCHAR));
        t->frame_len += end_len;
    }
    t->frame_buffering = false;
    FlushConsoleText(app, t->frame_buf, t->frame_len);
    t->frame_len = 0;
}

void ConPrint(CommanderApp *app, const WCHAR *fmt, ...) {
    WCHAR buf[4096];
    va_list args;
    va_start(args, fmt);
    int len = _vsnwprintf_s(buf, 4096, _TRUNCATE, fmt, args);
    va_end(args);
    if (len <= 0) {
        if (len == -1) len = (int)wcslen(buf);
        else return;
    }
    if (app && app->term.frame_buffering &&
        FrameEnsureCap(&app->term, app->term.frame_len + len + 1)) {
        memcpy(app->term.frame_buf + app->term.frame_len, buf, (size_t)len * sizeof(WCHAR));
        app->term.frame_len += len;
        return;
    }
    FlushConsoleText(app, buf, len);
}

void SetStatus(CommanderApp *app, const WCHAR *msg) {
    if (!app) return;
    wcsncpy_s(app->status_msg, 256, msg ? msg : L"", _TRUNCATE);
}

void SetWin32Status(CommanderApp *app, const WCHAR *op, DWORD err) {
    if (!app) return;
    WCHAR errBuf[192] = L"";
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                   NULL, err, 0, errBuf, 192, NULL);
    for (WCHAR *p = errBuf; *p; p++) {
        if (*p == L'\r' || *p == L'\n') { *p = L'\0'; break; }
    }
    swprintf_s(app->status_msg, 256, L"%ls failed (%lu): %ls",
               op, err, errBuf[0] ? errBuf : L"Unknown error");
}

void GetTerminalSize(const CommanderApp *app, int *cols, int *lines) {
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    HANDLE out = (app && app->h_stdout != NULL && app->h_stdout != INVALID_HANDLE_VALUE)
        ? app->h_stdout : GetStdHandle(STD_OUTPUT_HANDLE);
    if (GetConsoleScreenBufferInfo(out, &csbi)) {
        *cols = csbi.srWindow.Right - csbi.srWindow.Left + 1;
        *lines = csbi.srWindow.Bottom - csbi.srWindow.Top + 1;
    } else {
        *cols = 80; *lines = 25;
    }
    if (*cols < 80) *cols = 80;
    if (*lines < 25) *lines = 25;
}

int GetPanelListHeight(const CommanderApp *app) {
    int cols = 80, lines = 25;
    GetTerminalSize(app, &cols, &lines);
    int list_h = (lines - 5) - 4;
    return list_h > 1 ? list_h : 1;
}

void InitTerminal(CommanderApp *app) {
    app->h_stdout = GetStdHandle(STD_OUTPUT_HANDLE);
    app->h_stdin = GetStdHandle(STD_INPUT_HANDLE);
    GetConsoleMode(app->h_stdout, &app->term.orig_out_mode);
    GetConsoleMode(app->h_stdin, &app->term.orig_in_mode);
    app->term.orig_out_cp = GetConsoleOutputCP();
    SetConsoleMode(app->h_stdout, app->term.orig_out_mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING | DISABLE_NEWLINE_AUTO_RETURN);
    SetConsoleMode(app->h_stdin, ENABLE_EXTENDED_FLAGS | ENABLE_WINDOW_INPUT | ENABLE_MOUSE_INPUT);
    SetConsoleOutputCP(CP_UTF8);
    ConPrint(app, L"\x1b[?25l");
}

void RestoreTerminal(CommanderApp *app) {
    ConPrint(app, L"\x1b[?25h\x1b[0m\x1b[2J\x1b[H");
    SetConsoleMode(app->h_stdout, app->term.orig_out_mode);
    SetConsoleMode(app->h_stdin, app->term.orig_in_mode);
    if (app->term.orig_out_cp != 0) SetConsoleOutputCP(app->term.orig_out_cp);
}
