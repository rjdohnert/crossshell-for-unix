[CmdletBinding()]
param([string]$Executable = (Join-Path $PSScriptRoot 'yum.exe'))

$ErrorActionPreference = 'Stop'
if (-not (Test-Path -LiteralPath $Executable -PathType Leaf)) {
    throw "YUM executable not found: $Executable"
}

function Assert-YumResult {
    param(
        [string]$Name,
        [string[]]$Arguments,
        [int]$ExpectedExitCode,
        [string]$ExpectedText
    )
    $output = @(& $Executable @Arguments 2>&1 | ForEach-Object { "$_" })
    $exitCode = $LASTEXITCODE
    if ($exitCode -ne $ExpectedExitCode) {
        throw "$Name returned $exitCode; expected $ExpectedExitCode. Output: $($output -join "`n")"
    }
    if ($ExpectedText -and ($output -join "`n") -notmatch [regex]::Escape($ExpectedText)) {
        throw "$Name did not include '$ExpectedText'. Output: $($output -join "`n")"
    }
}

Assert-YumResult 'version' @('--version') 0 '5.0.0-NT'
Assert-YumResult 'missing command' @() 1 'Usage: yum'
Assert-YumResult 'quiet rejection' @('--quiet', 'help') 1 'not supported'
Assert-YumResult 'unknown repository command' @('repo', 'invalid') 1 'Unknown repository subcommand'
Assert-YumResult 'extra clean target rejection' @('clean', 'metadata', 'extra') 1 'Usage: yum clean'
Assert-YumResult 'extra list target rejection' @('list', 'all', 'extra') 1 'Usage: yum list'
Assert-YumResult 'oversized command line rejection' @('search', ('x' * 9000)) 1 'Command line exceeds the maximum supported length'

$tooManyTargets = @('search') + @('pkg') * 513
Assert-YumResult 'target overflow rejection' $tooManyTargets 1 'Too many command arguments'

$global:LASTEXITCODE = 0
Write-Output 'YUM CLI tests passed.'
