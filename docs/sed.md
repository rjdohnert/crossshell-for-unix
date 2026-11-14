# sed

## What it does

Edits input records with a limited sed-compatible script language. It supports
regular-expression substitutions, line deletion and printing, quit, address
selection, and JSON property updates. It is not a complete POSIX sed
implementation.

## Usage

```text
sed [options] 'script' [file ...]
sed [options] -e 'script' [file ...]
sed [options] -f script-file [file ...]
```

With no input files, sed reads standard input. Multiple `-e` and `-f` scripts
are applied in argument order. Use `-` as a file name to read standard input.

## Commands

- `s/regexp/replacement/flags`: replace the first match; `g` replaces all
  matches, `i` ignores case, and `p` prints the record when a substitution
  occurs. Other delimiters, such as `s#old#new#g`, are accepted.
- `d`: delete the current record.
- `p`: print the current record.
- `q`: stop reading input.
- `set .path = value`: set or add a property on a JSON record.
- `del .path`, `unset .path`: delete a property from a JSON record.

Commands may be selected by a line number, line range, regular expression, or
JSON predicate:

```sed
3d
1,5s/foo/bar/g
/ERROR/d
.status >= 500:d
.env == "prod":set .debug = false
```

Unless `-n` is used, each record is printed automatically unless deleted.
`p` may therefore print a record in addition to the automatic output.

## Options

- `-e script`: add a script; may be repeated.
- `-f file`: read a script from a file; may be repeated.
- `-n`, `--quiet`: suppress automatic printing.
- `-E`, `-r`, `--regexp-extended`: use extended regular expressions. Basic
  regular expressions are the default.
- `-i[SUFFIX]`, `--in-place[=SUFFIX]`: edit files in place; an optional suffix
  creates a backup (for example, `-i.bak`). In-place writes use a temporary
  file and replace the original only after processing succeeds.
- `--follow-symlinks`: edit a symlink target when using in-place mode. By
  default, in-place editing refuses symlinks.
- `-s`, `--separate`: restart line addressing for each input file. Without
  this option, line numbers continue across files.
- `-u`, `--unbuffered`: flush output after each record.
- `-0`, `--null-data`: use NUL-delimited input and output records.
- `-j`, `--json-only`: skip records that are not JSON objects or arrays.
- `-t`, `--text-only`: disable JSON auto-detection.
- `--registry KEY`, `--wmi QUERY[|NAMESPACE]`: read Windows registry or WMI
  data as JSON records.
- `-h`, `--help`: display help.
- `-V`, `--version`: display version information.

Options `-b`, `--posix`, `--sandbox`, and `--debug` are not currently supported
and return an error rather than being silently ignored.

## Compatibility notes

Invalid commands and invalid static regular expressions are reported as errors
with exit status `2`. The implementation does not include the full sed command
language; scripts using hold space, branching, labels, transliteration, or
multi-line commands are not supported.
