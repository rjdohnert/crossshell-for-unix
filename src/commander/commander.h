#ifndef COMMANDER_H
#define COMMANDER_H

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <wchar.h>

#pragma comment(lib, "User32.lib")

#define MAX_PATH_LEN 1024
#define MAX_CMD_LEN 1024
#define MAX_CMD_HISTORY 32
#define MAX_UNDO_STEPS 32
#define VIEW_CHUNK_BYTES (1024 * 1024)
#define MAX_FIND_RESULTS 512

typedef enum {
    SORT_NAME = 0,
    SORT_EXT,
    SORT_SIZE,
    SORT_TIME
} SortMode;

typedef struct {
    WCHAR name[MAX_PATH];
    ULONGLONG size;
    FILETIME write_time;
    DWORD attrs;
    bool is_dir;
    bool is_reparse;
    bool tagged;
    bool size_known;
} FileItem;

typedef struct {
    WCHAR current_path[MAX_PATH_LEN];
    FileItem *items;
    int item_count;
    int item_cap;
    int selected_idx;
    int scroll_offset;
    SortMode sort_mode;
    bool sort_desc;
} Panel;

typedef enum {
    MODAL_NONE = 0,
    MODAL_HELP,
    MODAL_VIEW,
    MODAL_EDIT,
    MODAL_INPUT,
    MODAL_CONFIRM,
    MODAL_MENU,
    MODAL_DRIVE,
    MODAL_USER_MENU,
    MODAL_QUICK_SEARCH,
    MODAL_FIND_RESULTS,
    MODAL_THEME
} ModalMode;

typedef enum {
    THEME_BLUE = 0,
    THEME_MIDNIGHT,
    THEME_MONO,
    THEME_AMBER,
    THEME_GREEN,
    THEME_COUNT
} ThemeId;

typedef struct {
    const WCHAR *name;
    const WCHAR *panel;
    const WCHAR *panel_active_hdr;
    const WCHAR *panel_col_hdr;
    const WCHAR *panel_sel_active;
    const WCHAR *panel_sel_inactive;
    const WCHAR *panel_tagged;
    const WCHAR *panel_tagged_sel;
    const WCHAR *panel_footer;
    const WCHAR *menubar;
    const WCHAR *menubar_active;
    const WCHAR *modal;
    const WCHAR *modal_sel;
    const WCHAR *input_field;
    const WCHAR *fkey_num;
    const WCHAR *fkey_label;
    const WCHAR *edit_hdr;
    const WCHAR *edit_body;
    const WCHAR *edit_mark;
} CommanderTheme;

typedef enum {
    INPUT_NONE = 0,
    INPUT_MKDIR,
    INPUT_COPY,
    INPUT_MOVE,
    INPUT_RUN,
    INPUT_SELECT_MASK,
    INPUT_DESELECT_MASK,
    INPUT_FIND_RECURSIVE,
    INPUT_NEW_FILE
} InputAction;

typedef enum {
    CONFIRM_NONE = 0,
    CONFIRM_DELETE
} ConfirmAction;

typedef enum {
    EDIT_SUB_NONE = 0,
    EDIT_SUB_HELP,
    EDIT_SUB_SEARCH,
    EDIT_SUB_REPLACE_FIND,
    EDIT_SUB_REPLACE_WITH,
    EDIT_SUB_SAVE_CONFIRM
} EditSubMode;

typedef struct {
    WCHAR **lines;
    int count;
    int cur_y;
    int cur_x;
} UndoSnapshot;

typedef struct {
    WCHAR title[MAX_PATH];
    WCHAR path[MAX_PATH_LEN];
    WCHAR **lines;
    int line_count;
    int cap;
    int scroll;
    int scroll_x;
    BYTE *raw;
    DWORD raw_size;
    ULONGLONG total_size;
    ULONGLONG chunk_offset;
    bool hex_mode;
    bool searching;
    WCHAR search_buf[128];
    int search_len;
} ViewState;

typedef struct {
    WCHAR path[MAX_PATH_LEN];
    WCHAR name[MAX_PATH];
    WCHAR **lines;
    int count;
    int cap;
    int cur_y;
    int cur_x;
    int scroll_y;
    int scroll_x;
    bool insert_mode;
    bool dirty;
    bool crlf;
    int mark_start;
    int mark_end;
    EditSubMode submode;
    WCHAR prompt_buf[256];
    int prompt_len;
    WCHAR search[256];
    WCHAR replace[256];
    WCHAR status[128];
    UndoSnapshot undo_stack[MAX_UNDO_STEPS];
    int undo_depth;
    UndoSnapshot redo_stack[MAX_UNDO_STEPS];
    int redo_depth;
} EditState;

typedef struct {
    WCHAR dir[MAX_PATH_LEN];
    WCHAR name[MAX_PATH];
} FindMatch;

typedef struct {
    FindMatch *results;
    int count;
    int sel;
    int scroll;
} FindState;

typedef struct {
    WCHAR *frame_buf;
    int frame_len;
    int frame_cap;
    bool frame_buffering;
    DWORD orig_out_mode;
    DWORD orig_in_mode;
    UINT orig_out_cp;
} TermState;

typedef struct {
    Panel panel_storage[2];
    Panel *panels[2];
    int active_panel;
    bool running;
    bool show_hidden;
    bool info_panel;
    HANDLE h_stdout;
    HANDLE h_stdin;
    ModalMode modal;
    InputAction input_action;
    ConfirmAction confirm_action;
    WCHAR modal_title[128];
    WCHAR modal_prompt[MAX_PATH_LEN];
    WCHAR modal_input[MAX_PATH_LEN];
    int modal_cursor;
    WCHAR cmd_buf[MAX_CMD_LEN];
    int cmd_len;
    WCHAR cmd_history[MAX_CMD_HISTORY][MAX_CMD_LEN];
    int cmd_hist_count;
    int cmd_hist_pos;
    WCHAR config_path[MAX_PATH_LEN];
    WCHAR status_msg[256];
    WCHAR quick_buf[128];
    int quick_len;
    int menu_col;
    int menu_row;
    WCHAR drives[26][8];
    int drive_count;
    int drive_sel;
    int user_sel;
    ThemeId theme;
    int theme_sel;
    TermState term;
    ViewState view;
    EditState edit;
    FindState find;
} CommanderApp;

/* cc_term.c */
void ConPrint(CommanderApp *app, const WCHAR *fmt, ...);
void BeginFrame(CommanderApp *app);
void EndFrame(CommanderApp *app);
void TermFreeAll(CommanderApp *app);
void SetStatus(CommanderApp *app, const WCHAR *msg);
void SetWin32Status(CommanderApp *app, const WCHAR *op, DWORD err);
void GetTerminalSize(const CommanderApp *app, int *cols, int *lines);
int GetPanelListHeight(const CommanderApp *app);
void InitTerminal(CommanderApp *app);
void RestoreTerminal(CommanderApp *app);
const CommanderTheme *GetTheme(const CommanderApp *app);
const WCHAR *GetThemeName(ThemeId id);

/* cc_fs.c */
void JoinPath(const WCHAR *base, const WCHAR *name, WCHAR *out, size_t out_len);
bool IsDriveRoot(const WCHAR *path);
bool PanelEnsureCap(Panel *p, int needed);
void PanelFree(Panel *p);
void PanelSort(Panel *p);
void EnsureSelectionVisible(const CommanderApp *app, Panel *p);
void RefreshPanelKeepSelection(CommanderApp *app, Panel *p, const WCHAR *select_name);
void RefreshPanel(CommanderApp *app, Panel *p);
void RefreshBothPanels(CommanderApp *app);
void EnterDirectory(CommanderApp *app, Panel *p);
bool CopyDirectoryRecursive(const WCHAR *src, const WCHAR *dst);
bool RemoveDirectoryRecursive(const WCHAR *path);
int CountTaggedItems(const Panel *p);
bool IsExecutableName(const WCHAR *name);
bool WildcardMatchI(const WCHAR *pat, const WCHAR *str);
int ApplyWildcardSelection(Panel *p, const WCHAR *mask, bool select_flag);
ULONGLONG CalculateDirSize(const WCHAR *path);
bool GetDriveFreeBytes(const WCHAR *path, ULONGLONG *free_bytes, ULONGLONG *total_bytes);
void FormatSize(ULONGLONG size, WCHAR *out, size_t out_len);
void FormatFileTime(const FILETIME *ft, WCHAR *date_out, WCHAR *time_out);
void LoadCommanderConfig(CommanderApp *app);
void SaveCommanderConfig(const CommanderApp *app);
bool FsSelfTest(void);

/* cc_view.c */
void ViewFreeAll(CommanderApp *app);
void OpenViewerForSelected(CommanderApp *app, Panel *active);
void DrawViewModal(CommanderApp *app, int scr_w, int scr_h);
void HandleViewKey(CommanderApp *app, WORD vk, WCHAR ch);
void ViewScrollLines(CommanderApp *app, int delta);
bool ViewSelfTest(void);

/* cc_edit.c */
void EditFreeAll(CommanderApp *app);
void OpenEditorForSelected(CommanderApp *app, Panel *active);
void OpenEditorForPath(CommanderApp *app, const WCHAR *path, const WCHAR *name);
void DrawEditView(CommanderApp *app, int scr_w, int scr_h);
void HandleEditKey(CommanderApp *app, WORD vk, WCHAR ch, DWORD ctrl_state);
void EditMouseClick(CommanderApp *app, int x, int y, int cols, int lines);
void EditScrollLines(CommanderApp *app, int delta);
bool EditSelfTest(void);

/* cc_ui.c */
void DrawBoxModal(CommanderApp *app, int scr_w, int scr_h, int box_w, int box_h, const WCHAR *title);
void RenderUI(CommanderApp *app);
void ExecuteTypedCommand(CommanderApp *app, Panel *active);
void ExecuteSelectedFile(CommanderApp *app, Panel *active);
void TriggerFunctionKey(CommanderApp *app, int fn, bool shift);
bool HandleInput(CommanderApp *app);
void UiFreeAll(CommanderApp *app);
bool UiSelfTest(void);

#endif
