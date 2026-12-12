[CmdletBinding()]
param(
    [ValidateSet('auto', 'clang-cl', 'cl')]
    [string]$Compiler = 'auto',
    [switch]$Clean,
    [switch]$Sanitize,
    [string]$OutputPath = ''
)

$ErrorActionPreference = 'Stop'
$ToolName = 'xsh'
$SourceFiles = @('xsh.c', 'xsh_core.c', 'xsh_arith.c', 'xsh_env.c', 'xsh_path.c',
                 'xsh_jobs.c', 'xsh_script.c', 'xsh_cmd_tasks.c', 'xsh_cmd_text.c',
                 'xsh_cmd_fs.c', 'xsh_cmd_sys.c', 'xsh_posix_vars.c',
                 'xsh_posix_builtins.c', 'xsh_exec.c', 'xsh_parser.c',
                 'xsh_process.c', 'xsh_pipeline.c', 'xsh_terminal.c',
                 'xsh_expansion.c', 'xsh_selftest.c')
$BuildId = [Guid]::NewGuid().ToString('N')
$BuildExecutable = "xsh-build-$BuildId.exe"

function Initialize-MsvcEnvironment {
    if (Get-Command cl.exe -ErrorAction SilentlyContinue) {
        return
    }

    $VsWhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path -LiteralPath $VsWhere)) {
        throw 'cl.exe was requested, but Visual Studio Build Tools could not be located.'
    }

    $VsInstall = & $VsWhere -latest -products * `
        -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
        -property installationPath
    $VcVars = Join-Path $VsInstall 'VC\Auxiliary\Build\vcvars64.bat'
    if (-not (Test-Path -LiteralPath $VcVars)) {
        throw 'Visual Studio C++ Build Tools are installed incompletely; vcvars64.bat was not found.'
    }

    $Environment = & $env:ComSpec /d /s /c "call `"$VcVars`" >nul && set"
    foreach ($Entry in $Environment) {
        if ($Entry -match '^([^=]+)=(.*)$') {
            [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process')
        }
    }
    if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
        throw 'Failed to initialize the Visual Studio compiler environment.'
    }
}

Push-Location $PSScriptRoot
try {
    if ($Clean) {
        Remove-Item *.obj, *.o, 'xsh-build-*.exe', *.pdb, *.ilk -Force -ErrorAction SilentlyContinue
        return
    }

    if ($Compiler -eq 'auto') {
        if (Get-Command clang-cl -ErrorAction SilentlyContinue) {
            $Compiler = 'clang-cl'
        }
        elseif ((Get-Command cl.exe -ErrorAction SilentlyContinue) -or
                (Test-Path -LiteralPath (Join-Path ${env:ProgramFiles(x86)} `
                    'Microsoft Visual Studio\Installer\vswhere.exe'))) {
            $Compiler = 'cl'
        }
        else {
            throw 'No suitable compiler found (clang-cl or Visual Studio C++ required).'
        }
    }

    if ($Compiler -eq 'cl') {
        Initialize-MsvcEnvironment
    }

    $ExecutableCompiler = if ($Compiler -eq 'cl') { 'cl.exe' } else { 'clang-cl.exe' }
    $CompileArguments = @(
        '/nologo',
        '/TC',
        '/std:c17',
        '/O2',
        '/W4',
        '/WX',
        '/sdl',
        '/GS',
        '/guard:cf',
        "/Fe:$BuildExecutable",
        $SourceFiles,
        '/link',
        '/DYNAMICBASE',
        '/NXCOMPAT',
        '/HIGHENTROPYVA',
        '/guard:cf'
    )
    if ($Sanitize) {
        $CompileArguments = @(
            '/nologo',
            '/TC',
            '/std:c17',
            '/Od',
            '/Z7',
            '/Oy-',
            '/W4',
            '/WX',
            '/sdl',
            '/GS',
            '/fsanitize=address',
            "/Fe:$BuildExecutable",
            $SourceFiles,
            '/link',
            '/DYNAMICBASE',
            '/NXCOMPAT',
            '/HIGHENTROPYVA'
        )
        if ($Compiler -ne 'clang-cl') {
            throw 'AddressSanitizer builds require clang-cl.'
        }
    }
    & $ExecutableCompiler @CompileArguments
    if ($LASTEXITCODE -ne 0) {
        throw "Build failed for $ToolName with $Compiler (exit $LASTEXITCODE)."
    }

    $BinDirectory = Join-Path $PSScriptRoot '..\..\bin'
    $Destination = if ($OutputPath) {
        [IO.Path]::GetFullPath($OutputPath)
    }
    else {
        Join-Path $BinDirectory "$ToolName.exe"
    }
    New-Item -ItemType Directory -Path (Split-Path -Parent $Destination) -Force | Out-Null
    Copy-Item $BuildExecutable $Destination -Force
    Write-Host "[$ToolName] Build successful and installed to $Destination"
}
finally {
    Remove-Item $BuildExecutable -Force -ErrorAction SilentlyContinue
    Remove-Item "$([IO.Path]::GetFileNameWithoutExtension($BuildExecutable)).pdb" `
        -Force -ErrorAction SilentlyContinue
    Remove-Item *.obj, *.o `
        -Force -ErrorAction SilentlyContinue
    Pop-Location
}
