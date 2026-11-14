$ErrorActionPreference = "Stop"
$hostmapExe = Join-Path $PSScriptRoot "..\..\bin\hostmap.exe"
if (-not (Test-Path -LiteralPath $hostmapExe)) {
    throw "hostmap.exe not found. Run build.ps1 first."
}
if (-not (Get-Command clang++ -ErrorAction SilentlyContinue)) {
    throw "clang++ is required to build the reporter regression test."
}

$testDirectory = Join-Path ([System.IO.Path]::GetTempPath()) ("crossshell-hostmap-" + [guid]::NewGuid().ToString("N"))
[void][System.IO.Directory]::CreateDirectory($testDirectory)
$reporterTest = Join-Path $testDirectory "reporter-test.exe"

function Invoke-Hostmap {
    param([string[]]$Arguments)
    $output = @(& $script:hostmapExe @Arguments 2>$null)
    $exitCode = $LASTEXITCODE
    return [pscustomobject]@{
        Output = $output
        ExitCode = $exitCode
    }
}

try {
    & clang++ -std=c++17 -O2 `
        (Join-Path $PSScriptRoot "test_reporter.cpp") `
        (Join-Path $PSScriptRoot "hostmap_reporter.cpp") `
        (Join-Path $PSScriptRoot "hostmap_format.cpp") `
        -o $reporterTest
    if ($LASTEXITCODE -ne 0) { throw "Reporter regression test compilation failed." }
    & $reporterTest
    if ($LASTEXITCODE -ne 0) { throw "Reporter regression tests failed." }

    $result = Invoke-Hostmap @("--help")
    if ($result.ExitCode -ne 0 -or ($result.Output -join "`n") -notmatch "--csv") {
        throw "Help output test failed."
    }
    $result = Invoke-Hostmap @("--unknown")
    if ($result.ExitCode -eq 0) { throw "Unknown option was reported as successful." }
    $result = Invoke-Hostmap @("--pipe", "")
    if ($result.ExitCode -eq 0) { throw "Empty pipe command was reported as successful." }

    $result = Invoke-Hostmap @("--cpu", "--json")
    try {
        $cpuJson = ($result.Output -join "`n") | ConvertFrom-Json
    } catch {
        throw "CPU JSON output was invalid."
    }
    if (-not $cpuJson.processor -or $cpuJson.system -or $cpuJson.memory -or $cpuJson.network) {
        throw "JSON output did not honor the selected CPU section."
    }

    $result = Invoke-Hostmap @("--json")
    if ($result.ExitCode -ne 0) { throw "Full JSON collection failed." }
    try {
        $allJson = ($result.Output -join "`n") | ConvertFrom-Json
    } catch {
        throw "Full JSON output was invalid."
    }
    if (-not $allJson.system -or -not $allJson.processor -or
        -not $allJson.memory -or $null -eq $allJson.network.adapters) {
        throw "Default JSON output did not include all sections."
    }

    $result = Invoke-Hostmap @("--cpu", "--csv")
    if ($result.ExitCode -ne 0) { throw "CPU CSV output failed." }
    $csvRows = ($result.Output -join "`n") | ConvertFrom-Csv
    if (@($csvRows | Where-Object { $_.section -eq "processor" }).Count -eq 0) {
        throw "CSV output did not contain CPU rows."
    }

    $result = Invoke-Hostmap @("--net", "--json")
    if ($result.ExitCode -ne 0) { throw "Network JSON collection failed." }
    try {
        $networkJson = ($result.Output -join "`n") | ConvertFrom-Json
    } catch {
        throw "Network JSON output was invalid."
    }
    if ($null -eq $networkJson.network.adapters) {
        throw "Network JSON did not include adapter data."
    }

    $result = Invoke-Hostmap @("--cpu", "--pipe", "cmd.exe /d /c more >NUL")
    if ($result.ExitCode -ne 0) { throw "Successful pipe command failed." }
    $result = Invoke-Hostmap @("--cpu", "--pipe", "cmd.exe /d /c exit 7")
    if ($result.ExitCode -eq 0) { throw "Failed pipe command was reported as successful." }

    Write-Host "All hostmap regression tests passed."
    exit 0
} finally {
    if (Test-Path -LiteralPath $testDirectory) {
        Remove-Item -LiteralPath $testDirectory -Recurse -Force
    }
}
