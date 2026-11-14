# install

`install` copies selected files and directory trees with filters, retries,
optional mirroring, and worker threads.

## Usage

```text
install [options] <source> <destination> [pattern ...]
```

Source and destination must be separate, non-nested directory trees. This
prevents a recursive copy from consuming its own output and prevents a purge
from deleting source data. Symbolic-link entries are reported and skipped.

## Copy and directory options

- `-s`, `--subdirs`: copy non-empty subdirectories.
- `-e`, `--all-subdirs`: copy all subdirectories, including empty ones.
- `-m`, `--mirror`: copy all subdirectories and purge destination extras.
- `--purge`: remove destination entries absent from the source.
- `-l N`, `--level N`: limit depth; `0` copies only the source root.
- `--move-files`: remove source files after successful copies.
- `--move-all`: also remove empty source directories after copying. Directories
  containing skipped or failed files remain.
- `--create-zero`: create zero-length destination files and retain source
  files. This option cannot be combined with move options.

## Filtering and reliability

- `--exclude-changed`, `--exclude-newer`, `--exclude-older`: filter using file
  size and modification time.
- `--exclude-files PATTERN`, `--exclude-dirs PATTERN`: exclude matching names.
- `--max-size N`, `--min-size N`: filter by bytes.
- `-r N`, `--retries N`: retries after a failed copy (0–100; default 3).
- `-w N`, `--wait N`: retry delay in seconds (0–3600; default 5).
- `-j N`, `-t N`, `--threads N`: worker count (1–64; default 1).

## Output options

- `-n`, `-L`, `--dry-run`: report planned work without creating, copying,
  moving, or deleting files. Planned bytes are reported separately from copied
  bytes.
- `-v`, `--verbose`: include skipped and identical files.
- `--no-file-list`, `--no-dir-list`, `--no-header`, `--no-summary`: suppress
  selected output.
- `-h`, `--help`; `-V`, `--version`: show help or version.

## Exit status

The result is a bitmap: `1` copied files/directories, `2` destination extras
detected, `4` a copied file failed size verification, `8` copy or cleanup
failure, and `16` invalid parameters or fatal source/destination errors.
`--create-zero` reports zero copied bytes because destination files are empty.

## Build

Run `src\install\build.ps1`; the normal build installs `install.exe` to `bin\`.
