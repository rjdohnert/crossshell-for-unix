# kgdb

## Overview
`kgdb` is a diagnostic inspection utility for Windows and compatible GDB Remote
Serial Protocol (RSP) endpoints. It can inspect local module inventories and
read Windows dump headers; it is not a substitute for a platform-specific live
kernel debugger.

It connects to configured RSP endpoints over TCP or Hyper-V named pipes and
reads Windows 64-bit crash dumps (`MEMORY.DMP` and minidumps). The local mode
captures this process's user-mode registers and separately enumerates kernel
modules when permitted; it does not capture live kernel CPU registers.
Full-dump support currently reads the dump header and BugCheck parameters; it
does not parse the full dump's memory map or module list. Minidump exception
records are reported separately and are not treated as BugCheck records.

Remote RSP packets are checksum-validated, support ACK/NACK and no-ack mode,
and are reassembled across fragmented reads. TCP connection establishment has
a three-second deadline after DNS resolution. Remote library XML is fetched in
1 KiB qXfer pages with a 4 MiB total limit.

BSD vmcore support currently validates ELF64 x86_64/AArch64 core metadata and
reports load/note segment counts only. Register, module, and memory inspection
from BSD core files are not implemented.

---

## Command Line Usage
```
kgdb [OPTIONS] [DUMP_FILE]
```

### Options
- `--local`: Capture the current process's registers and enumerate local kernel modules when permitted.
- `--remote-win <HOST:PORT>`: Connect to a remote Windows kernel via KDNET or GDB RSP.
- `--azure <ENDPOINT>`: Connect to an Azure VM kernel debugging stub (e.g. `20.12.55.10:1234`).
- `--bsd [<TARGET> | <VMCORE>]`: Connect to a FreeBSD kernel GDB stub or parse a `vmcore` dump.
- `--wsl [<DISTRO>]`: Connect to a WSL2 microVM Linux kernel GDB stub.
- `--hyperv <PIPE_NAME>`: Connect to a Hyper-V virtual machine through a Win32 named pipe.
- `--remote <HOST:PORT>`: Connect to a generic remote GDB RSP stub over TCP.
- `-d, --dump <PATH>`: Read a Windows crash dump (`MEMORY.DMP` or minidump).
- `-e, --exec <COMMANDS>`: Execute semicolon-separated debugger commands headlessly and exit with a nonzero status if any command fails.
- `--no-color`: Disable ANSI color escape codes.
- `-h, --help`: Display comprehensive command manual.
- `-v, -V, --version`: Display version information (`v4.8.0`).

---

## Interactive Debugger Commands
At the `(kgdb)` prompt, the following commands are available:

- `info registers` / `i r`: Display captured or parsed 64-bit CPU context registers.
- `kldstat` / `lsmod`: List all active loaded kernel drivers and modules with base addresses and sizes.
- `bt` / `backtrace`: Display available frames with module-offset resolution (no symbol-file loading).
- `analyze` / `bugcheck`: Run authentic BSOD / Kernel Panic diagnostics, decoding Windows BugCheck codes and parameters.
- `x/<n> <addr>`: Examine memory at the specified address (when connected to a live GDB stub).
- `s` / `step`: Single-step target execution.
- `c` / `continue`: Resume target execution.
- `help [topic]`: Show help for commands or targets (`local`, `remote-win`, `azure`, `bsd`, `wsl`, `hyperv`, `examples`).
- `quit` / `q`: Exit the debugger.
