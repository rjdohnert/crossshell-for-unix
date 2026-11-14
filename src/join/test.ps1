$ErrorActionPreference = "Continue"
$exe = Join-Path $PSScriptRoot "..\..\bin\join.exe"
if (-not (Test-Path -LiteralPath $exe)) { throw "Build bin\join.exe before running this test." }

$testDir = Join-Path ([System.IO.Path]::GetTempPath()) ("join-test-" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $testDir | Out-Null
$left = Join-Path $testDir "left.txt"
$right = Join-Path $testDir "right.txt"
$emptyLeft = Join-Path $testDir "empty-left.txt"
$emptyRight = Join-Path $testDir "empty-right.txt"
try {
    [System.IO.File]::WriteAllLines($left, @("a one", "a two", "b unmatched"), [System.Text.Encoding]::ASCII)
    [System.IO.File]::WriteAllLines($right, @("a x", "a y", "c unmatched"), [System.Text.Encoding]::ASCII)
    $result = [string]::Join("`n", @(& $exe --json -a 2 $left $right))
    if ($LASTEXITCODE -ne 0) { throw "join failed: $result" }
    $json = $result | ConvertFrom-Json
    $expected = "a one x`na one y`na two x`na two y`nc unmatched`n"
    if ($json.joined -cne $expected) { throw "Duplicate or unpaired records were not preserved." }

    [System.IO.File]::WriteAllLines($emptyLeft, @(",left"), [System.Text.Encoding]::ASCII)
    [System.IO.File]::WriteAllLines($emptyRight, @(",right"), [System.Text.Encoding]::ASCII)
    $emptyOutput = @(& $exe -t "," $emptyLeft $emptyRight)
    if ($LASTEXITCODE -ne 0 -or $emptyOutput -notcontains ",left,right") {
        throw "An empty delimiter-separated key did not match correctly."
    }

    & $exe -1 0 $left $right 2>&1 | Out-Null
    if ($LASTEXITCODE -eq 0) { throw "join accepted a zero field index." }
    & $exe $left (Join-Path $testDir "missing.txt") 2>&1 | Out-Null
    if ($LASTEXITCODE -eq 0) { throw "join accepted a missing input file." }
    Write-Host "join tests passed."
}
finally {
    Remove-Item -LiteralPath $left, $right, $emptyLeft, $emptyRight -Force -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $testDir -Force -ErrorAction SilentlyContinue
}
$global:LASTEXITCODE = 0
