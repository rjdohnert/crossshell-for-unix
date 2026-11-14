# hostmap

`hostmap` reports Windows system, processor, memory, and network adapter
information. It does not edit the hosts file or change network configuration.

## Usage

```text
hostmap [OPTIONS]
```

By default, all sections are collected. Specify one or more section options to
limit collection.

## Sections

- `-s`, `--sys`: computer name, DNS names, Windows product/version/build,
  boot time, and uptime.
- `-c`, `--cpu`: processor model, architecture, processor packages, physical
  cores, logical processors, and page size.
- `-m`, `--mem`: physical memory and page-file totals, available amounts, and
  memory load. Byte counts are reported as raw bytes in structured formats.
- `-n`, `--net`: adapters, status, MAC addresses, IPv4/IPv6 addresses, gateways,
  and DNS servers.
- `-a`, `--all`: explicitly select all sections.

## Output

- Default: readable section/key/value text.
- `--json`: JSON containing only the selected sections. Unavailable sections
  are represented as `null`; unavailable processor topology values are also
  `null`.
- `--csv`: CSV with `section,key,value` columns.
- `--table`: tab-separated section/key/value output with embedded control
  characters escaped.
- `--pipe COMMAND`: send the selected output to a command and report its exit
  status.

Collection errors are written to standard error. Available data is still
reported, but the command exits nonzero if any requested collection or output
operation fails.

## Other options

- `-h`, `--help`: display usage.
- `-V`, `--version`: display version information.
- `--`: stop option parsing.

## Examples

```powershell
hostmap
hostmap --cpu --json
hostmap --net --csv
hostmap --all --pipe "more"
```

Host and network reports can contain identifying information, including
computer names, adapter MAC addresses, IP addresses, and DNS configuration.
Review the output before sharing it.
