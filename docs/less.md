# less

## What it does
Displays file contents in a pager with forward/backward navigation and search.
Interactive paging buffers the selected input in memory. When output is
redirected, input is copied through without buffering.

## Options
- `-N`: show line numbers
- `-q`: suppress the search-failure alert
- `-h`, `--help`: show help text
- `-V`, `--version`: show version information

Interactive controls include `j`/`k`, page up/down, `g`/`G`, `/` and `?` for
forward/backward search, and `n`/`N` to repeat the search. Unrecognized control
characters during interactive display are rendered visibly rather than passed
through as terminal escape sequences. Missing or unreadable files produce an error
status.

## UNIX origin
A classic Unix pager utility that became widely used on BSD and System V systems.
