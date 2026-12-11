[CmdletBinding()]
param(
    [switch]$SkipBuild,
    [ValidateSet('auto', 'clang-cl', 'cl')]
    [string]$Compiler = 'auto'
)

$ErrorActionPreference = 'Stop'
$BuildScript = Join-Path $PSScriptRoot 'build.ps1'
$BinXsh = Join-Path $PSScriptRoot '..\..\bin\xsh.exe'
$Suites = @(
    'test-cmd-hardening.ps1',
    'test-posix-hardening.ps1',
    'test-security-hardening.ps1',
    'test-interactive.ps1',
    'test-pipeline.ps1',
    'test-stress.ps1'
)

if (-not $SkipBuild) {
    & $BuildScript -Compiler $Compiler
    & (Join-Path $PSScriptRoot 'analyze.ps1')
}
elseif (-not (Test-Path -LiteralPath $BinXsh)) {
    throw "Cannot run tests without a build because $BinXsh does not exist."
}

foreach ($Suite in $Suites) {
    $SuitePath = Join-Path $PSScriptRoot $Suite
    Write-Host "==> $Suite" -ForegroundColor Cyan
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $SuitePath -Xsh $BinXsh
    if ($LASTEXITCODE -ne 0) {
        throw "$Suite failed with exit code $LASTEXITCODE."
    }
}

Write-Host 'PASS all xsh suites' -ForegroundColor Green
