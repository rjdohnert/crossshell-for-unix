$ErrorActionPreference = "Continue"
$exe = Join-Path $PSScriptRoot "..\..\bin\cmp.exe"
if (-not (Test-Path -LiteralPath $exe)) { throw "Build bin\cmp.exe before running this test." }

$testDir = Join-Path ([System.IO.Path]::GetTempPath()) ("cmp-tests-" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $testDir | Out-Null

function Invoke-Cmp {
    param([string[]]$Arguments)
    $output = & $script:exe @Arguments 2>&1
    $exitCode = $LASTEXITCODE
    return [pscustomobject]@{
        ExitCode = $exitCode
        Output = ($output -join "`n")
    }
}

try {
    $left = Join-Path $testDir "left.bin"
    $right = Join-Path $testDir "right.bin"
    [System.IO.File]::WriteAllBytes($left, [byte[]](97, 98, 99, 10, 90))
    [System.IO.File]::WriteAllBytes($right, [byte[]](97, 98, 99, 10, 89))

    $result = Invoke-Cmp @($left, $left)
    if ($result.ExitCode -ne 0) { throw "Identical files did not return status 0." }

    $result = Invoke-Cmp @($left, $right)
    if ($result.ExitCode -ne 1 -or $result.Output -notmatch "differ: byte 5, line 2") {
        throw "First-difference reporting failed."
    }

    $result = Invoke-Cmp @("-l", $left, $right)
    if ($result.ExitCode -ne 1 -or $result.Output -notmatch "5\s+132\s+131") {
        throw "Verbose difference reporting failed."
    }

    $result = Invoke-Cmp @("-s", $left, $right)
    if ($result.ExitCode -ne 1 -or -not [string]::IsNullOrWhiteSpace($result.Output)) {
        throw "Silent mode did not suppress difference output."
    }

    $result = Invoke-Cmp @("--bytes", "4", $left, $right)
    if ($result.ExitCode -ne 0) { throw "Byte limit did not stop before the differing byte." }

    $result = Invoke-Cmp @("-i", "1", $left, $right)
    if ($result.ExitCode -ne 1 -or $result.Output -notmatch "differ: byte 4, line 2") {
        throw "Initial-byte skipping failed."
    }

    foreach ($arguments in @(
        ,@("--bytes", "1x", $left, $right),
        ,@("-i", "1:bad", $left, $right),
        ,@("--unknown-option", $left, $right),
        ,@($left, $right, "0", "0", "extra"),
        ,@($left, (Join-Path $testDir "missing.bin"))
    )) {
        $result = Invoke-Cmp $arguments
        if ($result.ExitCode -ne 2) { throw "Invalid arguments or an unreadable input did not return status 2." }
    }

    Push-Location $testDir
    try {
        [System.IO.File]::WriteAllBytes((Join-Path $testDir "-left"), [byte[]](1, 2))
        [System.IO.File]::WriteAllBytes((Join-Path $testDir "-right"), [byte[]](1, 2))
        $output = & $exe -- -left -right 2>&1
        $exitCode = $LASTEXITCODE
        if ($exitCode -ne 0) {
            throw "The -- end-of-options marker failed: $($output -join "`n")"
        }
    }
    finally {
        Pop-Location
    }

    $result = Invoke-Cmp @("-V")
    if ($result.ExitCode -ne 0 -or $result.Output -notmatch "2\.7\.0") {
        throw "Version option alias failed."
    }

    Write-Host "cmp tests passed."
}
finally {
    Remove-Item -LiteralPath $testDir -Recurse -Force -ErrorAction SilentlyContinue
}
$global:LASTEXITCODE = 0
