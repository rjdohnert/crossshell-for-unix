# cc

`cc` is a Windows-native compiler driver that locates and launches an installed
Clang or GCC compiler. It is a wrapper, not a compiler: compiler options and
source files are forwarded to the selected backend.

## Usage

```text
cc [wrapper-options] [compiler-options] [files...]
```

## Wrapper options

- `--cc-compiler=auto|clang|gcc`: choose the backend. `auto` is the default;
  it searches for Clang first, then GCC.
- `--cc-use-path=PATH`: launch the compiler at this exact path instead of
  searching for a backend. This takes precedence over `--cc-compiler`.
- `--cc-show-path`: print the resolved compiler executable and exit.
- `--cc-dry-run`: print the resolved compiler and quoted command line without
  launching it.
- `--cc-verbose`: print backend diagnostics and the command line being run.
- `--cc-help`, `-help`: show the wrapper help.
- `--cc-version`: show the wrapper version.

Arguments not recognized as wrapper options are passed to the compiler. This
includes normal compiler options such as `-Wall`, `-O2`, `-I`, `-L`, `-c`, and
`-o`.

## Compiler discovery

The wrapper searches `PATH` first. If that fails, it checks backend-specific
environment variables and standard installation locations:

- Clang environment variables: `LLVM_HOME`, `CLANG_HOME`, `LLVM_PATH`.
- GCC environment variables: `MINGW_HOME`, `GCC_HOME`, `MSYS2_HOME`.
- LLVM registry install paths in HKLM and HKCU, including the 32-bit registry
  view.
- Visual Studio 2022 LLVM, standalone LLVM, and common MSYS2, WinLibs, MinGW,
  TDM-GCC, Scoop, and Chocolatey locations.

If no compiler can be found, provide `--cc-use-path=PATH` or install a
supported compiler. When `--cc-compiler=auto` is selected, GCC is tried only
after Clang discovery fails.

## Execution

The wrapper starts the compiler as a Windows process, forwards its standard
input/output/error handles, and returns its exit status. Arguments are quoted
for Windows process creation. For command lines longer than 32,000 characters,
compiler arguments are written to a temporary response file.

## Examples

```text
cc main.c -o main.exe
cc --cc-compiler=gcc -O2 -Wall app.c -o app.exe
cc --cc-show-path
cc --cc-use-path="C:\LLVM\bin\clang.exe" --cc-dry-run -c module.c
```

## Build

Both build scripts install `cc.exe` into `bin` by default:

```text
src\cc\build.bat
src\cc\build.bat clean
src\cc\build.bat --no-install

src\cc\build.ps1
src\cc\build.ps1 -Compiler clang
src\cc\build.ps1 -Compiler cl -NoInstall
src\cc\build.ps1 -Clean
```

The batch script automatically selects `clang`, `cl.exe`, or `gcc` from `PATH`.
The PowerShell script supports `-Compiler auto|clang|cl|gcc`; `auto` uses the
same preference order.
