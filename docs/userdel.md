# userdel

`userdel` deletes a local Windows user account. Run it from an elevated
administrator prompt. It resolves names against the local computer and uses the
account SID for Windows profile operations; a same-named domain account is not
selected.

## Usage

```text
userdel [OPTIONS] LOGIN
userdel --pipe [OPTIONS]
```

| Option | Behavior |
| --- | --- |
| `-f`, `--force` | Log off local sessions and terminate processes owned by the account. Failure to enumerate, verify, or terminate a matching process aborts deletion. |
| `-r`, `--remove` | Remove the Windows profile and configured home directory after deleting the account. |
| `--pipe` | Read one username or comma-separated usernames per input line. |
| `-v`, `--verbose` | Show deletion and cleanup progress. |
| `-h`, `--help`, `/?` | Show help. |
| `-V`, `--version` | Show version. |

Deleting the account is attempted before profile cleanup. If account deletion
succeeds but profile or home-directory cleanup fails, the command returns an
error and reports that the account was already removed. Without `-r`, the
profile and home directory are retained.

Home-directory cleanup uses the path recorded in the local account, not a path
constructed from the supplied username. It rejects drive roots, Windows/system
directories, path traversal, UNC paths, and reparse points. Profile cleanup
uses the Windows profile API and the local account SID. The account running
`userdel` cannot be deleted by this tool.

Recursive home cleanup pins the path's parent directories and opens entries
without following reparse points, so a reparse point introduced after the
pre-deletion scan is rejected during deletion as well. Forced process cleanup
uses Windows session process ownership and verifies each matching process token;
inspection or termination failures are reported rather than silently skipped.

`-R` / `--root` and `-Z` / `--selinux-user` are rejected because their Unix
semantics do not apply to Windows profiles.

## Batch input

Each non-empty, non-comment line contains either one username or a
comma-separated list:

```text
alice
bob,carol
```

Colon-delimited records are rejected. Input must be UTF-8; a UTF-8 BOM on the
first line is accepted. Lines are limited to 64 KiB. Invalid input and failed
deletions produce a nonzero exit status, while the pipeline continues with
other valid entries.

## Exit status

- `0`: all requested operations succeeded
- `1`: local account not found
- `2`: invalid syntax, account name, or unsafe home path
- `4`: access/API failure or profile cleanup failure

## Build and installation

```powershell
.\src\userdel\build.ps1
```

The normal build scripts install `userdel.exe` into the repository's `bin\`
directory. The installer build checks for `bin\userdel.exe` before packaging.
