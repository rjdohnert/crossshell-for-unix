# useradd

`useradd` creates local Windows user accounts. It uses Windows account SIDs and
local groups; it cannot assign Unix UIDs/GIDs, login shells, or Unix system
account semantics.

## Usage

```text
useradd [OPTIONS] LOGIN
useradd --pipe [OPTIONS]
```

Run from an elevated administrator prompt. An enabled account requires a
password. `--stdin-password` reads one from a hidden console prompt or from
redirected UTF-8 standard input. Passwords passed with `-p` or
`--password` are rejected so they are not exposed in process listings or
command history.

## Options

| Option | Behavior |
| --- | --- |
| `-c`, `--comment TEXT` | Set the account comment. |
| `--full-name NAME` | Set the account full name. |
| `-d`, `--home-dir PATH` | Set an absolute local-drive home path. |
| `-e`, `--expiredate YYYY-MM-DD\|NEVER` | Set account expiration. |
| `-f`, `--force-password-change` | Require a password change at next logon. |
| `-g`, `--group GROUP` | Add the account to a local group in addition to `Users`. |
| `-G`, `--groups GROUPS` | Add membership in comma-separated local groups. |
| `-k`, `--skel DIRECTORY` | Copy regular files/directories from an absolute local skeleton path. |
| `-m`, `--create-home` | Create the home directory (default). |
| `-M`, `--no-create-home` | Do not create the home directory. |
| `-N`, `--no-user-group` | Do not create a same-name local group (default). |
| `-U`, `--user-group` | Create a same-name local group and add the user to it. |
| `--disabled` | Create the account disabled. |
| `--never-expires` | Set the password to never expire. |
| `--stdin-password` | Read the password from standard input. |
| `--pipe` | Create accounts from colon-delimited records on standard input. |
| `-v`, `--verbose` | Display progress without printing passwords. |
| `-h`, `--help`, `/?` | Show help. |
| `--version` | Show version. |

The default home directory is `C:\Users\LOGIN`. New home directories receive a
protected ACL granting full access only to the account, Administrators, and
SYSTEM. If group or home setup fails, `useradd` reports the failure and attempts
to remove the account and any resources it created. Accounts remain disabled
until provisioning succeeds.

Windows local accounts do not have Unix primary groups. The `-g` option adds
another local-group membership; all accounts are also added to `Users`.
Unsupported Unix-oriented options (`--gid`, `--uid`, `--shell`, and `--system`)
are rejected rather than ignored.

## Batch input

Each non-empty, non-comment line has this format:

```text
username:password:[comment]:[group1,group2]
```

Fields may be enclosed in double quotes. A double quote inside a quoted field
is escaped by writing it twice. UTF-8 is required; a UTF-8 BOM on the first
line is accepted. Records are limited to 64 KiB. Passwords in this format are
plaintext, so use `--pipe` only with a protected input source. Failed or
malformed records produce a nonzero process exit status.

## Build and installation

Build with the normal install step:

```powershell
.\src\useradd\build.ps1
```

The build scripts copy `useradd.exe` to the repository's `bin\` directory.
The installer build requires `bin\useradd.exe` and packages it with the other
executables.
