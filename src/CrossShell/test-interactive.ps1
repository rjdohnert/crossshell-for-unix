param(
    [string]$Xsh = (Join-Path $PSScriptRoot '..\..\bin\xsh.exe')
)

$ErrorActionPreference = 'Stop'
$NativeConptyType = @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

public sealed class XshPseudoConsole : IDisposable {
    private const uint EXTENDED_STARTUPINFO_PRESENT = 0x00080000;
    private const int PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE = 0x00020016;
    private static IntPtr InvalidHandle = new IntPtr(-1);

    [StructLayout(LayoutKind.Sequential)]
    private struct COORD {
        public short X;
        public short Y;
        public COORD(short x, short y) { X = x; Y = y; }
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct SECURITY_ATTRIBUTES {
        public int Length;
        public IntPtr SecurityDescriptor;
        public bool InheritHandle;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct STARTUPINFO {
        public int cb;
        public string lpReserved;
        public string lpDesktop;
        public string lpTitle;
        public int dwX;
        public int dwY;
        public int dwXSize;
        public int dwYSize;
        public int dwXCountChars;
        public int dwYCountChars;
        public int dwFillAttribute;
        public int dwFlags;
        public short wShowWindow;
        public short cbReserved2;
        public IntPtr lpReserved2;
        public IntPtr hStdInput;
        public IntPtr hStdOutput;
        public IntPtr hStdError;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct STARTUPINFOEX {
        public STARTUPINFO StartupInfo;
        public IntPtr lpAttributeList;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct PROCESS_INFORMATION {
        public IntPtr hProcess;
        public IntPtr hThread;
        public int dwProcessId;
        public int dwThreadId;
    }

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool CreatePipe(out IntPtr read, out IntPtr write,
        ref SECURITY_ATTRIBUTES attributes, int size);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern int CreatePseudoConsole(COORD size, IntPtr input,
        IntPtr output, uint flags, out IntPtr console);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern void ClosePseudoConsole(IntPtr console);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern int ResizePseudoConsole(IntPtr console, COORD size);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool InitializeProcThreadAttributeList(IntPtr list,
        int count, int flags, ref IntPtr size);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool UpdateProcThreadAttribute(IntPtr list, uint flags,
        IntPtr attribute, IntPtr value, IntPtr size, IntPtr previousValue,
        IntPtr returnSize);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern void DeleteProcThreadAttributeList(IntPtr list);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool CreateProcessW(string application, StringBuilder command,
        IntPtr processAttributes, IntPtr threadAttributes, bool inheritHandles,
        uint flags, IntPtr environment, string directory, ref STARTUPINFOEX startup,
        out PROCESS_INFORMATION process);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool ReadFile(IntPtr handle, byte[] buffer, int count,
        out int read, IntPtr overlapped);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool WriteFile(IntPtr handle, byte[] buffer, int count,
        out int written, IntPtr overlapped);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern int WaitForSingleObject(IntPtr handle, int milliseconds);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool GetExitCodeProcess(IntPtr handle, out int exitCode);

    [DllImport("kernel32.dll")]
    private static extern bool CloseHandle(IntPtr handle);

    private IntPtr _pseudoConsole = IntPtr.Zero;
    private IntPtr _inputWrite = IntPtr.Zero;
    private IntPtr _outputRead = IntPtr.Zero;
    private IntPtr _process = IntPtr.Zero;
    private IntPtr _thread = IntPtr.Zero;
    private IntPtr _attributes = IntPtr.Zero;
    private readonly StringBuilder _output = new StringBuilder();
    private readonly object _sync = new object();
    private Thread _reader;
    private volatile bool _reading;

    public static XshPseudoConsole Start(string executable, string directory,
        short columns, short rows) {
        var instance = new XshPseudoConsole();
        instance.StartProcess(executable, directory, columns, rows);
        return instance;
    }

    private void StartProcess(string executable, string directory,
        short columns, short rows) {
        var security = new SECURITY_ATTRIBUTES {
            Length = Marshal.SizeOf(typeof(SECURITY_ATTRIBUTES)),
            SecurityDescriptor = IntPtr.Zero,
            InheritHandle = true
        };
        IntPtr inputRead, outputWrite;
        if (!CreatePipe(out inputRead, out _inputWrite, ref security, 0) ||
            !CreatePipe(out _outputRead, out outputWrite, ref security, 0))
            throw new Win32Exception();

        try {
            int result = CreatePseudoConsole(new COORD(columns, rows), inputRead,
                outputWrite, 0, out _pseudoConsole);
            if (result < 0) throw new Win32Exception(result);
        } finally {
            CloseHandle(inputRead);
            CloseHandle(outputWrite);
        }

        IntPtr size = IntPtr.Zero;
        InitializeProcThreadAttributeList(IntPtr.Zero, 1, 0, ref size);
        _attributes = Marshal.AllocHGlobal(size);
        if (!InitializeProcThreadAttributeList(_attributes, 1, 0, ref size))
            throw new Win32Exception();
        if (!UpdateProcThreadAttribute(_attributes, 0,
            new IntPtr(PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE), _pseudoConsole,
            new IntPtr(IntPtr.Size), IntPtr.Zero, IntPtr.Zero))
            throw new Win32Exception();

        var startup = new STARTUPINFOEX();
        startup.StartupInfo.cb = Marshal.SizeOf(typeof(STARTUPINFOEX));
        startup.lpAttributeList = _attributes;
        var information = new PROCESS_INFORMATION();
        var command = new StringBuilder("\"" + executable + "\" /Q");
        if (!CreateProcessW(executable, command, IntPtr.Zero, IntPtr.Zero, false,
            EXTENDED_STARTUPINFO_PRESENT, IntPtr.Zero, directory, ref startup,
            out information))
            throw new Win32Exception();
        _process = information.hProcess;
        _thread = information.hThread;
        _reading = true;
        _reader = new Thread(ReadOutput);
        _reader.IsBackground = true;
        _reader.Start();
    }

    private void ReadOutput() {
        var buffer = new byte[8192];
        while (_reading) {
            int read;
            if (!ReadFile(_outputRead, buffer, buffer.Length, out read, IntPtr.Zero) ||
                read == 0)
                break;
            var text = Encoding.UTF8.GetString(buffer, 0, read);
            lock (_sync) _output.Append(text);
        }
    }

    public void Send(string input) {
        byte[] bytes = Encoding.UTF8.GetBytes(input);
        int total = 0;
        while (total < bytes.Length) {
            byte[] remaining = new byte[bytes.Length - total];
            Buffer.BlockCopy(bytes, total, remaining, 0, remaining.Length);
            int written;
            if (!WriteFile(_inputWrite, remaining, remaining.Length, out written,
                IntPtr.Zero))
                throw new Win32Exception();
            total += written;
        }
    }

    public void Resize(short columns, short rows) {
        int result = ResizePseudoConsole(_pseudoConsole, new COORD(columns, rows));
        if (result < 0) throw new Win32Exception(result);
    }

    public string Output {
        get { lock (_sync) return _output.ToString(); }
    }

    public bool WaitForExit(int milliseconds) {
        return WaitForSingleObject(_process, milliseconds) == 0;
    }

    public int ExitCode {
        get {
            int code;
            if (!GetExitCodeProcess(_process, out code)) throw new Win32Exception();
            return code;
        }
    }

    public void Dispose() {
        _reading = false;
        if (_pseudoConsole != IntPtr.Zero) ClosePseudoConsole(_pseudoConsole);
        if (_inputWrite != IntPtr.Zero) CloseHandle(_inputWrite);
        if (_process != IntPtr.Zero) {
            WaitForSingleObject(_process, 1000);
            CloseHandle(_process);
        }
        if (_thread != IntPtr.Zero) CloseHandle(_thread);
        if (_attributes != IntPtr.Zero) {
            DeleteProcThreadAttributeList(_attributes);
            Marshal.FreeHGlobal(_attributes);
        }
        if (_outputRead != IntPtr.Zero) CloseHandle(_outputRead);
        if (_reader != null) _reader.Join(500);
    }
}
'@

Add-Type -TypeDefinition $NativeConptyType -Language CSharp
$xshPath = (Resolve-Path -LiteralPath $Xsh).Path
$root = Join-Path ([IO.Path]::GetTempPath()) `
    ('xsh-interactive-' + [Guid]::NewGuid().ToString('N'))
$oldUserProfile = $env:USERPROFILE
$oldPath = $env:PATH
New-Item -ItemType Directory -Path $root | Out-Null

try {
    Push-Location $root
    $env:USERPROFILE = $root
    $env:PATH = "$(Split-Path $xshPath);$oldPath"
    [IO.File]::WriteAllText((Join-Path $root 'alpha.txt'), "alpha-output`r`n")
    $unicodeName = "caf$([char]0x00e9).txt"
    [IO.File]::WriteAllText((Join-Path $root $unicodeName), "unicode-output`r`n", `
                             [Text.UTF8Encoding]::new($false))

    $startupInfo = [Diagnostics.ProcessStartInfo]::new()
    $startupInfo.FileName = $xshPath
    $startupInfo.WorkingDirectory = $root
    $startupInfo.UseShellExecute = $false
    $startupInfo.CreateNoWindow = $true
    $startupInfo.RedirectStandardInput = $true
    $startupInfo.RedirectStandardOutput = $true
    $startupInfo.RedirectStandardError = $true
    $startupProcess = [Diagnostics.Process]::Start($startupInfo)
    try {
        $startupProcess.StandardInput.WriteLine('exit')
        $startupProcess.StandardInput.Close()
        if (-not $startupProcess.WaitForExit(5000)) {
            $startupProcess.Kill()
            throw 'CrossShell did not exit after the startup banner check.'
        }
        $startupOutput = $startupProcess.StandardOutput.ReadToEnd()
        $startupError = $startupProcess.StandardError.ReadToEnd()
        if ($startupProcess.ExitCode -ne 0 -or $startupError) {
            throw "Startup banner process failed: $startupError"
        }
        if ($startupOutput -notmatch '\d{1,2}:\d{2}' -or
            $startupOutput -notmatch '\d{2}/\d{2}/\d{2}') {
            throw "Startup banner is missing the local day/time and date: $startupOutput"
        }
        if ($startupOutput -notmatch 'Windows .+ \(OS version \d+\.\d+\.\d+\)') {
            throw "Startup banner is missing the Windows product and OS version: $startupOutput"
        }
        if ($startupOutput -notlike "*Type 'help' for general help, type 'xsh --posix' for POSIX mode.*") {
            throw "Startup banner is missing the help instructions: $startupOutput"
        }
        if ($startupOutput -match '(?im)^CrossShell \d|^Copyright \(C\)|^All Rights Reserved$|^Licensed under') {
            throw "Startup banner still contains the removed version or legal lines: $startupOutput"
        }
    } finally {
        $startupProcess.Dispose()
    }

    $console = [XshPseudoConsole]::Start($xshPath, $root, 80, 25)
    try {
        $console.Send("echo history >> history.txt`r")
        Start-Sleep -Milliseconds 200
        $console.Send([char]27 + '[A' + "`r")
        Start-Sleep -Milliseconds 200
        $console.Send("type alp`t > completed.txt`r")
        Start-Sleep -Milliseconds 200
        $console.Send("type `"$unicodeName`" > unicode-result.txt`r")
        Start-Sleep -Milliseconds 200
        $console.Send("type caf`t > unicode-completion.txt`r")
        Start-Sleep -Milliseconds 200
        $console.Resize(100, 35)
        $console.Send("echo resized > resized.txt`r")
        Start-Sleep -Milliseconds 200
        $console.Send("echo interrupted")
        Start-Sleep -Milliseconds 200
        $console.Send([char]3)
        Start-Sleep -Milliseconds 200
        $console.Send("echo recovered > recovered.txt`r")
        Start-Sleep -Milliseconds 200
        $console.Send("exit`r")
        if (-not $console.WaitForExit(5000)) {
            throw "Interactive xsh did not exit."
        }
        $historyLines = @(Get-Content -LiteralPath (Join-Path $root 'history.txt'))
        if ($historyLines.Count -ne 2) {
            throw "History navigation did not execute the previous command twice."
        }
        foreach ($artifact in @(
            @{ Name = 'completed.txt'; Value = 'alpha-output' },
            @{ Name = 'unicode-result.txt'; Value = 'unicode-output' },
            @{ Name = 'unicode-completion.txt'; Value = 'unicode-output' },
            @{ Name = 'resized.txt'; Value = 'resized' },
            @{ Name = 'recovered.txt'; Value = 'recovered' }
        )) {
            $content = (Get-Content -LiteralPath (Join-Path $root $artifact.Name) -Raw).Trim()
            if ($content -ne $artifact.Value) {
                throw "$($artifact.Name) did not contain '$($artifact.Value)': $content"
            }
        }
    }
    finally {
        $console.Dispose()
    }

    $longDirectory = Join-Path $root ('long-' + ('segment-' * 18))
    New-Item -ItemType Directory -Path $longDirectory -Force | Out-Null
    $longFile = Join-Path $longDirectory 'quoted name.txt'
    [IO.File]::WriteAllText($longFile, 'long-path-output')
    $longScript = Join-Path $root 'long-path.cmd'
    [IO.File]::WriteAllText($longScript, "@type `"%~1`"`r`n")
    $longOutput = & $xshPath $longScript $longFile 2>&1
    if ($LASTEXITCODE -ne 0 -or ($longOutput -join "`n").Trim() -ne 'long-path-output') {
        throw "Long quoted path failed: $longOutput"
    }

    Write-Output 'PASS interactive console, Unicode, history, completion, resize, interrupt, and long-path probes'
}
finally {
    Pop-Location
    $env:USERPROFILE = $oldUserProfile
    $env:PATH = $oldPath
    Remove-Item -LiteralPath $root -Recurse -Force
}
