# cmp

## What it does
Compares two binary files and reports the first difference. Either input may
be `-` to read standard input; standard input cannot be used for both operands.
Exit status is `0` for identical inputs, `1` when they differ, and `2` for
invalid arguments, open failures, or read errors.

## Options
- `-b`, `--print-bytes`: include the differing byte values
- `-i`, `--ignore-initial SKIP`: skip the same number of bytes in both inputs
- `-i`, `--ignore-initial SKIP1:SKIP2`: skip independent byte counts
- `-l`, `--verbose`: report every differing byte
- `-n`, `--bytes LIMIT`: compare at most this many bytes; `k`, `m`, and `g`
  suffixes are powers of 1024
- `-s`, `-q`, `--silent`, `--quiet`: suppress normal difference output
- `--`: treat subsequent arguments as file names, including names beginning
  with `-`
- `-h`, `--help`: show help text
- `-v`, `-V`, `--version`: show version information

## UNIX origin
A standard Unix file-comparison utility from early BSD and System V releases.
