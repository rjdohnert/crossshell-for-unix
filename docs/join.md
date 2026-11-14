# join

## What it does
Joins records from two files by a common key field. Both inputs are read into
memory; input order is preserved and does not need to be sorted. Duplicate
keys produce all matching record combinations. Runtime is proportional to the
input sizes plus the number of matches.

## Usage
`join [OPTION]... FILE1 FILE2`

## Options
- `-1 FIELD`: join field in `FILE1` (1-based)
- `-2 FIELD`: join field in `FILE2` (1-based)
- `-j FIELD`: use the same join field in both files
- `-t CHAR`: field delimiter character
- `-a FILENO`: include unpairable lines from file `1` or `2`
- `-v FILENO`: output only unpairable lines from file `1` or `2`
- `--json`, `--csv`, `--table`: wrap the complete output in the selected format
- `--pipe COMMAND`: send the formatted output to a command
- `-h`, `--help`: show help text
- `-V`, `--version`: show version information
- `-`: read one input from standard input (it may be used only once)

For delimited input, `-t` treats the delimiter as a literal character; it does
not implement quoted CSV parsing. JSON and CSV output contain the joined text
as one field.

## UNIX origin
Standard Unix relational join utility.
