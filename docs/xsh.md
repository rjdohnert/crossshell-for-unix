# xsh

## What it does

`xsh` is the integrated CrossShell command interpreter for Windows. It is a
single native executable that runs Windows Command Prompt commands and batch
files in CMD mode, or POSIX/KSH/Bash-style commands and scripts in POSIX mode.

## Usage

```text
xsh [--cmd | --posix] [options] [script [arguments ...]]
xsh [--cmd | --posix] [options] /C "command"
xsh [--cmd | --posix] [options] /K "command"
xsh --version
```

## Options

- `--cmd`: select CMD and batch mode.
- `--posix`: select POSIX/KSH-style mode.
- `--posix-env=preserve|windows`: preserve child `PATH` values or convert
  colon-separated POSIX `PATH` entries to native Windows paths. Defaults to
  `preserve`.
- `--terminal=auto|ansi|windows`: automatically enable ANSI processing when
  supported, force it on, or force native Windows console processing.
- `/C command`: execute a command and exit.
- `/K command`: execute a command and remain open.
- `/Q`: suppress the startup banner.
- `/V:ON`, `/V:OFF`: enable or disable delayed expansion in CMD mode.
- `/E:ON`, `/E:OFF`: enable or disable CMD extensions.
- `--version`: display version and license information.

## Script selection

- `.cmd` and `.bat`: CMD scripts.
- `.sh`, `.bash`, and `.ksh`: POSIX scripts when mode is not explicitly set.
- `#!/bin/sh`, `#!/bin/bash`, and `#!/bin/ksh`: POSIX scripts.

## Help

```text
xsh /C "help"
xsh --posix /C "help"
xsh --cmd /C "help copy"
xsh --posix /C "help typeset"
```

## Building and testing

Build `xsh` with the default MSVC-compatible compiler and install the resulting
executable into the repository's `bin` directory:

```powershell
.\src\CrossShell\build.ps1
```

Run the build and all CMD, POSIX, and security hardening suites:

```powershell
.\src\CrossShell\test.ps1
```

The test gate also runs focused clang-tidy checks and a pseudo-console suite for
interactive editing, history, completion, Ctrl+C, resize, Unicode, and quoted
near-limit paths. A focused pipeline suite covers redirection ordering,
descriptor duplication, `NUL`, `CON`, external/native pipelines, built-ins,
functions, failures, and `PIPESTATUS`. Its deterministic parser stress corpus
also covers malformed
quotes, redirects, operators, nesting, Unicode, and near-limit input. Run the
same corpus under AddressSanitizer with:

```powershell
.\src\CrossShell\test-stress.ps1 -Sanitize
```

Use `-SkipBuild` only when validating an already-built `bin\xsh.exe`; that
skips static analysis but still runs every non-sanitized test suite.

The shell implementation is split into linked modules:

- `xsh.c`: entry point, mode selection, and `ShellContext` lifecycle.
- `xsh_core.c`: configuration, history, console helpers, and file/error utilities.
- `xsh_arith.c`: integer and floating-point arithmetic evaluators.
- `xsh_env.c`: environment variables, arrays, and variable expansion.
- `xsh_path.c`: path/mount translation, executable resolution, and safe filesystem ops.
- `xsh_jobs.c`: shell functions, job table, and background job spawning.
- `xsh_script.c`: batch and POSIX script/block execution.
- `xsh_exec.c`: line and command dispatch engine.
- `xsh_parser.c`: CMD/POSIX tokenization and operator scanning.
- `xsh_expansion.c`: CMD variables, POSIX expansion, brace/glob expansion.
- `xsh_pipeline.c`: redirection and pipeline execution.
- `xsh_process.c`: quoting, process launch, and document association.
- `xsh_terminal.c`: prompts, completion, history editing, and Unicode console
  rendering.
- `xsh_cmd_fs.c`, `xsh_cmd_text.c`, `xsh_cmd_tasks.c`, `xsh_cmd_sys.c`: CMD built-ins.
- `xsh_posix_vars.c`, `xsh_posix_builtins.c`: POSIX built-ins.

Build and inspect the portable ZIP and MSI:

```powershell
.\release\verify.ps1
```

The verification compares every packaged executable with `bin`, smoke-tests
the packaged `xsh.exe`, and checks the generated MSI for `xsh.exe`.

## Configuration

- `%USERPROFILE%\xsh.ini`: default mode and shell settings.
- `%USERPROFILE%\xsh.history`: interactive command history.
- `.xshrc`, `.profile`: POSIX startup files created automatically on first
  launch if absent.
- `.kshrc`: optional POSIX startup file; it is read if the user creates it.
- `$ENV`: optional POSIX startup file expanded and sourced for interactive
  POSIX sessions when set.
- `[posix-mounts]` in `xsh.ini`: persistent POSIX-to-Windows path mappings.

Default logical mappings include:

- `/` → current drive root
- `/c` through `/z` → corresponding drive
- `/home` → the parent directory of the user profile
- `/usr/bin` and `/bin` → `%SystemRoot%\System32`
- `/usr/local/bin` → the directory containing `xsh.exe`

POSIX mode also accepts Windows path forms: `C:/Work` is drive-absolute,
`C:Work` keeps Windows drive-relative meaning, and `//server/share` is a UNC
path. UNC paths are displayed with a double leading slash unless a configured
mount gives them a logical POSIX name.

Add a custom mapping:

```ini
[posix-mounts]
/projects = D:\Company Projects
```

Run `mount` in POSIX mode to display active mappings.

Choose an external executable instead of a same-named POSIX built-in by
setting `XSH_OVERRIDE_BUILTINS` to a comma-, semicolon-, or whitespace-separated
list of command names:

```sh
export XSH_OVERRIDE_BUILTINS="echo,printf"
```

The override affects command dispatch (including pipeline planning); aliases
and shell functions retain their normal precedence.

POSIX redirections support `/dev/null`, `/dev/stdin`, `/dev/stdout`,
`/dev/stderr`, `/dev/fd/N`, `/dev/zero`, `/dev/random`, `/dev/urandom`,
`/dev/clipboard`, and `/dev/tty` (including `<>` read/write redirection).

## Examples

```cmd
xsh --cmd
xsh --posix
xsh --cmd /C "dir /S"
xsh --posix /C "printf '%s\n' $HOME"
xsh --cmd deploy.cmd production
xsh --posix tools.sh
```

## Notes

- CMD and POSIX modes keep separate syntax and built-in command sets.
- `xsh.ini` selects the default mode; `--cmd` and `--posix` override it.
- POSIX paths use longest-prefix mount translation.
- Native child `PATH` preservation is the default. `--posix-env=windows`
  converts POSIX `PATH` lists at the Windows process boundary; it does not
  rewrite the value used by the running shell.
- `--terminal=auto` attempts to enable Windows virtual-terminal processing on
  console output handles and falls back when unavailable. Explicit terminal
  modes restore the original console modes when the shell exits.
- Windows Job Objects and process groups emulate foreground/background jobs but
  do not reproduce Unix sessions or controlling terminals exactly.
- Windows ACLs replace Unix UID/GID and mode-bit semantics. Reparse points are
  not followed during protected recursive operations.
- External commands must be available in `PATH`; their own quoting and option
  behavior remains application-specific.
- Exact POSIX `fork`, signal masks, TTY ownership, advisory locking, and real
  Unix device files are not available from native Win32; selected `/dev`
  redirections are emulated.
- CMD includes native continuation, grouped flow, multi-descriptor redirection,
  `FOR` variants, and qualifier validation. Rare localized message and utility
  formatting details can differ.
- The comprehensive guide is in [CrossShellXSH.md](../CrossShellXSH.md).

## Windows implementation deviations

- POSIX job control maps process trees to the Windows job table. `STOP`/`CONT`
  suspend and resume threads; `INT`/`QUIT` use console control events and
  terminating signals use `TerminateProcess`. Signal dispositions and
  `SIGCHLD` timing are necessarily Windows approximations.
- Pipelines are concurrent native processes for external-only stages. Stages
  containing shell state or functions use the compatibility in-process path
  so aliases, `read`, functions, and variable effects remain visible.
- POSIX filesystem paths map to the current Windows drive. Recursive mutation
  and copy operations refuse reparse-point traversal. Hard links are supported
  by `mklink /H`; Windows ACLs and attributes are preserved by copying where
  practical, but Unix uid/gid, inode, device, setuid/setgid, and mode bits have
  no complete native equivalent.
- External POSIX commands are resolved only from explicit `PATH` entries and
  never implicitly from the current directory. CMD mode intentionally retains
  Command Prompt's current-directory search rule. Executables are launched
  through an explicit resolved path with Windows argv quoting.
- Console editing is native Windows console editing. Resize, wrapped lines,
  history, and completion retain practical shell behavior but terminal escape
  sequences and Unix tty process-group ownership are not emulated.

## UNIX origin

POSIX mode follows practical POSIX/KornShell/Bash command-language conventions.
CMD mode follows the Windows Command Prompt and batch language.
