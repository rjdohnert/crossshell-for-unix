[CmdletBinding()]
param(
    [ValidateSet('auto', 'clang', 'cl')]
    [string]$Compiler = 'auto'
)

$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    if ($Compiler -eq 'auto') {
        if (Get-Command clang++ -ErrorAction SilentlyContinue) { $Compiler = 'clang' }
        elseif (Get-Command cl.exe -ErrorAction SilentlyContinue) { $Compiler = 'cl' }
        else { throw 'A Windows C++17 compiler is required: clang++ or cl.exe.' }
    }

    $TestExecutable = Join-Path $PSScriptRoot 'wslmgr_tests.exe'
    if ($Compiler -eq 'clang') {
        & clang++ -std=c++17 -O2 -o $TestExecutable 'tests\wslmgr_tests.cpp'
    } else {
        & cl.exe /nologo /std:c++17 /O2 /EHsc /W4 "/Fe:$TestExecutable" 'tests\wslmgr_tests.cpp'
    }
    if ($LASTEXITCODE -ne 0) { throw "wslmgr test build failed ($LASTEXITCODE)." }

    & $TestExecutable
    if ($LASTEXITCODE -ne 0) { throw "wslmgr tests failed ($LASTEXITCODE)." }

    & .\build.ps1 -Compiler $Compiler
    if ($LASTEXITCODE -ne 0) { throw "wslmgr application build failed ($LASTEXITCODE)." }

    $Application = Join-Path $PSScriptRoot 'wslmgr.exe'
    $Help = & $Application --help
    if ($LASTEXITCODE -ne 0 -or ($Help -join "`n") -notmatch 'Usage: wslmgr') {
        throw 'wslmgr --help integration check failed.'
    }
    $Version = & $Application --version
    if ($LASTEXITCODE -ne 0 -or ($Version -join "`n") -notmatch '^wslmgr \d+\.\d+\.\d+$') {
        throw 'wslmgr --version integration check failed.'
    }
    & $Application --definitely-unknown *> $null
    if ($LASTEXITCODE -ne 2) {
        throw 'wslmgr invalid-option integration check failed.'
    }
    $UiSmoke = & $Application --self-test-ui
    if ($LASTEXITCODE -ne 0 -or ($UiSmoke -join "`n") -notmatch '\[PASS\] wslmgr UI smoke test') {
        throw 'wslmgr UI smoke integration check failed.'
    }
    Write-Host '[PASS] wslmgr CLI integration tests'
} finally {
    Remove-Item -LiteralPath (Join-Path $PSScriptRoot 'wslmgr_tests.exe') `
        -Force -ErrorAction SilentlyContinue
    Pop-Location
}
