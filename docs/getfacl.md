# getfacl

`getfacl` inspects Windows file and directory discretionary access-control
lists (DACLs). It uses the native Windows security descriptor APIs and prints a
POSIX-like permission summary alongside the full Windows ACE type, flags,
access mask, trustee SID, and raw ACE bytes. The `rwx` triplet is only a
summary; it does not represent every Windows permission.

Windows DACL inheritance is not a POSIX default ACL. A null or absent DACL
grants access through the DACL, while a present but empty DACL denies access.
The output distinguishes these cases and does not silently omit ACE types that
cannot be represented as POSIX permissions.

## Usage

```text
getfacl [OPTIONS] FILE...
getfacl - < paths.txt
```

Paths provided on the command line use the Unicode Windows command line.
Standard-input paths must be UTF-8, one path per line, and are limited to
128 KiB per line.

## Options

- `-a`, `--access`: display all DACL entries (default).
- `-d`, `--default`: display only ACEs marked to inherit to child files or
  directories. This is not a POSIX default ACL.
- `-c`, `--omit-header`: omit file, owner, group, and tabular column headers.
- `-n`, `--numeric`: print numeric SIDs while retaining correct user/group
  classification.
- `-s`, `--skip-base`: skip DACLs containing only simple allow ACEs for the
  owner, group, or Everyone SID.
- `-R`, `--recursive`: inspect the target and its descendants.
- `-L`, `--logical`: follow directory symlinks during recursion and inspect
  symlink targets.
- `-P`, `--physical`: do not recurse into directory symlinks; inspect the link
  itself. This is the default.
- `-t`, `--tabular`: display tab-separated ACE columns.
- `-`: read UTF-8 file paths from standard input.
- `-h`, `--help`, `/?`: display help.
- `-v`, `-V`, `--version`: display version information.

## Examples

```powershell
getfacl C:\Projects\report.txt
getfacl -R -n C:\Projects
getfacl -d C:\Projects
Get-Content .\paths.txt | getfacl -
```

The tool is read-only. Access failures and incomplete directory traversal are
reported with a nonzero exit status.
