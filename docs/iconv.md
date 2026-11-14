# iconv

`iconv` converts text between Windows code pages, UTF-8, UTF-16, and UTF-32.
The implementation is split into option parsing, encoding conversion, output
reporting, and application modules.

## Usage

```text
iconv [OPTIONS] [FILE...]
```

With no file, input is read from standard input. A file named `-` also selects
standard input. Converted bytes from multiple files are concatenated. `-o`
selects a binary output file.

## Options

- `-f`, `--from-code ENCODING`: source encoding (default `UTF-8`).
- `-t`, `--to-code ENCODING`: destination encoding (default `UTF-8`).
- `-o`, `--output FILE`: write converted bytes to a file.
- `-c`: discard malformed UTF Unicode sequences and unrepresentable output
  characters.
- `-s`, `--silent`: suppress diagnostics.
- `-l`, `--list`: list supported names.
- `--json`, `--csv`, `--table`: emit structured output. Converted bytes are
  represented as base64 (`data_base64`) with the canonical destination
  encoding in a separate field.
- `--pipe COMMAND`: write output to a command and return its exit status.
- `--`: stop option parsing.

Encoding aliases include `UTF-8`, `UTF-8-BOM`, `UTF-16`, `UTF-16LE`,
`UTF-16BE`, `UTF-32`, `UTF-32LE`, `UTF-32BE`, `UTF-7`, `ASCII`,
`ISO-8859-1`, `Windows-1252`, and valid Windows code-page numbers (also written
as `CP<number>`). `UTF-16` and `UTF-32` input detect a byte-order mark and
otherwise use big-endian order; output uses little-endian order and includes a
byte-order mark. Endian-specific encodings do not add a mark.

Encoding suffixes `//IGNORE` and `//TRANSLIT` are accepted. `//TRANSLIT` uses
Windows best-fit conversion where available. Non-Unicode code-page behavior is
subject to the Windows conversion APIs.

## Build

Run `src\iconv\build.ps1`; the normal build installs `iconv.exe` to `bin\`.
