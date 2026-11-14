$ErrorActionPreference = "Continue"
$exe = Join-Path $PSScriptRoot "..\..\bin\last.exe"
if (-not (Test-Path -LiteralPath $exe)) { throw "Build bin\last.exe before running this test." }

& $exe --help *> $null
if ($LASTEXITCODE -ne 0) { throw "last --help failed." }

& $exe -n invalid 2>&1 | Out-Null
if ($LASTEXITCODE -eq 0) { throw "last accepted a non-numeric line count." }

& $exe -n 0 2>&1 | Out-Null
if ($LASTEXITCODE -eq 0) { throw "last accepted a zero line count." }

& $exe --unknown 2>&1 | Out-Null
if ($LASTEXITCODE -eq 0) { throw "last accepted an unknown option." }

$missingFile = Join-Path ([System.IO.Path]::GetTempPath()) ("missing-" + [guid]::NewGuid().ToString("N") + ".evtx")
& $exe -f $missingFile 2>&1 | Out-Null
if ($LASTEXITCODE -eq 0) { throw "last reported success for an unreadable EVTX file." }

$testExe = Join-Path ([System.IO.Path]::GetTempPath()) ("last-format-" + [guid]::NewGuid().ToString("N") + ".exe")
try {
    & clang++ -std=c++17 "$PSScriptRoot\last_format_test.cpp" "$PSScriptRoot\last_format.cpp" "-Wl,/subsystem:console" -o $testExe
    if ($LASTEXITCODE -ne 0) { throw "Could not compile last format tests." }
    & $testExe
    if ($LASTEXITCODE -ne 0) { throw "last format tests failed." }
}
finally {
    Remove-Item -LiteralPath $testExe -Force -ErrorAction SilentlyContinue
}

Write-Host "last tests passed."
$global:LASTEXITCODE = 0
