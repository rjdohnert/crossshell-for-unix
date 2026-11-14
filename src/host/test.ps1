$ErrorActionPreference = "Stop"
$hostExe = Join-Path $PSScriptRoot "..\..\bin\host.exe"
if (-not (Test-Path -LiteralPath $hostExe)) {
    throw "host.exe not found. Run build.ps1 first."
}
if (-not (Get-Command clang++ -ErrorAction SilentlyContinue)) {
    throw "clang++ is required to build the reporter regression test."
}

$testDirectory = Join-Path ([System.IO.Path]::GetTempPath()) ("crossshell-host-" + [guid]::NewGuid().ToString("N"))
[void][System.IO.Directory]::CreateDirectory($testDirectory)
$reporterTest = Join-Path $testDirectory "reporter-test.exe"

function Invoke-Host {
    param([string[]]$Arguments)
    $output = @(& $script:hostExe @Arguments 2>$null)
    $exitCode = $LASTEXITCODE
    return [pscustomobject]@{
        Output = $output
        ExitCode = $exitCode
    }
}

try {
    & clang++ -std=c++17 -O2 `
        (Join-Path $PSScriptRoot "test_reporter.cpp") `
        (Join-Path $PSScriptRoot "host_reporter.cpp") `
        -o $reporterTest
    if ($LASTEXITCODE -ne 0) { throw "Reporter regression test compilation failed." }
    & $reporterTest
    if ($LASTEXITCODE -ne 0) { throw "Reporter escaping regression tests failed." }

    $result = Invoke-Host @("--help")
    if ($result.ExitCode -ne 0 -or ($result.Output -join "`n") -notmatch "--type") {
        throw "Help output test failed."
    }
    $result = Invoke-Host @()
    if ($result.ExitCode -eq 0) { throw "Missing target was reported as successful." }
    $result = Invoke-Host @("--type=SRV", "localhost")
    if ($result.ExitCode -eq 0) { throw "Unsupported record type was reported as successful." }
    $result = Invoke-Host @("--all", "--type=A", "localhost")
    if ($result.ExitCode -eq 0) { throw "Conflicting query options were reported as successful." }
    $result = Invoke-Host @("--server", "not-an-ip", "localhost")
    if ($result.ExitCode -eq 0) { throw "Invalid DNS server was reported as successful." }

    $result = Invoke-Host @("--json", "-t", "A", "localhost")
    if ($result.ExitCode -ne 0) { throw "A-record JSON query failed." }
    try {
        $json = ($result.Output -join "`n") | ConvertFrom-Json
    } catch {
        throw "JSON output was invalid."
    }
    if (@($json).Count -eq 0 -or @($json)[0].type -ne "A" -or -not @($json)[0].result) {
        throw "JSON output did not contain the queried A record."
    }

    $result = Invoke-Host @("--csv", "-t", "A", "localhost")
    if ($result.ExitCode -ne 0) { throw "A-record CSV query failed." }
    $csv = ($result.Output -join "`n") | ConvertFrom-Csv
    if (@($csv).Count -eq 0 -or @($csv)[0].type -ne "A" -or -not @($csv)[0].result) {
        throw "CSV output did not contain the queried A record."
    }

    $result = Invoke-Host @("--pipe", "cmd.exe /d /c more >NUL", "-t", "A", "localhost")
    if ($result.ExitCode -ne 0) { throw "Successful pipe command failed." }
    $result = Invoke-Host @("--pipe", "cmd.exe /d /c exit 7", "-t", "A", "localhost")
    if ($result.ExitCode -eq 0) { throw "Failed pipe command was reported as successful." }

    Write-Host "All host regression tests passed."
    exit 0
} finally {
    if (Test-Path -LiteralPath $testDirectory) {
        Remove-Item -LiteralPath $testDirectory -Recurse -Force
    }
}
