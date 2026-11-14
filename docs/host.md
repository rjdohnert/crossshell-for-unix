# host

Resolve DNS names and addresses using the Windows DNS Client API.

## Usage

```text
host [options] name [server]
```

By default, host queries A and AAAA records for a name, or a PTR record when
the target is an IPv4 or IPv6 address.

## Options

- `-t TYPE`, `--type TYPE`: query A, AAAA, CNAME, MX, NS, PTR, or TXT.
  Multiple comma-separated types are supported, for example `--type=A,AAAA`.
- `-a`, `--all`: query all supported record types. For an IP address, this
  performs a PTR lookup.
- `-s IPv4`, `--server IPv4`, or the optional positional `SERVER`: use the
  specified IPv4 DNS server. IPv6 DNS server addresses are not supported.
- `--json`, `--csv`, `--table`: select structured output. Standard text is the
  default.
- `--pipe COMMAND`: send the selected output to a command. A nonzero command
  status is reported as a host failure.
- `--`: stop option parsing.
- `-h`, `--help`: display usage.
- `-v`, `-V`, `--version`: display version information.

The program returns a nonzero status for invalid arguments, DNS lookup failures,
output errors, or unsuccessful pipe commands. JSON strings are escaped, CSV
fields are quoted and escaped, and table fields encode tabs and line breaks.

## Examples

```powershell
host example.com
host 127.0.0.1
host -t MX example.com
host --type=A,AAAA example.com 8.8.8.8
host --json example.com
```
