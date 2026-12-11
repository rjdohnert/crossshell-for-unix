[CmdletBinding()]
param(
    [ValidateSet('auto', 'clang', 'cl')]
    [string]$Compiler = 'auto'
)

$ErrorActionPreference = 'Stop'
$Executable = Join-Path $PSScriptRoot 'xmic.exe'
$Work = Join-Path $PSScriptRoot "test-work-$PID"

function Assert([bool]$Condition, [string]$Message) {
    if (-not $Condition) { throw $Message }
}

function Invoke-Xmic([string[]]$Arguments) {
    $stdoutPath = Join-Path $script:Work "stdout-$([guid]::NewGuid().ToString('N')).txt"
    $stderrPath = Join-Path $script:Work "stderr-$([guid]::NewGuid().ToString('N')).txt"
    $process = Start-Process -FilePath $script:Executable -ArgumentList $Arguments `
        -Wait -PassThru -RedirectStandardOutput $stdoutPath -RedirectStandardError $stderrPath
    $stdout = if (Test-Path -LiteralPath $stdoutPath) {
        [IO.File]::ReadAllText($stdoutPath, [Text.Encoding]::Unicode)
    } else { '' }
    $stderr = if (Test-Path -LiteralPath $stderrPath) {
        [IO.File]::ReadAllText($stderrPath, [Text.Encoding]::Unicode)
    } else { '' }
    Remove-Item -LiteralPath $stdoutPath, $stderrPath -Force -ErrorAction SilentlyContinue
    [pscustomobject]@{
        ExitCode = $process.ExitCode
        Output = $stdout
        Error = $stderr
    }
}

Push-Location $PSScriptRoot
try {
    & .\build.ps1 -Compiler $Compiler
    Assert ($LASTEXITCODE -eq 0) 'xmic build failed.'

    New-Item -ItemType Directory -Path $Work -Force | Out-Null

    $selfTest = Invoke-Xmic @('selftest')
    Assert ($selfTest.ExitCode -eq 0 -and $selfTest.Output -match 'completed successfully') `
        "xmic self-test failed: $($selfTest.Error)"

    $invalid = Invoke-Xmic @('--definitely-invalid')
    Assert ($invalid.ExitCode -eq 2 -and $invalid.Error -match 'Unknown option') `
        'Unknown options must return the invalid-arguments exit code.'

    foreach ($preset in @('ram', 'context', 'gswitch', 'port', 'sys')) {
        $jsonResult = Invoke-Xmic @('--format', 'json', $preset)
        Assert ($jsonResult.ExitCode -eq 0) "$preset JSON command failed: $($jsonResult.Error)"
        $parsed = $jsonResult.Output | ConvertFrom-Json -ErrorAction Stop
        Assert ($null -ne $parsed) "$preset must return valid JSON."

        $csvResult = Invoke-Xmic @('--format', 'csv', $preset)
        Assert ($csvResult.ExitCode -eq 0) "$preset CSV command failed: $($csvResult.Error)"
        $csvRows = @($csvResult.Output | ConvertFrom-Csv -ErrorAction Stop)
        Assert ($csvRows.Count -gt 0) "$preset must return CSV data rows."
    }

    $unknownHostResult = Invoke-Xmic @('--transport', 'ssh', '--node', '-bad', 'sshcheck')
    Assert ($unknownHostResult.ExitCode -eq 2 -or $unknownHostResult.ExitCode -eq 4) `
        'SSH option-like hosts must not execute as ssh options.'

    Write-Host '[PASS] xmic tests'
} finally {
    Remove-Item -LiteralPath $Work -Recurse -Force -ErrorAction SilentlyContinue
    Pop-Location
}
