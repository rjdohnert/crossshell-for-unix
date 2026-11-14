# groups

`groups` lists the local and global group memberships returned by the Windows
account-management APIs. With no username, it queries the current Windows user
when standard input is a terminal. It does not enumerate every group on the
computer.

## Usage

```text
groups [OPTIONS] [USERNAME...]
groups [OPTIONS] -
groups [OPTIONS] < users.txt
```

| Option | Description |
| --- | --- |
| `-d`, `--delimiter DELIM` | Separate group entries with `DELIM`; default is one space. `\n` and `\t` produce a newline or tab. |
| `-s`, `--sid` | Display each group's SID; a failed SID lookup is reported rather than silently omitted. |
| `-t`, `--type` | Append `[Local]` or `[Global]` to each group name. |
| `-q`, `--quiet` | Suppress informational diagnostics; membership results are still printed. |
| `-v`, `--verbose` | Display query progress on standard error. |
| `-h`, `--help`, `/?`, `-?` | Display help. |
| `-V`, `--version` | Display version information. |
| `--` | Treat remaining arguments as usernames, including names beginning with `-`. |
| `-` | Explicitly read UTF-8 usernames from standard input. |

Multiple usernames may be queried. When no username is specified and standard
input is redirected, one username is read from each nonblank input record.
Records may also contain a comma-, semicolon-, or tab-delimited username as
their first field. That field supports CSV quoting with doubled quotes. Blank
lines and lines whose first non-whitespace character is `#` are ignored. A
UTF-8 BOM is accepted. Records are limited to 64 KiB; invalid UTF-8, NULs, and
malformed quoted usernames are rejected.

Local group results include indirect local memberships. Group names are sorted
case-insensitively; same-named local and global groups remain distinct.
`--quiet` does not suppress the membership data itself.

## Exit status

- `0`: all requested queries succeeded.
- `1`: a requested user does not exist.
- `2`: invalid command-line arguments or input records.
- `4`: Windows account-management, SID lookup, or input/output failure.

## Examples

```powershell
groups
groups DOMAIN\User -s -t
groups -d "\n" Administrator
Get-Content .\users.txt | .\groups.exe -v
```

## Build

Build on Windows with `src\groups\build.ps1`. The normal build copies
`groups.exe` into `bin\`, where the installer collects it.
