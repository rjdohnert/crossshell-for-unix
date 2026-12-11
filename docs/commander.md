# commander

## What it does

`commander` (CrossShell Commander) is a native Win32/VT dual-pane console file
manager inspired by Norton Commander, with an integrated text/hex viewer and
the built-in **CC Edit** text editor.

## Usage

```text
commander [left_dir [right_dir]]
commander --version
commander --help
```

## Keybindings

- `Tab`: switch active panel (Left / Right), or complete filename when typing a command
- `Up` / `Down` / `PgUp` / `PgDn` / `Home` / `End` / Mouse wheel: navigate and scroll
- `Enter`: open directory, run `.exe`/`.bat`/`.cmd`/`.com`, or run typed command
- `Ctrl+Enter`: paste selected filename onto the command line
- `Ctrl+E` / `Alt+F8`: recall previous command from command history
- `Insert` / `Space`: tag/untag item for batch operations (`Space` on a folder computes its recursive byte size)
- `+` / `-`: select or deselect items using a wildcard mask (for example `*.txt`)
- `Ctrl+H`: toggle hidden/system files
- `Ctrl+L`: toggle Info panel (volume, filesystem, free space, and Win32 attributes)
- `/`: incremental quick-search jump within the active panel
- `Alt+F7`: recursive file search across subdirectories
- `Ctrl+O`: temporarily view underlying console output
- `F1`: Help overlay
- `F2`: User Menu (`Execute Selected File`, `Run Command (in PATH)`, `Swap`, `Equalize`, `Home`, `Drive`, `Refresh`)
- `F3`: Streaming Text/Hex Viewer (`F4`/`H` toggles Hex, `F5`/`F6` pages 1 MB chunks, `Left`/`Right`/`Home` horizontal scroll, `F7`/`/` searches, `n` next match)
- `F4`: **CC Edit** built-in editor (`Shift+F4` creates/opens a new file; `F2`/`Ctrl+S` Save, `Ctrl+C`/`Ctrl+V` Clipboard, `Ctrl+Left`/`Ctrl+Right` word jump, `F3`/`F9` Mark/Unmark, `F5`/`F6` Copy/Move block, `F7`/`Ctrl+F` Search, `F4` Replace/Replace-All, `F8`/`Ctrl+Y` Delete line, `Ctrl+Z` 32-level Undo, `Ctrl+R` Redo, `F10`/`Esc` Quit)
- `F5` / `F6` / `F8`: Copy, Rename/Move, or Delete (with confirmation; operates on all tagged items when present)
- `F7`: Make directory
- `F9`: Top menu bar (`Left`, `File`, `Disk`, `Commands`, `Options`, `Right`)
- `Alt+T` (or `Options → Color Theme`): switch between **Classic Blue** (default), **Dark Midnight**, **Monochrome**, **Amber CRT**, and **Green CRT**
- `F10` / `Q`: Exit

## Configuration

On first launch, `commander` creates `%USERPROFILE%\commander.ini` and persists
the selected color theme, hidden-file toggle, info-panel state, and per-panel
sort mode/direction across sessions.

## Building and testing

```powershell
.\src\commander\build.ps1
.\src\commander\test.ps1
```

Modules under `src\commander\`:

- `commander.h`: shared `CommanderApp`, `Panel`, and module interfaces.
- `commander.c`: entry point and `--self-test` runner.
- `cc_term.c`: `WriteConsoleW` output, dynamic synchronized frame buffer, and terminal modes.
- `cc_fs.c`: dynamic heap-backed panels, `qsort_s` sorting, wildcard masks, and reparse-safe copy/delete.
- `cc_view.c`: chunked 1 MB streaming Text/Hex file viewer.
- `cc_edit.c`: **CC Edit** with LF/CRLF preservation and 32-level Undo.
- `cc_ui.c`: dual-pane rendering, menus, recursive `Alt+F7` search, and mouse/keyboard dispatch.
