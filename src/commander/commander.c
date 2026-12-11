#include "commander.h"

static int RunSelfTest(void) {
    if (!FsSelfTest()) {
        ConPrint(NULL, L"FAIL cc_fs self-test\n");
        return 1;
    }
    if (!ViewSelfTest()) {
        ConPrint(NULL, L"FAIL cc_view self-test\n");
        return 1;
    }
    if (!EditSelfTest()) {
        ConPrint(NULL, L"FAIL cc_edit self-test\n");
        return 1;
    }
    if (!UiSelfTest()) {
        ConPrint(NULL, L"FAIL cc_ui self-test\n");
        return 1;
    }
    ConPrint(NULL, L"PASS commander self-test (fs, view, edit undo/redo, ui history/completion/swap)\n");
    return 0;
}

int wmain(int argc, wchar_t *argv[]) {
    if (argc == 2 && (_wcsicmp(argv[1], L"--version") == 0 || _wcsicmp(argv[1], L"-v") == 0)) {
        ConPrint(NULL, L"CrossShell Commander 1.1.0\n");
        return 0;
    }
    if (argc == 2 && (_wcsicmp(argv[1], L"--help") == 0 || _wcsicmp(argv[1], L"-h") == 0 || _wcsicmp(argv[1], L"/?") == 0)) {
        ConPrint(NULL, L"CrossShell Commander - Dual-pane console file manager\nUsage: commander [left_dir [right_dir]]\n");
        return 0;
    }
    if (argc == 2 && _wcsicmp(argv[1], L"--self-test") == 0) {
        return RunSelfTest();
    }

    CommanderApp *app = calloc(1, sizeof(CommanderApp));
    if (!app) return 1;
    app->panels[0] = &app->panel_storage[0];
    app->panels[1] = &app->panel_storage[1];
    app->active_panel = 0;
    app->running = true;
    app->show_hidden = true;
    app->h_stdout = INVALID_HANDLE_VALUE;
    app->h_stdin = INVALID_HANDLE_VALUE;
    wcscpy_s(app->status_msg, 256, L"Ready");
    LoadCommanderConfig(app);

    WCHAR current_dir[MAX_PATH_LEN] = L"C:\\";
    GetCurrentDirectoryW(MAX_PATH_LEN, current_dir);
    wcscpy_s(app->panels[0]->current_path, MAX_PATH_LEN,
             (argc >= 2 && GetFileAttributesW(argv[1]) != INVALID_FILE_ATTRIBUTES) ? argv[1] : current_dir);
    wcscpy_s(app->panels[1]->current_path, MAX_PATH_LEN,
             (argc >= 3 && GetFileAttributesW(argv[2]) != INVALID_FILE_ATTRIBUTES) ? argv[2] : current_dir);

    InitTerminal(app);
    RefreshPanelKeepSelection(app, app->panels[0], NULL);
    RefreshPanelKeepSelection(app, app->panels[1], NULL);

    RenderUI(app);
    while (app->running) {
        if (HandleInput(app)) RenderUI(app);
    }

    SaveCommanderConfig(app);
    UiFreeAll(app);
    ViewFreeAll(app);
    EditFreeAll(app);
    PanelFree(app->panels[0]);
    PanelFree(app->panels[1]);
    RestoreTerminal(app);
    TermFreeAll(app);
    free(app);
    return 0;
}
