param(
    [string]$Executable = (Join-Path $PSScriptRoot "cat.exe")
)

$ErrorActionPreference = "Stop"
$fixture = Join-Path ([IO.Path]::GetTempPath()) "cat-tests-$([Guid]::NewGuid().ToString('N'))"
New-Item -ItemType Directory -Path $fixture | Out-Null
$failures = [Collections.Generic.List[string]]::new()

function Fail([string]$message) {
    $failures.Add($message)
}

function Invoke-Cat([string[]]$arguments) {
    $output = & $Executable @arguments 2>&1
    $code = $LASTEXITCODE
    return [pscustomobject]@{
        Output = ($output | Out-String)
        Code = $code
    }
}

try {
    $basic = Join-Path $fixture "basic.txt"
    [IO.File]::WriteAllBytes(
        $basic,
        [byte[]](65, 10, 10, 66, 9, 67, 13, 10, 127, 128)
    )

    $pass = Invoke-Cat @($basic)
    if ($pass.Code -ne 0) { Fail("basic cat returned $($pass.Code)") }
    $copied = Join-Path $fixture "copied.bin"
    & $Executable $basic > $copied
    $sourceBytes = [IO.File]::ReadAllBytes($basic)
    $targetBytes = [IO.File]::ReadAllBytes($copied)
    if (-not ($sourceBytes.Length -eq $targetBytes.Length)) {
        Fail("binary pass-through length changed")
    }
    for ($i = 0; $i -lt $sourceBytes.Length; $i++) {
        if ($sourceBytes[$i] -ne $targetBytes[$i]) {
            Fail("binary pass-through changed byte $i")
            break
        }
    }

    $numbered = Invoke-Cat @("-bn", $basic)
    if ($numbered.Output -notmatch "1\s+A" -or $numbered.Output -notmatch "2\s+B") {
        Fail("-b numbering failed")
    }
    if ($numbered.Output -notmatch "2\s+B") {
        Fail("-b should number nonblank lines")
    }

    $numbered = Invoke-Cat @("-n", $basic)
    if ($numbered.Output -notmatch "1\s+A" -or $numbered.Output -notmatch "2\s+") {
        Fail("-n numbering failed")
    }

    $squeezed = Invoke-Cat @("-r", $basic)
    $lines = $squeezed.Output -replace "`r", "" -split "`n"
    $emptyRun = 0
    foreach ($line in $lines) {
        if ($line -eq "") { $emptyRun++ }
        elseif ($emptyRun -gt 1) { Fail("-r did not squeeze repeated blank lines"); break }
        else { $emptyRun = 0 }
    }

    $visible = Invoke-Cat @("-vte", $basic)
    if ($visible.Output -notmatch "B\^IC" -or
        $visible.Output -notmatch "\^M" -or
        $visible.Output -notmatch "\^?" -or
        $visible.Output -notmatch "M-") {
        Fail("-vte formatting failed")
    }

    $json = Invoke-Cat @("--json", $basic)
    if ($json.Code -ne 0) { Fail("--json returned $($json.Code)") }
    $jsonLines = $json.Output -split "`r?`n" | Where-Object { $_ }
    if ($jsonLines[0] -ne '{"line":1,"content":"A"}') {
        Fail("--json first line was incorrect")
    }
    $jsonLines | ForEach-Object {
        try { $_ | ConvertFrom-Json | Out-Null }
        catch { Fail("--json emitted invalid JSON: $_") }
    }
    if (($json.Output -notmatch "\\u007F") -or
        ($json.Output -notmatch "\\u0080")) {
        Fail("--json did not escape high/control bytes")
    }

    $jsonA = Join-Path $fixture "json-a.txt"
    $jsonB = Join-Path $fixture "json-b.txt"
    [IO.File]::WriteAllBytes($jsonA, [byte[]](65))
    [IO.File]::WriteAllBytes($jsonB, [byte[]](66, 10))
    $joinedJson = Invoke-Cat @("--json", $jsonA, $jsonB)
    if ($joinedJson.Output -ne '{"line":1,"content":"AB"}' -and
        $joinedJson.Output.Trim() -ne '{"line":1,"content":"AB"}') {
        Fail("--json did not preserve a logical line across file boundaries")
    }

    $missing = Join-Path $fixture "missing.txt"
    $normalError = Invoke-Cat @($missing)
    if ($normalError.Code -eq 0 -or $normalError.Output -notmatch "No such file") {
        Fail("missing-file reporting failed")
    }
    $silentError = Invoke-Cat @("-s", $missing, $basic)
    if ($silentError.Code -eq 0 -or $silentError.Output -match "missing\.txt") {
        Fail("-s silent-error behavior failed")
    }

    $helpAfterFile = Invoke-Cat @($basic, "--help")
    if ($helpAfterFile.Code -ne 0 -or
        $helpAfterFile.Output -notmatch "Usage: cat" -or
        $helpAfterFile.Output -match "(?m)^A$") {
        Fail("--help after an operand should exit before copying data")
    }

    $badOption = Invoke-Cat @("--definitely-invalid")
    if ($badOption.Code -eq 0 -or $badOption.Output -notmatch "invalid option") {
        Fail("invalid option was accepted")
    }
} finally {
    Remove-Item -LiteralPath $fixture -Recurse -Force -ErrorAction SilentlyContinue
}

if ($failures.Count) {
    $failures | ForEach-Object { Write-Error $_ }
    exit 1
}

Write-Host "cat regression tests passed"
