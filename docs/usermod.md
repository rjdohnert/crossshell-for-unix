# usermod

`usermod` modifies an existing **local Windows user account** using the
Windows NetAPI. It does not modify Active Directory accounts and does not
provide a POSIX-style primary group, UID, login shell, or account-expiration
date.

## Usage

```text
usermod [options] LOGIN
usermod --pipe [options]
COMMAND | usermod --pipe
```

Run account changes from an elevated administrator prompt.

## Options

- `-c`, `--comment COMMENT`: set the account comment.
- `--full-name NAME`: set the display name.
- `-d`, `--home-dir DIR`: set the home-directory path.
- `-m`, `--move-home`: move the existing home directory to the path specified
  by `-d`. Moves must use non-root paths on the same local drive; paths with
  reparse points or protected Windows directories are rejected.
- `-g`, `--gid`, `--group GROUP`: ensure membership in a local group. Windows
  local accounts do not have a POSIX-style primary group.
- `-G`, `--groups GROUPS`: set direct local-group memberships. Use a
  comma-separated list; `-G ""` clears optional memberships while retaining
  the built-in Users group.
- `-a`, `--append`: add the groups from `-G` without removing current
  memberships.
- `-l`, `--login NEW_LOGIN`: rename the local account.
- `-L`, `--lock`: disable the account.
- `-U`, `--unlock`: re-enable the account.
- `-f`, `--force-password-change`: require a password change at next logon.
- `--never-expires`: set the password-never-expires flag.
- `--expires`: clear the password-never-expires flag.
- `--stdin-password`: read a password from the hidden console prompt, or one
  redirected UTF-8 line. Cleartext `-p` and `--password` arguments are rejected
  to avoid exposing passwords in process listings.
- `--pipe`: read bounded, UTF-8 batch records from standard input.
- `-v`, `--verbose`: print additional progress information.
- `-h`, `--help`, `/?`: display help.
- `--version`: display version information.

`--append` requires `-G` in command-line mode. An empty `-G ""` means no
optional groups are requested. Group names in command-line lists are separated
by commas.

## Batch input

Each nonblank line has this form:

```text
LOGIN:key=value,key=value
```

Supported keys are `comment`, `fullname`, `homedir`, `pass`, `groups`, `group`,
`lock`, `login`, `movehome`, `mustchange`, and `neverexpires`. Group names in
the `groups` value are separated by semicolons. Commas delimit fields and
cannot be included in a field value. Values are trimmed except for password
values. Each record is limited to 64 KiB; duplicate keys, unknown keys,
malformed UTF-8, and invalid boolean values are rejected. Batch records are
processed independently, and the command returns a nonzero status if any
record fails. Batch `pass=` values are cleartext, so protect the input source
and its transport.

## Examples

```powershell
usermod -c "Contractor account" jsmith
usermod -d "D:\Profiles\jsmith" -m jsmith
usermod -a -G "Remote Desktop Users" jsmith
usermod -L jsmith
usermod --stdin-password jsmith
@'
jsmith:lock=true,comment=Suspended
'@ | usermod --pipe
```

## Exit status

- `0`: all requested changes succeeded.
- `1`: an account modification failed.
- `2`: invalid command-line or batch-record input.
- `4`: standard-input setup or read failed in batch mode.
