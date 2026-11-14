# fold

Wrap input lines to a specified width. This CrossShell implementation is a
Windows-only executable.

## Usage

```text
fold [OPTIONS] [FILE...]
```

With no file, `fold` reads standard input. A file named `-` also selects
standard input.

## Options

- `-b`, `--bytes`: wrap by bytes rather than display columns.
- `-s`, `--spaces`: prefer the last space or tab before the width limit.
- `-w WIDTH`, `--width WIDTH`: set a positive line width (default: 80).
- `--json`: emit a JSON array of folded line records.
- `--csv`: emit a CSV column named `line`.
- `--table`: emit folded lines with a table header.
- `--pipe COMMAND`: send formatted output to a command run by the Windows
  command processor. Only use commands you trust.
- `-h`, `--help`: show help.
- `-V`, `--version`: show version.

Column mode handles UTF-8 characters, combining marks, wide East Asian
characters, tabs, backspaces, and carriage returns. Byte mode counts each
input byte and may split a multibyte character.

Build and install with `build.ps1` or `build.bat`; both install `fold.exe` into
the repository's `bin` directory by default. Pass `noinstall` to build without
installing, or `clean` to remove local build outputs.

## License

BSD 3-Clause License. Copyright (c) 2026, Roberto J Dohnert. All rights
reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.
3. Neither the name of the copyright holder nor the names of its contributors
   may be used to endorse or promote products derived from this software
   without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
POSSIBILITY OF SUCH DAMAGE.
