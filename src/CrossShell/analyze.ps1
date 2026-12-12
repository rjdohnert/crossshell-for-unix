[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$ClangTidy = Get-Command clang-tidy.exe -ErrorAction Stop
$Sources = @(
    (Join-Path $PSScriptRoot 'xsh.c'),
    (Join-Path $PSScriptRoot 'xsh_core.c'),
    (Join-Path $PSScriptRoot 'xsh_arith.c'),
    (Join-Path $PSScriptRoot 'xsh_env.c'),
    (Join-Path $PSScriptRoot 'xsh_path.c'),
    (Join-Path $PSScriptRoot 'xsh_jobs.c'),
    (Join-Path $PSScriptRoot 'xsh_script.c'),
    (Join-Path $PSScriptRoot 'xsh_cmd_tasks.c'),
    (Join-Path $PSScriptRoot 'xsh_cmd_text.c'),
    (Join-Path $PSScriptRoot 'xsh_cmd_fs.c'),
    (Join-Path $PSScriptRoot 'xsh_cmd_sys.c'),
    (Join-Path $PSScriptRoot 'xsh_posix_vars.c'),
    (Join-Path $PSScriptRoot 'xsh_posix_builtins.c'),
    (Join-Path $PSScriptRoot 'xsh_exec.c'),
    (Join-Path $PSScriptRoot 'xsh_parser.c'),
    (Join-Path $PSScriptRoot 'xsh_process.c'),
    (Join-Path $PSScriptRoot 'xsh_pipeline.c'),
    (Join-Path $PSScriptRoot 'xsh_terminal.c'),
    (Join-Path $PSScriptRoot 'xsh_expansion.c'),
    (Join-Path $PSScriptRoot 'xsh_selftest.c')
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
    '-D_WIN32_WINNT=0x0601',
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

Write-Host 'PASS xsh static analysis'
