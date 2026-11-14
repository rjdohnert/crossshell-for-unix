$ErrorActionPreference = "Stop"
$hostidExe = Join-Path $PSScriptRoot "..\..\bin\hostid.exe"
if (-not (Test-Path -LiteralPath $hostidExe)) {
    throw "hostid.exe not found. Run build.ps1 first."
}
if (-not (Get-Command clang++ -ErrorAction SilentlyContinue)) {
    throw "clang++ is required to build the identity regression test."
}

$testDirectory = Join-Path ([System.IO.Path]::GetTempPath()) ("crossshell-hostid-" + [guid]::NewGuid().ToString("N"))
[void][System.IO.Directory]::CreateDirectory($testDirectory)
$identityTest = Join-Path $testDirectory "identity-test.exe"

function Invoke-Hostid {
    param([string[]]$Arguments)
    $output = @(& $script:hostidExe @Arguments 2>$null)
    $exitCode = $LASTEXITCODE
    return [pscustomobject]@{
        Output = $output
        ExitCode = $exitCode
    }
}

try {
    & clang++ -std=c++17 -O2 `
        (Join-Path $PSScriptRoot "test_identity.cpp") `
        (Join-Path $PSScriptRoot "hostid_identity.cpp") `
        -ladvapi32 -o $identityTest
    if ($LASTEXITCODE -ne 0) { throw "Identity regression test compilation failed." }
    & $identityTest
    if ($LASTEXITCODE -ne 0) { throw "Stable identity hash tests failed." }

    $first = Invoke-Hostid @()
    $second = Invoke-Hostid @()
    if ($first.ExitCode -ne 0 -or $second.ExitCode -ne 0 -or
        ($first.Output -join "").Trim() -notmatch '^[0-9a-f]{8}$' -or
        ($first.Output -join "").Trim() -cne ($second.Output -join "").Trim()) {
        throw "Default host ID format or stability test failed."
    }

    $result = Invoke-Hostid @("--json")
    if ($result.ExitCode -ne 0) { throw "JSON output returned an error." }
    try {
        $json = ($result.Output -join "`n") | ConvertFrom-Json
    } catch {
        throw "JSON output was invalid."
    }
    if ($json.hostid -cne ($first.Output -join "").Trim()) {
        throw "JSON output did not preserve the host ID."
    }

    $result = Invoke-Hostid @("--csv")
    if ($result.ExitCode -ne 0) { throw "CSV output returned an error." }
    $csv = ($result.Output -join "`n") | ConvertFrom-Csv
    if ($csv.hostid -cne ($first.Output -join "").Trim()) {
        throw "CSV output did not preserve the host ID."
    }

    $result = Invoke-Hostid @("--table")
    if ($result.ExitCode -ne 0 -or ($result.Output -join "`n") -notmatch '(?s)^HOSTID\n------\n[0-9a-f]{8}$') {
        throw "Table output test failed."
    }

    $result = Invoke-Hostid @("--help")
    if ($result.ExitCode -ne 0 -or ($result.Output -join "`n") -notmatch "MachineGuid") {
        throw "Help output test failed."
    }
    $result = Invoke-Hostid @("--unknown")
    if ($result.ExitCode -eq 0) { throw "Unknown option was reported as successful." }
    $result = Invoke-Hostid @("unexpected")
    if ($result.ExitCode -eq 0) { throw "Unexpected operand was reported as successful." }
    $result = Invoke-Hostid @("--pipe", "")
    if ($result.ExitCode -eq 0) { throw "Empty pipe command was reported as successful." }
    $result = Invoke-Hostid @("--pipe", "cmd.exe /d /c more >NUL")
    if ($result.ExitCode -ne 0) { throw "Successful pipe command failed." }
    $result = Invoke-Hostid @("--pipe", "cmd.exe /d /c exit 7")
    if ($result.ExitCode -eq 0) { throw "Failed pipe command was reported as successful." }

    Write-Host "All hostid regression tests passed."
    exit 0
} finally {
    if (Test-Path -LiteralPath $testDirectory) {
        Remove-Item -LiteralPath $testDirectory -Recurse -Force
    }
}
