# getent

`getent` reads entries from Windows-backed account, host, service, protocol, and
network sources and writes them in NSS-style record formats.

## Databases

- `passwd`: local Windows users. UID is the final subauthority of the user's SID;
  GID is the account's Windows primary-group field. The home field uses the
  configured Windows home directory, and the shell field is empty because Windows
  has no POSIX login-shell field.
- `group`: local Windows groups. GID is the final subauthority of the group's SID;
  members are returned by the local-group membership API.
- `hosts`: entries from the Windows `hosts` file, followed by DNS resolution when
  a requested name is not present in that file. Enumeration lists static file
  entries only because DNS records cannot be enumerated.
- `services`: entries from `%SystemRoot%\System32\drivers\etc\services`.
- `protocols`: entries from `%SystemRoot%\System32\drivers\etc\protocol`.
- `networks`: entries from the optional `networks` file and subnet addresses
  calculated from network-adapter addresses and prefix lengths.

## Usage

```text
getent [OPTIONS] DATABASE [KEY...]
```

With no keys, the selected database is enumerated. Database and key matching is
case-insensitive. Multiple keys are processed in order. A key may be a database
name, alias, or numeric ID where applicable. `services` accepts service names,
aliases, `port/protocol`, and port alone. `protocols` includes aliases in lookup.

`-` reads whitespace-separated keys from standard input at that position in the
query list. Standard input is not read implicitly. `--` allows later keys to
begin with `-`.

Options:

- `-h`, `--help`: show help.
- `-v`, `-V`, `--version`: show version information.

Passwd and group output uses colon-delimited fields. Colons, backslashes,
commas, and control bytes embedded in fields are represented as `\xHH` escapes
so Windows paths and member names cannot corrupt the record structure. Windows
UID/GID values are Windows SID identifiers, not portable Unix account IDs.

Exit status is `0` for successful enumeration or matches, `2` if any requested
key is not found, `3` for an operating-system, input, or output error, and `1`
for command-line errors or an unknown database.