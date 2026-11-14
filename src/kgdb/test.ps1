$ErrorActionPreference = "Continue"
$exe = Join-Path $PSScriptRoot "..\..\bin\kgdb.exe"
if (-not (Test-Path -LiteralPath $exe)) { throw "Build bin\kgdb.exe before running this test." }

& $exe --version *> $null
if ($LASTEXITCODE -ne 0) { throw "kgdb --version failed." }
& $exe --remote localhost 2>&1 | Out-Null
if ($LASTEXITCODE -eq 0) { throw "kgdb accepted a remote target without a port." }
& $exe --local --dump missing.dmp 2>&1 | Out-Null
if ($LASTEXITCODE -eq 0) { throw "kgdb accepted conflicting targets." }
& $exe --exec "help" *> $null
if ($LASTEXITCODE -ne 0) { throw "kgdb --exec did not accept a valid help command." }
& $exe --exec "not-a-command" *> $null
if ($LASTEXITCODE -eq 0) { throw "kgdb --exec returned success for an unknown command." }
& $exe --exec " ; `t ; " *> $null
if ($LASTEXITCODE -eq 0) { throw "kgdb --exec returned success for an empty script." }

$testExe = Join-Path ([System.IO.Path]::GetTempPath()) ("kgdb-protocol-" + [guid]::NewGuid().ToString("N") + ".exe")
try {
    & clang++ -std=c++17 "$PSScriptRoot\kgdb_protocol_test.cpp" "$PSScriptRoot\kgdb_transport.cpp" "$PSScriptRoot\kgdb_types.cpp" "$PSScriptRoot\kgdb_dump.cpp" -lws2_32 -ladvapi32 "-Wl,/subsystem:console" -o $testExe
    if ($LASTEXITCODE -ne 0) { throw "Could not compile kgdb protocol tests." }
    & $testExe
    if ($LASTEXITCODE -ne 0) { throw "kgdb protocol tests failed." }
    Write-Host "kgdb tests passed."
}
finally {
    Remove-Item -LiteralPath $testExe -Force -ErrorAction SilentlyContinue
}
$global:LASTEXITCODE = 0
