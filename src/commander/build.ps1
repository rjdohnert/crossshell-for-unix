[CmdletBinding()]
param(
    [ValidateSet('auto', 'clang-cl', 'cl')]
    [string]$Compiler = 'auto',
    [switch]$Clean,
    [string]$OutputPath = ''
)

$ErrorActionPreference = 'Stop'
$ToolName = 'commander'
$SourceFiles = @('commander.c', 'cc_term.c', 'cc_fs.c', 'cc_view.c', 'cc_edit.c', 'cc_ui.c')
$BuildId = [Guid]::NewGuid().ToString('N')
$BuildExecutable = "commander-build-$BuildId.exe"

function Initialize-MsvcEnvironment {
    if (Get-Command cl.exe -ErrorAction SilentlyContinue) { return }
    $VsWhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path -LiteralPath $VsWhere)) {
        throw 'Visual Studio Build Tools could not be located.'
    }
    $VsInstall = & $VsWhere -latest -products * `
        -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
        -property installationPath
    $VcVars = Join-Path $VsInstall 'VC\Auxiliary\Build\vcvars64.bat'
    $Environment = & $env:ComSpec /d /s /c "call `"$VcVars`" >nul && set"
    foreach ($Entry in $Environment) {
        if ($Entry -match '^([^=]+)=(.*)$') {
            [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process')
        }
    }
}

Push-Location $PSScriptRoot
try {
    if ($Clean) {
        Remove-Item *.obj, *.o, 'commander-build-*.exe', *.pdb, *.ilk -Force -ErrorAction SilentlyContinue
        return
    }
    if ($Compiler -eq 'auto') {
        $Compiler = if (Get-Command clang-cl -ErrorAction SilentlyContinue) { 'clang-cl' } else { 'cl' }
    }
    if ($Compiler -eq 'cl') { Initialize-MsvcEnvironment }
    $ExecutableCompiler = if ($Compiler -eq 'cl') { 'cl.exe' } else { 'clang-cl.exe' }
    & $ExecutableCompiler /nologo /TC /std:c17 /utf-8 /O2 /W4 /WX /sdl /GS /guard:cf `
        "/Fe:$BuildExecutable" $SourceFiles /link /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA /guard:cf
    if ($LASTEXITCODE -ne 0) {
        throw "Build failed for $ToolName with $Compiler (exit $LASTEXITCODE)."
    }
    $Destination = if ($OutputPath) { [IO.Path]::GetFullPath($OutputPath) } else { Join-Path $PSScriptRoot '..\..\bin\commander.exe' }
    New-Item -ItemType Directory -Path (Split-Path -Parent $Destination) -Force | Out-Null
    Copy-Item $BuildExecutable $Destination -Force
    Write-Host "[$ToolName] Build successful and installed to $Destination"
} finally {
    Remove-Item $BuildExecutable -Force -ErrorAction SilentlyContinue
    Remove-Item "$([IO.Path]::GetFileNameWithoutExtension($BuildExecutable)).pdb" -Force -ErrorAction SilentlyContinue
    Remove-Item *.obj, *.o -Force -ErrorAction SilentlyContinue
    Pop-Location
}
