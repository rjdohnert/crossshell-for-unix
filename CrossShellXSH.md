# CrossShellXSH User Guide

## Welcome

`xsh.exe` is CrossShell's command interpreter for Windows. A command interpreter,
or **shell**, lets you type commands to:

- open and manage files;
- run programs;
- automate repeated work;
- write scripts;
- inspect and manage Windows.

`xsh` supports two command languages in one program:

| Mode | Best for | Variable example |
| :--- | :--- | :--- |
| **CMD mode** | Windows Command Prompt users and `.cmd`/`.bat` scripts | `set NAME=Rob` and `%NAME%` |
| **POSIX mode** | POSIX, KornShell, or Bash users and `.sh` scripts | `NAME=Rob` and `$NAME` |

You do not need to learn both modes. Start with the language you already know.

---

## Table of contents

1. [Start here: your first five minutes](#start-here-your-first-five-minutes)
2. [Choose CMD or POSIX mode](#choose-cmd-or-posix-mode)
3. [How to run xsh](#how-to-run-xsh)
4. [Learn CMD mode](#learn-cmd-mode)
   - [Use the prompt](#cmd-use-the-prompt)
   - [Files and folders](#cmd-files-and-folders)
   - [Variables](#cmd-variables)
   - [Run several commands](#cmd-run-several-commands)
   - [Save output](#cmd-save-output)
   - [Make decisions](#cmd-make-decisions)
   - [Repeat work](#cmd-repeat-work)
   - [Write a batch file](#cmd-write-a-batch-file)
5. [Learn POSIX mode](#learn-posix-mode)
   - [Use the prompt](#posix-use-the-prompt)
   - [Variables](#posix-variables)
   - [Quotes](#posix-quotes)
   - [Paths and mounts](#posix-paths-and-mounts)
   - [Run and connect commands](#posix-run-and-connect-commands)
   - [Make decisions](#posix-make-decisions)
   - [Loops](#posix-loops)
   - [Functions](#posix-functions)
   - [Arrays](#posix-arrays)
   - [Read input](#posix-read-input)
   - [Write a shell script](#posix-write-a-shell-script)
6. [Interactive features](#interactive-features)
7. [Configuration and startup files](#configuration-and-startup-files)
8. [Help and command discovery](#help-and-command-discovery)
9. [Common beginner tasks](#common-beginner-tasks)
10. [Troubleshooting](#troubleshooting)
11. [Important Windows differences](#important-windows-differences)
12. [Quick-reference command lists](#quick-reference-command-lists)

---

## Start here: your first five minutes

### Step 1: Open xsh

In a terminal, type:

```cmd
xsh
```

On a fresh installation, this opens **CMD mode**:

```text
CrossShell 3.0.0
Copyright (C) 2021 - 2026, Roberto J Dohnert and PC/OpenSystems LLC
All Rights Reserved
Licensed under the Terms of the BSD-3-Clause License

Type 'help' for general help., type xsh --posix for POSIX mode.

C:\Users\username>
```

Type commands after the prompt.

### Step 2: Run your first command

```cmd
dir
```

`dir` lists the files and folders in the current directory.

### Step 3: Change directory

```cmd
cd ..
```

`..` means “the parent directory.”

See the current directory:

```cmd
cd
```

### Step 4: Open POSIX mode

Type `exit`, then start POSIX mode:

```cmd
xsh --posix
```

Try:

```sh
pwd
echo "Hello"
```

### Step 5: Ask for help

In either mode:

```text
help
```

To ask about one command:

```text
help copy
copy /?
```

The help list changes to match the active mode.

### Step 6: Exit

```text
exit
```

That is enough to begin using `xsh`. The remaining sections explain each idea
slowly, with examples you can copy and test.

---

## Choose CMD or POSIX mode

### Use CMD mode when...

Choose CMD mode if:

- your scripts end in `.cmd` or `.bat`;
- you already use Windows Command Prompt;
- the script contains `%NAME%`, `IF`, `FOR`, `CALL`, or `GOTO`;
- you need commands such as `ROBOCOPY`, `TASKLIST`, `WHERE`, or `SUBST`;
- you normally use paths such as `C:\Work`.

Start it with:

```cmd
xsh --cmd
```

### Use POSIX mode when...

Choose POSIX mode if:

- your scripts end in `.sh`, `.bash`, or `.ksh`;
- the script contains `$NAME`, `${NAME}`, `if ...; then`, or `for ...; do`;
- you use Bash, KSH, or traditional POSIX commands;
- you need functions, arrays, traps, jobs, or command substitution;
- you prefer slash paths such as `/home/Rob/Work`.

Start it with:

```cmd
xsh --posix
```

### Quick comparison

| Task | CMD mode | POSIX mode |
| :--- | :--- | :--- |
| Set a variable | `set NAME=Rob` | `NAME=Rob` |
| Read a variable | `echo %NAME%` | `echo "$NAME"` |
| List files | `dir` | `ls` if installed |
| Current directory | `cd` | `pwd` |
| Loop | `for %I in (...) do` | `for I in ...; do ...; done` |
| Script extension | `.cmd`, `.bat` | `.sh`, `.bash`, `.ksh` |

---

## How to run xsh

### Interactive use

```cmd
xsh --cmd
xsh --posix
```

`xsh` without a mode switch uses `%USERPROFILE%\xsh.ini`. A new configuration
defaults to CMD mode.

### Run one command

```cmd
xsh --cmd /C "dir /S"
xsh --posix /C "echo $HOME"
```

`/C` means “run this command, then exit.”

### Run a command and remain open

```cmd
xsh --cmd /K "dir"
xsh --posix /K "pwd"
```

`/K` means “run this command and keep the shell open.”

### Run a script

```cmd
xsh --cmd deploy.cmd
xsh --posix backup.sh
```

Force the mode in automation. This prevents the wrong language from
interpreting a script.

### Display the version

```cmd
xsh --version
```

### Important switches

| Switch | Meaning |
| :--- | :--- |
| `/Q` | Do not print the startup banner |
| `/V:ON` | Enable CMD delayed expansion |
| `/V:OFF` | Disable CMD delayed expansion |
| `/E:ON` | Enable CMD extensions |
| `/E:OFF` | Disable CMD extensions |
| `--cmd` | Force CMD mode |
| `--posix` | Force POSIX mode |

---

# Learn CMD mode

The following examples assume you ran:

```cmd
xsh --cmd
```

## CMD: Use the prompt

The prompt shows the current working directory:

```text
C:\Projects>
```

Type the command after `>`, then press Enter.

Customize the prompt:

```cmd
prompt $P$G
```

Clear the screen:

```cmd
cls
```

## CMD: Files and folders

### Show files

```cmd
dir
```

Useful forms:

```cmd
dir /S
dir /B
dir *.txt
```

### Move between folders

```cmd
cd C:\Work
cd ..
cd \
```

- `..` means the parent folder.
- `\` means the drive root.

### Create folders

```cmd
md reports
md C:\Work\2026\reports
```

### Copy files

```cmd
copy notes.txt copy.txt
copy notes.txt reports\
```

Copy a directory tree:

```cmd
xcopy source destination /E /I
robocopy source destination /E
```

### Move and rename

```cmd
move old.txt reports\
ren old-name.txt new-name.txt
```

### Read and delete

```cmd
type report.txt
del old-report.txt
rd empty-folder
rd /S /Q old-tree
```

> **Warning:** `rd /S /Q` deletes a directory tree without prompting.

## CMD: Variables

### Create and read

```cmd
set NAME=Rob
echo %NAME%
```

The output is:

```text
Rob
```

### Remove

```cmd
set NAME=
```

### List variables

```cmd
set
```

### Useful dynamic values

```cmd
echo %CD%
echo %DATE%
echo %TIME%
echo %RANDOM%
echo %ERRORLEVEL%
```

`%ERRORLEVEL%` is the status of the previous command. `0` normally means
success.

### Replace text

```cmd
set NAME=Rob
echo %NAME:Rob=Robert%
```

### Delayed expansion

Start with:

```cmd
xsh --cmd /V:ON
```

Then:

```cmd
set VALUE=before
set VALUE=after & echo !VALUE!
```

Output:

```text
after
```

Use `%VALUE%` normally. Use `!VALUE!` when a compound command changes a value
before reading it.

## CMD: Run several commands

Run the second command after any result:

```cmd
echo one & echo two
```

Run the second command only after success:

```cmd
dir && echo success
```

Run the second command only after failure:

```cmd
command-that-fails || echo failed
```

Send output into another command:

```cmd
type names.txt | sort
```

## CMD: Save output

Overwrite a file:

```cmd
dir > listing.txt
```

Append to a file:

```cmd
echo another line >> listing.txt
```

Save errors:

```cmd
command 2> errors.txt
```

Combine normal output and errors:

```cmd
command > all.txt 2>&1
```

Discard output:

```cmd
command >NUL
```

## CMD: Make decisions

Compare text:

```cmd
if "%NAME%"=="Rob" echo match
if /I "%NAME%"=="rob" echo match regardless of case
```

Check a file:

```cmd
if exist report.txt echo found
```

Check a variable:

```cmd
if defined NAME echo NAME is set
```

Check status:

```cmd
command
if errorlevel 1 echo command failed
```

Use multiple commands:

```cmd
if exist report.txt (
    echo opening report
    type report.txt
) else (
    echo report missing
)
```

Numeric comparisons:

| Operator | Meaning |
| :--- | :--- |
| `EQU` | Equal |
| `NEQ` | Not equal |
| `LSS` | Less than |
| `LEQ` | Less than or equal |
| `GTR` | Greater than |
| `GEQ` | Greater than or equal |

## CMD: Repeat work

### Loop over words

```cmd
for %I in (one two three) do echo %I
```

### Loop over numbers

```cmd
for /L %I in (1,1,5) do echo %I
```

The three values are `start,step,end`.

### Loop over files

```cmd
for %F in (*.txt) do echo %F
```

### Loop recursively

```cmd
for /R C:\Work %F in (*.log) do echo %~nxF
```

### Parse CSV-like text

```cmd
for /F "tokens=1,2 delims=," %I in (data.csv) do echo %I %J
```

Common modifiers:

| Example | Result |
| :--- | :--- |
| `%~fF` | Full path |
| `%~dF` | Drive |
| `%~pF` | Directory path |
| `%~nF` | File name |
| `%~xF` | Extension |
| `%~nxF` | Name and extension |
| `%~zF` | File size |

Inside a `.cmd` file, use `%%I` instead of `%I`.

## CMD: Write a batch file

Create `hello.cmd`:

```cmd
@echo off
echo Hello, %1
echo All arguments: %*
```

Run:

```cmd
xsh --cmd hello.cmd Rob
```

Output:

```text
Hello, Rob
All arguments: Rob
```

Important batch values:

| Value | Meaning |
| :--- | :--- |
| `%0` | Script path |
| `%1`–`%9` | Individual arguments |
| `%*` | All arguments |
| `%~nx0` | Script file name |

### Call a subroutine

```cmd
@echo off
call :greet Rob
exit /b

:greet
echo Hello, %1
goto :eof
```

### Temporarily change the environment

```cmd
setlocal
set TEMP_VALUE=temporary
echo %TEMP_VALUE%
endlocal
```

`ENDLOCAL` restores the earlier values.

---

# Learn POSIX mode

The following examples assume you ran:

```cmd
xsh --posix
```

## POSIX: Use the prompt

POSIX mode uses a prompt such as:

```text
$
```

Commands are case-sensitive.

```sh
pwd
cd /home
```

## POSIX: Variables

Create:

```sh
NAME=Rob
```

Do not put spaces around `=`.

Read:

```sh
echo "$NAME"
```

Why use quotes?

```sh
NAME="Rob Smith"
echo "$NAME"
```

Without quotes, spaces can turn one value into several words.

Remove:

```sh
unset NAME
```

Export to child programs:

```sh
export NAME=Rob
```

## POSIX: Quotes

### Single quotes

Single quotes preserve text:

```sh
echo '$HOME'
```

Output:

```text
$HOME
```

### Double quotes

Double quotes allow expansion:

```sh
echo "$HOME"
```

### Escape one character

```sh
echo "He said \"hello\""
```

## POSIX: Paths and mounts

POSIX mode presents Windows locations through slash-style paths.

Default mappings include:

```text
/              active drive
/c             C:
/d             D:
/home          C:\Users
/usr/bin       C:\Windows\System32
/bin           C:\Windows\System32
/usr/local/bin directory containing xsh.exe
```

Examples:

```sh
cd /c/Work
cd /home/Rob/Documents
cd /usr/bin
pwd
```

View mappings:

```sh
mount
```

Create a temporary mapping:

```sh
mount /projects "D:\Company Projects"
cd /projects
```

Make mappings persistent in `%USERPROFILE%\xsh.ini`:

```ini
[posix-mounts]
/projects = D:\Company Projects
/tools = C:\Tools
```

The longest matching mount is used first.

## POSIX: Run and connect commands

Run commands in order:

```sh
echo one; echo two
```

Run after success:

```sh
command && echo success
```

Run after failure:

```sh
command || echo failure
```

Create a pipeline:

```sh
printf 'b\na\n' | sort
```

Save output:

```sh
echo output > output.txt
echo more >> output.txt
```

Read input:

```sh
sort < names.txt
```

Save errors:

```sh
command 2> errors.txt
```

Combine output and errors:

```sh
command > all.txt 2>&1
```

Discard output:

```sh
command >/dev/null
```

Use the controlling console rather than the current standard stream:

```sh
command </dev/tty
command >/dev/tty
```

`/dev/tty` is emulated for input and output redirections. Windows does not
provide a Unix controlling-terminal device, and `/dev/tty` with `<>` is not
supported.

## POSIX: Make decisions

```sh
if test -f report.txt; then
    echo "found"
else
    echo "missing"
fi
```

Add another case:

```sh
if test -f report.txt; then
    echo "file"
elif test -d report.txt; then
    echo "directory"
else
    echo "missing"
fi
```

Common string tests:

```sh
test "$A" = "$B"
test "$A" != "$B"
test -n "$A"
test -z "$A"
```

Common numeric tests:

```sh
test "$COUNT" -eq 10
test "$COUNT" -lt 10
test "$COUNT" -ge 10
```

Common file tests:

```sh
test -e path
test -f path
test -d path
test -s path
```

Extended conditions:

```sh
if [[ "$NAME" == R* ]]; then
    echo "starts with R"
fi
```

## POSIX: Loops

### Loop over words

```sh
for item in one two three; do
    echo "$item"
done
```

### Loop over files

```sh
for file in *.txt; do
    echo "$file"
done
```

### Loop while a condition succeeds

```sh
count=1
while test "$count" -le 3; do
    echo "$count"
    let count++
done
```

### Choose a branch with `case`

```sh
case "$action" in
    start)
        echo "Starting"
        ;;
    stop)
        echo "Stopping"
        ;;
    *)
        echo "Unknown action"
        ;;
esac
```

## POSIX: Functions

Define:

```sh
greet()
{
    local person="$1"
    printf 'Hello, %s\n' "$person"
}
```

Call:

```sh
greet Rob
```

`$1` is the first argument.

Return:

```sh
check_file()
{
    test -f "$1"
    return $?
}
```

## POSIX: Arrays

Indexed array:

```sh
files=(one.txt two.txt three.txt)
echo "${files[0]}"
echo "${files[@]}"
echo "${#files[@]}"
```

Associative array:

```sh
typeset -A ports=([http]=80 [https]=443)
echo "${ports[https]}"
```

Typed values:

```sh
typeset -i count=10
typeset -F ratio=1.5
readonly RELEASE=stable
```

## POSIX: Read input

Read one value:

```sh
printf 'Name: '
read NAME
echo "Hello, $NAME"
```

Read without interpreting backslashes:

```sh
read -r PATH_TEXT
```

Read words into an array:

```sh
read -a WORDS
```

## POSIX: Write a shell script

Create `check.sh`:

```sh
#!/bin/sh

echo "Checking $1"

if test -e "$1"; then
    echo "Found"
    exit 0
fi

echo "Missing"
exit 1
```

Run:

```cmd
xsh --posix check.sh report.txt
```

---

## Interactive features

### History

- Up or Ctrl+P: previous command.
- Down or Ctrl+N: next command.
- `history`: show commands.
- `history -c`: clear session history.
- `r`: repeat a previous command in POSIX mode.

History is stored in:

```text
%USERPROFILE%\xsh.history
```

### Editing

- Left/Right: move through the command.
- Home/End: move to beginning/end.
- Backspace/Delete: remove characters.
- Enter: run the command.

Wrapped command lines can be edited across visual rows.

### Tab completion

Press Tab to complete:

- command names;
- file and folder names;
- configured POSIX completions.

Press Tab again to cycle through matches.

POSIX completion built-ins include:

```sh
complete
compgen
compopt
```

---

## Configuration and startup files

### Main configuration

```text
%USERPROFILE%\xsh.ini
```

Default:

```ini
[shell]
mode = cmd

[posix]
strict = false
shebang_auto_detect = true
globbing = true
arrays = true
floating_point_math = true
job_control = true

[posix-mounts]

[cmd]
extensions = true
delayed_expansion = false
exact_cmd_errors = true
inherit_dos_extensions = true
```

To make POSIX mode the default:

```ini
[shell]
mode = posix
```

### Files created automatically

On first launch, `xsh` creates:

- `%USERPROFILE%\xsh.ini`
- `%USERPROFILE%\xsh.history`
- `%USERPROFILE%\.xshrc`
- `%USERPROFILE%\.profile`

Existing files are not overwritten.

`.kshrc` remains optional. If you create it, POSIX mode reads it during
interactive startup.

---

## Help and command discovery

Show the active mode's commands:

```text
help
```

Show help for one command:

```text
help copy
help typeset
```

Use command-local help:

```text
copy /?
typeset /?
```

Compare modes:

```cmd
xsh --cmd /C "help"
xsh --posix /C "help"
```

If a command is not built in, `xsh` searches `PATH` and runs an external
executable when found.

To prefer an external executable over selected built-ins, set
`XSH_OVERRIDE_BUILTINS` to a list of names:

```sh
export XSH_OVERRIDE_BUILTINS="echo,printf"
```

Names may be separated by commas, semicolons, or whitespace. Aliases and shell
functions keep their normal precedence.

---

## Common beginner tasks

### Find the current directory

CMD:

```cmd
cd
```

POSIX:

```sh
pwd
```

### Find text

CMD:

```cmd
findstr /S /I "ERROR" *.log
```

POSIX, with an external grep-like tool:

```sh
grep -in error *.log
```

### Copy a tree

CMD:

```cmd
robocopy source destination /E
```

### Show a program found through `PATH`

POSIX:

```sh
command -v where.exe
where.exe xsh.exe
```

### Stop a command

Press Ctrl+C.

### Return to the previous directory

CMD:

```cmd
pushd C:\Work
popd
```

POSIX:

```sh
pushd /work
popd
```

---

## Troubleshooting

### `%NAME%` prints literally

You are probably in POSIX mode. Use:

```sh
echo "$NAME"
```

Or restart in CMD mode:

```cmd
xsh --cmd
```

### `$NAME` does not expand

You are probably in CMD mode. Use:

```cmd
echo %NAME%
```

Or restart in POSIX mode:

```cmd
xsh --posix
```

### A `FOR` loop fails only inside a batch file

Interactive CMD:

```cmd
for %I in (*.txt) do echo %I
```

Batch file:

```cmd
for %%I in (*.txt) do echo %%I
```

### A changed variable prints the old value

Start with delayed expansion:

```cmd
xsh /V:ON
```

Read it with `!NAME!`.

### A script starts in the wrong mode

Force the mode:

```cmd
xsh --cmd script.cmd
xsh --posix script.sh
```

### An external command is not found

1. Check the active mode.
2. Run:

   ```sh
   echo "$PATH"
   command -v program.exe
   ```

3. Confirm the executable is installed.
4. Add its directory to `PATH`, or call it with a full path.

### A path begins with `/` but points to the wrong place

Run:

```sh
mount
```

Check the `[posix-mounts]` section of `xsh.ini`. Remember that the longest
matching mount wins.

---

## Important Windows differences

`xsh` aims for practical POSIX compatibility on Windows. It is not WSL and it
does not turn Windows into a Unix kernel.

### Path handling

`xsh` translates configured POSIX paths to Windows paths. It supports `/c`,
`/home`, `/usr/bin`, `/bin`, `/usr/local/bin`, and custom mounts.
`C:/Work` is drive-absolute, `C:Work` retains Windows drive-relative behavior,
and `//server/share` is treated as a UNC path. A configured mount takes
precedence when converting a native path back to its logical POSIX name.

External Windows programs receive the original child `PATH` by default. Use
`--posix-env=windows` to convert a colon-separated POSIX `PATH` list into
native Windows paths and semicolon separators for child processes. This does
not change the shell's own `PATH` value.

`--terminal=auto` enables virtual-terminal processing on console output when
available and falls back to native console handling. `--terminal=ansi` and
`--terminal=windows` force either mode; the original console modes are restored
when `xsh` exits.

### Signals and jobs

`xsh` uses console control events, Windows process groups, and Job Objects.
These provide useful `Ctrl+C`, background/foreground, stop/continue, and wait
behavior, but they are not Unix signal masks or Unix sessions.

### `fork()`

Windows does not provide Unix `fork()`. `xsh` uses native Windows processes for
substitution, background work, and jobs.

### Permissions

Windows ACLs remain the real permission system. Unix UID/GID and permission
bits cannot be reproduced exactly.

### Links and locking

`xsh` supports practical Windows link operations and avoids following reparse
points during protected recursive traversal. Windows file sharing and locking
still differ from Unix advisory locking.

### External utilities

Commands outside the `xsh` built-in list must be installed and available in
`PATH`. Their arguments and options are controlled by those applications.

### CMD compatibility details

Standard mode includes native handling for:

- caret escaping and continuation with a trailing `^`;
- chained and grouped commands;
- ordered multi-descriptor redirection;
- batch labels, nested `CALL`, `SHIFT /n`, and `EXIT /B`;
- `FOR /L`, `/D`, `/R`, and `/F`, including `usebackq`;
- qualifier validation for `MORE`, `SORT`, `FIND`, `FINDSTR`, `TREE`,
  `ATTRIB`, and `SUBST`.

Rare localized diagnostic wording and obscure Microsoft utility formatting may
still differ. Use `help command` or `command /?` for the installed syntax.

For exact Unix kernel, controlling-terminal, process-session, device-file, or
permission behavior, use WSL or a native Unix/Linux environment.

---

## Quick-reference command lists

### CMD built-ins

`assoc`, `attrib`, `break`, `call`, `cd`, `chdir`, `choice`, `cls`, `color`,
`copy`, `comp`, `date`, `del`, `dir`, `echo`, `endlocal`, `erase`, `exit`,
`fc`, `find`, `findstr`, `for`, `ftype`, `goto`, `help`, `if`, `label`, `md`,
`mkdir`, `mklink`, `move`, `more`, `path`, `pause`, `popd`, `prompt`, `pushd`,
`rd`, `reg`, `rem`, `ren`, `rename`, `rmdir`, `set`, `setlocal`, `shift`,
`sort`, `start`, `subst`, `taskkill`, `tasklist`, `time`, `title`, `type`,
`tree`, `xcopy`, `robocopy`, `ver`, `verify`, `vol`, `where`.

### POSIX built-ins

Status and navigation:

`:`, `true`, `false`, `exit`, `cd`, `pwd`, `dirs`, `pushd`, `popd`

Variables and types:

`export`, `readonly`, `unset`, `set`, `typeset`, `declare`, `integer`,
`float`, `nameref`, `compound`, `let`, `local`

Conditions and flow:

`test`, `[`, `[[`, `read`, `break`, `continue`, `return`, `shift`, `getopts`

Commands and functions:

`alias`, `unalias`, `type`, `whence`, `command`, `builtin`, `exec`,
`function`, `functions`, `autoload`, `eval`, `enable`

Jobs:

`jobs`, `fg`, `bg`, `wait`, `disown`, `kill`, `suspend`, `times`, `ulimit`,
`coproc`

History and completion:

`history`, `fc`, `r`, `compgen`, `complete`, `compopt`, `bind`

KSH/Bash features:

`discipline`, `enum`, `namespace`, `deprecate`, `mapfile`, `readarray`,
`shopt`, `hash`, `caller`

Paths and scripting:

`mount`, `.`, `source`, `trap`, `sleep`, `time`, `umask`, `logout`

---

## Final beginner checklist

1. Choose CMD or POSIX mode.
2. Learn `cd` and `dir`/`pwd`.
3. Learn how variables look in that mode.
4. Learn one way to save output with `>`.
5. Learn one condition with `IF` or `if`.
6. Learn one loop with `FOR` or `for`.
7. Save repeated commands in a `.cmd` or `.sh` file.
8. Use `help` when unsure.
9. Force the mode in automation.
10. Use `mount` in POSIX mode when a Windows path needs a stable logical name.
