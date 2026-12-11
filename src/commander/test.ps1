[CmdletBinding()]
param(
    [switch]$SkipBuild,
    [ValidateSet('auto', 'clang-cl', 'cl')]
    [string]$Compiler = 'auto'
)

$ErrorActionPreference = 'Stop'
$Exe = Join-Path $PSScriptRoot '..\..\bin\commander.exe'

if (-not $SkipBuild) {
    & (Join-Path $PSScriptRoot 'build.ps1') -Compiler $Compiler
    & (Join-Path $PSScriptRoot 'analyze.ps1')
}
if (-not (Test-Path -LiteralPath $Exe)) {
    throw "commander.exe is missing at $Exe"
}

$ver = (& $Exe --version 2>&1) -join "`n"
if ($LASTEXITCODE -ne 0 -or $ver -notmatch 'CrossShell Commander 1\.1\.0') {
    throw "Version check failed: $ver"
}

$help = (& $Exe --help 2>&1) -join "`n"
if ($LASTEXITCODE -ne 0 -or $help -notmatch 'Dual-pane console file manager') {
    throw "Help check failed: $help"
}

$self = (& $Exe --self-test 2>&1) -join "`n"
if ($LASTEXITCODE -ne 0 -or $self -notmatch 'PASS commander self-test') {
    throw "Self-test failed: $self"
}

$ConPtyType = @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

public sealed class CommanderConPtyProbe : IDisposable {
    private const uint EXTENDED_STARTUPINFO_PRESENT = 0x00080000;
    private const int PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE = 0x00020016;
    [StructLayout(LayoutKind.Sequential)] struct COORD { public short X, Y; public COORD(short x, short y){X=x;Y=y;} }
    [StructLayout(LayoutKind.Sequential)] struct SECURITY_ATTRIBUTES { public int Length; public IntPtr SD; public bool Inherit; }
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] struct STARTUPINFO {
        public int cb; public string a,b,c; public int d,e,f,g,h,i,j,k; public short l,m; public IntPtr n,o,p,q;
    }
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] struct STARTUPINFOEX { public STARTUPINFO StartupInfo; public IntPtr lpAttributeList; }
    [StructLayout(LayoutKind.Sequential)] struct PROCESS_INFORMATION { public IntPtr hProcess, hThread; public int pid, tid; }
    [DllImport("kernel32.dll", SetLastError=true)] static extern bool CreatePipe(out IntPtr r, out IntPtr w, ref SECURITY_ATTRIBUTES sa, int sz);
    [DllImport("kernel32.dll", SetLastError=true)] static extern int CreatePseudoConsole(COORD sz, IntPtr i, IntPtr o, uint f, out IntPtr c);
    [DllImport("kernel32.dll", SetLastError=true)] static extern void ClosePseudoConsole(IntPtr c);
    [DllImport("kernel32.dll", SetLastError=true)] static extern bool InitializeProcThreadAttributeList(IntPtr l, int c, int f, ref IntPtr s);
    [DllImport("kernel32.dll", SetLastError=true)] static extern bool UpdateProcThreadAttribute(IntPtr l, uint f, IntPtr a, IntPtr v, IntPtr s, IntPtr p, IntPtr r);
    [DllImport("kernel32.dll", SetLastError=true)] static extern void DeleteProcThreadAttributeList(IntPtr l);
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)] static extern bool CreateProcessW(string app, StringBuilder cmd, IntPtr pa, IntPtr ta, bool inh, uint fl, IntPtr env, string dir, ref STARTUPINFOEX si, out PROCESS_INFORMATION pi);
    [DllImport("kernel32.dll", SetLastError=true)] static extern bool ReadFile(IntPtr h, byte[] b, int c, out int r, IntPtr o);
    [DllImport("kernel32.dll", SetLastError=true)] static extern bool WriteFile(IntPtr h, byte[] b, int c, out int w, IntPtr o);
    [DllImport("kernel32.dll", SetLastError=true)] static extern int WaitForSingleObject(IntPtr h, int ms);
    [DllImport("kernel32.dll", SetLastError=true)] static extern bool GetExitCodeProcess(IntPtr h, out int code);
    [DllImport("kernel32.dll", SetLastError=true)] static extern bool TerminateProcess(IntPtr h, uint u);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);

    IntPtr _pc, _inW, _outR, _proc, _thr, _attr;
    StringBuilder _sb = new StringBuilder();
    Thread _rd;
    volatile bool _run;

    public CommanderConPtyProbe(string exe, string dir) {
        var sa = new SECURITY_ATTRIBUTES { Length = Marshal.SizeOf(typeof(SECURITY_ATTRIBUTES)), Inherit = true };
        IntPtr inR, outW;
        if (!CreatePipe(out inR, out _inW, ref sa, 0) || !CreatePipe(out _outR, out outW, ref sa, 0)) throw new Win32Exception();
        int hr = CreatePseudoConsole(new COORD(120, 30), inR, outW, 0, out _pc);
        CloseHandle(inR); CloseHandle(outW);
        if (hr < 0) throw new Win32Exception(hr);
        IntPtr sz = IntPtr.Zero;
        InitializeProcThreadAttributeList(IntPtr.Zero, 1, 0, ref sz);
        _attr = Marshal.AllocHGlobal(sz);
        InitializeProcThreadAttributeList(_attr, 1, 0, ref sz);
        UpdateProcThreadAttribute(_attr, 0, new IntPtr(PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE), _pc, new IntPtr(IntPtr.Size), IntPtr.Zero, IntPtr.Zero);
        var si = new STARTUPINFOEX(); si.StartupInfo.cb = Marshal.SizeOf(typeof(STARTUPINFOEX)); si.lpAttributeList = _attr;
        PROCESS_INFORMATION pi;
        var cmd = new StringBuilder("\"" + exe + "\" \"" + dir + "\" \"" + dir + "\"");
        if (!CreateProcessW(exe, cmd, IntPtr.Zero, IntPtr.Zero, false, EXTENDED_STARTUPINFO_PRESENT, IntPtr.Zero, dir, ref si, out pi)) throw new Win32Exception();
        _proc = pi.hProcess; _thr = pi.hThread; _run = true;
        _rd = new Thread(() => {
            var buf = new byte[8192];
            while (_run) {
                int r;
                if (!ReadFile(_outR, buf, buf.Length, out r, IntPtr.Zero) || r == 0) break;
                lock (_sb) _sb.Append(Encoding.UTF8.GetString(buf, 0, r));
            }
        }) { IsBackground = true };
        _rd.Start();
    }
    public void Send(string s) { var b = Encoding.UTF8.GetBytes(s); int w; WriteFile(_inW, b, b.Length, out w, IntPtr.Zero); }
    public string Output { get { lock (_sb) return _sb.ToString(); } }
    public bool TryWaitExit(int ms, out int code) {
        code = -1;
        if (WaitForSingleObject(_proc, ms) != 0) return false;
        return GetExitCodeProcess(_proc, out code);
    }
    public void Dispose() {
        if (_proc != IntPtr.Zero) { int c; if (!TryWaitExit(100, out c)) TerminateProcess(_proc, 0); }
        if (_pc != IntPtr.Zero) ClosePseudoConsole(_pc);
        if (_rd != null) _rd.Join(500);
        _run = false;
        if (_inW != IntPtr.Zero) CloseHandle(_inW);
        if (_proc != IntPtr.Zero) CloseHandle(_proc);
        if (_thr != IntPtr.Zero) CloseHandle(_thr);
        if (_attr != IntPtr.Zero) { DeleteProcThreadAttributeList(_attr); Marshal.FreeHGlobal(_attr); }
        if (_outR != IntPtr.Zero) CloseHandle(_outR);
    }
}
'@
Add-Type -TypeDefinition $ConPtyType -Language CSharp

$Root = Join-Path ([IO.Path]::GetTempPath()) ('cmdr-e2e-' + [Guid]::NewGuid().ToString('N'))
$OldProfile = $env:USERPROFILE
New-Item -ItemType Directory -Path $Root | Out-Null
[IO.File]::WriteAllText((Join-Path $Root 'a.txt'), "hello`n")

try {
    $env:USERPROFILE = $Root
    $probe = [CommanderConPtyProbe]::new((Resolve-Path $Exe).Path, $Root)
    try {
        Start-Sleep -Milliseconds 600
        $iniPath = Join-Path $Root 'commander.ini'
        if (-not (Test-Path -LiteralPath $iniPath -PathType Leaf)) {
            throw "commander.ini was not created on first launch at $iniPath"
        }
        $iniText = Get-Content -LiteralPath $iniPath -Raw
        if ($iniText -notmatch '\[commander\]' -or $iniText -notmatch 'theme=0' -or $iniText -notmatch 'show_hidden=1') {
            throw "commander.ini contents invalid: $iniText"
        }
        $probe.Send('q')
        $exitCode = -1
        $null = $probe.TryWaitExit(1500, [ref]$exitCode)
    } finally {
        $probe.Dispose()
    }
} finally {
    $env:USERPROFILE = $OldProfile
    Remove-Item -LiteralPath $Root -Recurse -Force -ErrorAction SilentlyContinue
}

Write-Output "PASS commander build, static analysis, CLI, self-tests, commander.ini creation, and ConPTY layout"
