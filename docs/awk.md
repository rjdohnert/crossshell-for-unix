# awk

## What it does

Processes input records with pattern/action rules. This utility implements a
limited awk-compatible language; it is not a complete POSIX awk interpreter.

## Usage

```text
awk [options] 'program' [file ...]
awk [options] -f program-file [file ...]
awk [options] -e 'program' [file ...]
```

Use `-` as a file name to read from standard input. If no input files are
specified, awk reads from standard input.

## Rules and execution

A program can contain multiple pattern/action rules, plus `BEGIN` and `END`
blocks:

```awk
BEGIN { print "starting" }
$1 == "WARN" { print $2 }
NR > 2 { print NR, $0 }
END { print "finished" }
```

`BEGIN` blocks run before input is read; `END` blocks run after all input is
processed. For each record, rules are evaluated in source order, and every
matching rule runs. A pattern without an action prints the matching record. An
action without a pattern runs for every record.

Repeated `-e` sources and `-f` files can add more rules and blocks. `print`
outputs a newline; comma-separated print expressions use the output field
separator.

## Options

- `-F fs`, `-Ffs`: set the input field separator (default: whitespace).
- `-O sep`: set the output field separator (default: one space).
- `-f file`: load a program file; may be repeated.
- `-e program`, `--source program`: add inline program source; may be repeated.
- `-v var=value`: set a user variable; may be repeated.
- `-c expression`: filter records with an expression.
- `-p action`: run an action for records that pass the filter.
- `-B action`, `-E action`: specify `BEGIN` and `END` actions.
- `-H`, `--headers`: use the first record as column headers.
- `--csv`, `--tsv`: enable CSV or tab-separated input.
- `-0`, `--null-delimited`: use NUL as the input record delimiter.
- `-i`, `--ignore-case`: use case-insensitive regular-expression matching.
- `-j`, `--json-only`: disable text-field parsing and use object access.
- `-t`, `--text-only`: disable automatic JSON object parsing.
- `--inplace[=extension]`: edit input files in place, optionally keeping a
  backup with the specified extension.
- `-h`, `--help`: display help.
- `-V`, `--version`: display version information.

## Supported fields and expressions

For text records, `$0` is the full record, `$1` through `$n` are fields, and
`NF`, `NR`, and `FNR` provide the field count and record counters. `FILENAME`,
`FS`, and `OFS` are also available. With header mode enabled, fields can be
looked up by header name. JSON input can be accessed with paths such as
`.user.name`.

The evaluator supports common comparisons, boolean operators, regular
expression matching, arithmetic, and selected functions such as `length`,
`substr`, `tolower`, `toupper`, `split`, `match`, and `sprintf`. Language
coverage and edge-case compatibility are limited; validate scripts that rely
on advanced or implementation-specific awk features.
