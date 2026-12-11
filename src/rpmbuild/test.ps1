[CmdletBinding()]
param([switch]$SkipBuildScripts)

$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    & .\build.ps1 -Compiler auto -NoInstall
    if ($LASTEXITCODE -ne 0) { throw "PowerShell build failed ($LASTEXITCODE)." }

    if (-not $SkipBuildScripts) {
        & $env:ComSpec /c 'call build.bat --no-install'
        if ($LASTEXITCODE -ne 0) { throw "Batch build failed ($LASTEXITCODE)." }

        if (Get-Command bash -ErrorAction SilentlyContinue) {
            & bash -c 'printf "#include <windows.h>\n" | clang++ -x c++ -E - >/dev/null 2>&1'
            if ($LASTEXITCODE -eq 0) {
                & bash build.sh --no-install
                if ($LASTEXITCODE -ne 0) { throw "Shell build failed ($LASTEXITCODE)." }
            } else {
                Write-Warning 'Skipping build.sh: the shell toolchain cannot compile Windows headers.'
            }
        }
    }

    $Python = Get-Command python -ErrorAction SilentlyContinue
    if (-not $Python) { throw 'Python is required to run the rpmbuild fixture tests.' }
    & $Python.Source tests\end_to_end.py --executable (Join-Path $PSScriptRoot 'rpmbuild.exe')
    if ($LASTEXITCODE -ne 0) { throw "rpmbuild end-to-end tests failed ($LASTEXITCODE)." }
} finally {
    Pop-Location
}
