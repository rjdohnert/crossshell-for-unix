# id

Displays the current Windows process token's user SID, primary-group SID, and
group SIDs, or queries a named local/domain account.

## Usage

```text
id [OPTIONS] [USER]
```

Windows identities are SIDs rather than Unix numeric IDs. For the current
process, the primary group and enabled token group list come from the access
token. For a named account, group membership and the primary-group RID are
queried from Windows account-management APIs. Lookup/API failures are reported
instead of being presented as an unknown or empty identity.

## Options

- `-u`, `--user`: print only the user SID.
- `-g`, `--group`: print only the primary-group SID.
- `-G`, `--groups`: print group SIDs.
- `-n`, `--name`: print account/group names with `-u`, `-g`, or `-G`.
- `-r`, `--real`: compatibility flag. Windows does not expose a distinct real
  ID in the process token, so the same identity is reported.
- `--json`, `--csv`, `--table`: format the output.
- `--pipe COMMAND`: send UTF-8 output to a command and return its status.
- `--`: stop option parsing.

## Build

Run `src\id\build.ps1`; the normal build installs `id.exe` to `bin\`.
