# hostid

Print a stable 32-bit host identifier as eight lowercase hexadecimal digits.
On Windows, the identifier is an FNV-1a hash of the machine's `MachineGuid`.
If that value is unavailable, the computer name is used as a fallback. The
identifier can therefore change if Windows is reinstalled or the fallback
computer name changes.

Because the value is derived from a machine-specific identifier, treat it as
potentially identifying when sharing output. The 32-bit hash is not guaranteed
unique and is not suitable for authentication, access control, or other
security-sensitive uses.

## Usage

```text
hostid [OPTIONS]
```

## Options

- `--json`: emit a JSON object.
- `--csv`: emit a CSV record.
- `--table`: emit a one-column table.
- `--pipe COMMAND`: send output to a command and report its exit status.
- `-h`, `--help`: display usage.
- `-V`, `--version`: display version information.

The command returns a nonzero status if it cannot obtain an identity, write its
output, or successfully finish the requested pipe command.

## Examples

```powershell
hostid
hostid --json
hostid --pipe "more"
```

## UNIX origin
A traditional Unix system-information utility from early BSD and System V systems.
