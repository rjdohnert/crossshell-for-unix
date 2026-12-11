[CmdletBinding()]
param(
    [ValidateSet('auto', 'clang', 'cl')]
    [string]$Compiler = 'auto'
)

$ErrorActionPreference = 'Stop'
$Executable = Join-Path $PSScriptRoot 'machinfo.exe'
$Work = Join-Path ([IO.Path]::GetTempPath()) "machinfo-tests-$PID"

function Assert([bool]$Condition, [string]$Message) {
    if (-not $Condition) { throw $Message }
}

Push-Location $PSScriptRoot
try {
    & .\build.ps1 -Compiler $Compiler
    Assert ($LASTEXITCODE -eq 0) 'machinfo build failed.'

    New-Item -ItemType Directory -Path $Work -Force | Out-Null
    $testExecutable = Join-Path $Work 'machinfo-unit.exe'
    $libs = @('-ltbs', '-liphlpapi', '-ladvapi32', '-lnetapi32', '-lws2_32')
    if ($Compiler -eq 'cl' -or ($Compiler -eq 'auto' -and -not (Get-Command clang -ErrorAction SilentlyContinue))) {
        & cl.exe /nologo /std:c17 /O2 (Join-Path $PSScriptRoot 'test_machinfo.c') "/Fe:$testExecutable" `
            /link tbs.lib iphlpapi.lib advapi32.lib netapi32.lib ws2_32.lib
    } else {
        & clang -std=c99 -O2 (Join-Path $PSScriptRoot 'test_machinfo.c') -o $testExecutable @libs
    }
    Assert ($LASTEXITCODE -eq 0) 'machinfo unit-test compilation failed.'
    & $testExecutable
    Assert ($LASTEXITCODE -eq 0) 'machinfo escaping tests failed.'

    $version = & $Executable --version
    Assert ($LASTEXITCODE -eq 0 -and (($version -join "`n") -match '1\.5\.0')) `
        'machinfo version output failed.'

    $jsonText = & $Executable --format json | Out-String
    Assert ($LASTEXITCODE -eq 0) 'machinfo JSON collection failed.'
    $json = $jsonText | ConvertFrom-Json -ErrorAction Stop
    Assert ($json.OS.Configuration -and $json.System.BiosVersion -and
        $null -ne $json.MemoryAvailable -and $null -ne $json.NetworkAvailable) `
        'machinfo JSON omitted required system details or availability state.'

    $tpmJson = & $Executable --tpm-only --format json | Out-String
    Assert ($LASTEXITCODE -eq 0) 'machinfo TPM JSON collection failed.'
    $tpm = $tpmJson | ConvertFrom-Json -ErrorAction Stop
    Assert ($null -ne $tpm.TPM.Present -and $tpm.TPM.Version -and $tpm.TPM.Status) `
        'machinfo TPM JSON is incomplete.'

    $csvText = & $Executable --format csv | Out-String
    Assert ($LASTEXITCODE -eq 0) 'machinfo CSV collection failed.'
    $csv = @($csvText | ConvertFrom-Csv -ErrorAction Stop)
    Assert ($csv.Count -gt 0) 'machinfo CSV did not contain a data row.'
    Assert (@($csv[0].PSObject.Properties).Count -eq 33) `
        'machinfo CSV does not have one consistent schema.'

    & $Executable --definitely-invalid *> $null
    Assert ($LASTEXITCODE -eq 2) 'Invalid options must return exit code 2.'

    Write-Host '[PASS] machinfo tests'
} finally {
    Remove-Item -LiteralPath $Work -Recurse -Force -ErrorAction SilentlyContinue
    Pop-Location
}
$global:LASTEXITCODE = 0
