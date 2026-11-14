# head

## What it does

Prints the beginning of each input file or standard input. By default, it
prints the first 10 lines. Line and byte limits are streamed; the complete
selected output is not buffered in memory.

## Usage

```text
head [options] [file ...]
```

Use `-` for standard input. When no files are given, standard input is used.
With multiple files, each result has a file-name header unless `-q` is used;
`-v` always enables headers.

## Options

- `-n N`, `--lines N`, `--lines=N`: print the first `N` lines.
- `-N`: traditional shorthand for `-n N`.
- `-c N`, `--bytes N`, `--bytes=N`: print the first `N` bytes.
- `-q`, `--quiet`: suppress file-name headers.
- `-v`, `--verbose`: always print file-name headers.
- `--json`: emit a JSON object with the selected content in its `output` string.
- `--csv`: emit a CSV header and one properly quoted `output` field.
- `--table`: emit the selected content beneath an `OUTPUT` heading.
- `--pipe COMMAND`: stream the formatted output to a non-empty `COMMAND`.
- `--`: stop option parsing.
- `-h`, `--help`: display help.
- `-V`, `--version`: display version information.

JSON output preserves valid UTF-8. Invalid UTF-8 bytes are escaped so that the
result remains valid JSON. CSV output quotes the complete selected content and
doubles embedded quote characters.

## Exit status and errors

- `0`: input was processed and output completed successfully.
- `1`: an input, output, or pipe error occurred; or the pipe command exited
  unsuccessfully.
- Invalid option arguments are reported and return a nonzero status.
