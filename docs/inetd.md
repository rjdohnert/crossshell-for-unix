# inetd

`inetd` listens for configured TCP and UDP services. It runs in the foreground
and dispatches built-in handlers or external TCP programs.

## Usage

```text
inetd [OPTIONS] [CONFIG_FILE]
```

- `-c`, `--config FILE`: select the configuration file.
- `-d`, `--debug`: enable debug and verbose logging.
- `-v`, `--verbose`: enable informational logging.
- `--check-config`: validate the file without binding ports.
- `-h`, `--help`; `-V`, `--version`: show help or version.

The default configuration file is `inetd.conf` in the current directory.
`inetd` does not require administrator privileges unconditionally; the running
Windows account must have permission to bind the configured ports.

## Configuration

Each non-comment line has this form:

```text
<service> <stream|dgram> <tcp|udp> <wait|nowait> <user> <program> [args...]
```

The service is a numeric port or a name in the Windows services database.
Double quotes group fields containing spaces; `#` begins a comment only outside
quotes. `stream` requires `tcp`; `dgram` requires `udp`.

Built-in services are `echo`, `daytime`, and `discard`, configured with
`program` set to `internal`. When using a numeric/custom port, put the built-in
handler as the sole argument, for example `12345 stream tcp nowait - internal echo`.
Built-in UDP services process one datagram per request. `dgram nowait` is
treated as `wait`.

External TCP programs are started with the connection relayed to their
standard input and standard output/error. The program and each argument are
passed as separate, correctly quoted Windows command-line arguments. External
UDP services are not supported. The `user` field is accepted for
`inetd.conf` compatibility but is not used to change Windows account context;
services run as the account running `inetd`.

Example:

```text
echo stream tcp nowait - internal
myservice stream tcp nowait - "C:\Program Files\My Service\service.exe" "--mode" "fast"
```

## Build

Run `src\inetd\build.ps1`; the normal build installs `inetd.exe` to `bin\`.
