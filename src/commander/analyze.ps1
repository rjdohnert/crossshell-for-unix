[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$ClangTidy = Get-Command clang-tidy.exe -ErrorAction SilentlyContinue
if (-not $ClangTidy) {
    Write-Host 'SKIP commander static analysis (clang-tidy.exe not found)'
    return
}

$Sources = @(
    (Join-Path $PSScriptRoot 'commander.c'),
    (Join-Path $PSScriptRoot 'cc_term.c'),
    (Join-Path $PSScriptRoot 'cc_fs.c'),
    (Join-Path $PSScriptRoot 'cc_view.c'),
    (Join-Path $PSScriptRoot 'cc_edit.c'),
    (Join-Path $PSScriptRoot 'cc_ui.c')
)
$Checks = @(
    'clang-analyzer-core.NullDereference',
    'clang-analyzer-core.StackAddressEscape',
    'clang-analyzer-core.uninitialized.*',
    'clang-analyzer-core.CallAndMessage',
    'clang-analyzer-core.NonNullParamChecker'
) -join ','
$Arguments = @(
    $Sources,
    "--checks=-*,$Checks",
    '--quiet',
    '--',
    '-DUNICODE',
    '-D_UNICODE',
    '-DWIN32_LEAN_AND_MEAN',
    '-std=c17',
    "-I$PSScriptRoot"
)

$PreviousErrorActionPreference = $ErrorActionPreference
$ErrorActionPreference = 'Continue'
try {
    $Output = & $ClangTidy.Source @Arguments 2>&1
    $ExitCode = $LASTEXITCODE
}
finally {
    $ErrorActionPreference = $PreviousErrorActionPreference
}
if ($ExitCode -ne 0) {
    throw "clang-tidy failed with exit code $ExitCode.`n$($Output -join "`n")"
}
$Warnings = @($Output | Select-String 'warning:')
if ($Warnings.Count -ne 0) {
    throw "$($Warnings.Count) static-analysis finding(s):`n$($Output -join "`n")"
}

Write-Host 'PASS commander static analysis'
