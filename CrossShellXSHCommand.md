# CrossShellXSH Built-In Commands

This file lists every built-in currently registered by `xsh`, grouped by mode.
Use `help` inside `xsh` to display the command list for the active mode.

## Standard CMD mode

| Command | Description |
| :--- | :--- |
| `assoc` | Displays or modifies file extension associations. |
| `attrib` | Displays or changes file attributes. |
| `break` | Performs no operation for CMD compatibility. |
| `call` | Calls a batch program or subroutine. |
| `cd` | Displays or changes the current directory. |
| `chdir` | Displays or changes the current directory. |
| `choice` | Prompts the user to select an option. |
| `cls` | Clears the console screen. |
| `color` | Sets console foreground and background colors. |
| `copy` | Copies files. |
| `comp` | Compares files. |
| `date` | Displays or sets the date. |
| `del` | Deletes files. |
| `dir` | Displays directory contents. |
| `echo` | Displays messages or toggles command echoing. |
| `endlocal` | Ends localized batch environment changes. |
| `erase` | Deletes files. |
| `exit` | Exits the shell or a batch file. |
| `fc` | Compares files and reports differences. |
| `find` | Searches files or standard input for text. |
| `findstr` | Searches files or standard input for strings and patterns. |
| `for` | Runs a command for each item in a set. |
| `ftype` | Displays or modifies file type open commands. |
| `goto` | Jumps batch execution to a label. |
| `help` | Displays CMD command help. |
| `if` | Performs conditional command processing. |
| `label` | Creates, changes, or deletes a volume label. |
| `md` | Creates a directory. |
| `mkdir` | Creates a directory. |
| `mklink` | Creates symbolic links, hard links, or junctions. |
| `move` | Moves files and directories. |
| `more` | Displays output one screen at a time. |
| `path` | Displays or sets the executable search path. |
| `pause` | Pauses batch processing. |
| `popd` | Restores the previous directory. |
| `prompt` | Changes the CMD prompt. |
| `pushd` | Saves the current directory and changes to another path. |
| `rd` | Removes a directory. |
| `reg` | Queries, adds, or deletes Windows Registry data. |
| `rem` | Records a comment in a batch file. |
| `ren` | Renames a file or directory. |
| `rename` | Renames a file or directory. |
| `rmdir` | Removes a directory. |
| `set` | Displays or modifies environment variables. |
| `setlocal` | Localizes environment and command-option changes. |
| `shift` | Shifts batch-file parameters. |
| `sort` | Sorts input lines. |
| `start` | Starts a program or command. |
| `subst` | Associates a path with a drive letter. |
| `taskkill` | Terminates running processes. |
| `tasklist` | Displays running processes. |
| `time` | Displays or sets the time. |
| `title` | Sets the console window title. |
| `type` | Displays text file contents. |
| `tree` | Displays a directory tree. |
| `xcopy` | Copies files and directory trees. |
| `robocopy` | Robustly copies directory trees and files. |
| `ver` | Displays the CrossShell version. |
| `verify` | Enables or disables write verification. |
| `vol` | Displays a volume label and serial number. |
| `where` | Locates files matching a pattern. |

## POSIX mode

| Command | Description |
| :--- | :--- |
| `:` | Does nothing and returns success. |
| `true` | Returns a successful status. |
| `false` | Returns an unsuccessful status. |
| `exit` | Exits the shell with an optional status. |
| `cd` | Changes the working directory. |
| `pwd` | Prints the working directory. |
| `echo` | Writes its arguments. |
| `print` | Writes arguments using KornShell-style behavior. |
| `printf` | Formats and prints data. |
| `export` | Marks variables for export to child processes. |
| `readonly` | Marks variables read-only. |
| `unset` | Unsets variables or functions. |
| `set` | Sets shell options, positional parameters, or displays variables. |
| `typeset` | Declares variables and their attributes. |
| `declare` | Declares variables and their attributes. |
| `integer` | Declares integer variables. |
| `float` | Declares floating-point variables. |
| `nameref` | Declares a name reference to another variable. |
| `compound` | Declares compound variables. |
| `let` | Evaluates arithmetic expressions. |
| `test` | Evaluates a conditional expression. |
| `[` | Evaluates a conditional expression using test syntax. |
| `read` | Reads a line or fields from standard input. |
| `alias` | Defines or displays aliases. |
| `unalias` | Removes aliases. |
| `type` | Describes how a command is resolved. |
| `whence` | Describes how a command is resolved. |
| `command` | Runs a command while bypassing functions. |
| `builtin` | Runs a specified shell built-in. |
| `break` | Exits from a loop. |
| `continue` | Skips to the next loop iteration. |
| `return` | Returns from a function or sourced script. |
| `exec` | Runs a command in place of the shell process flow. |
| `shift` | Shifts positional parameters. |
| `function` | Defines a KornShell-style function. |
| `functions` | Lists shell functions. |
| `autoload` | Registers functions for automatic loading. |
| `local` | Declares function-local variables. |
| `sleep` | Pauses execution for a specified duration. |
| `time` | Times command execution. |
| `compgen` | Generates completion candidates. |
| `discipline` | Registers variable get/set discipline functions. |
| `deprecate` | Marks built-ins as deprecated. |
| `complete` | Defines programmable completion behavior. |
| `compopt` | Modifies completion options. |
| `bind` | Configures command-line key bindings. |
| `enum` | Declares an enumeration. |
| `namespace` | Creates or displays shell namespaces. |
| `coproc` | Runs a command as a coprocess. |
| `[[` | Evaluates an extended conditional expression. |
| `eval` | Re-evaluates arguments as shell commands. |
| `getopts` | Parses positional command options. |
| `hash` | Remembers or displays executable locations. |
| `trap` | Sets commands for signals and shell exit. |
| `ulimit` | Displays or sets process resource limits. |
| `fc` | Lists, edits, or re-executes history entries. |
| `r` | Re-executes the previous or selected history command. |
| `caller` | Displays the current function call stack. |
| `enable` | Enables or disables shell built-ins. |
| `logout` | Exits a login shell. |
| `dirs` | Displays the directory stack. |
| `pushd` | Adds a directory to the stack and changes to it. |
| `popd` | Removes a directory-stack entry and changes to it. |
| `suspend` | Suspends shell execution until resumed. |
| `mapfile` | Reads lines into an indexed array. |
| `readarray` | Reads lines into an indexed array. |
| `.` | Reads and executes commands from a file. |
| `source` | Reads and executes commands from a file. |
| `history` | Displays and modifies command history. |
| `shopt` | Sets Bash-style shell options. |
| `jobs` | Displays active jobs. |
| `fg` | Moves a job to the foreground. |
| `bg` | Continues jobs in the background. |
| `wait` | Waits for jobs to complete. |
| `disown` | Removes jobs from the job table. |
| `kill` | Sends a mapped signal to a process or job. |
| `times` | Displays process CPU times. |
| `umask` | Displays or sets the file-creation mask. |
| `mount` | Displays or adds POSIX-to-Windows path mappings. |
| `help` | Displays POSIX/KSH built-in help. |

## Notes

- The lists are mode-specific. A command's behavior and syntax can differ
  between CMD mode and POSIX mode.
- Run `help` in the active mode for the installed command inventory.
- Run `help command` in POSIX mode for a command's description and syntax.
- In CMD mode, run `command /?` or `help command` for command-specific help.
