$ErrorActionPreference = "Continue"
$exe = Join-Path $PSScriptRoot "..\..\bin\less.exe"
if (-not (Test-Path -LiteralPath $exe)) { throw "Build bin\less.exe before running this test." }

$testDir = Join-Path ([System.IO.Path]::GetTempPath()) ("less-test-" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $testDir | Out-Null
$inputFile = Join-Path $testDir "input.txt"
$outputFile = Join-Path $testDir "output.txt"
try {
    [System.IO.File]::WriteAllLines($inputFile, @("first", "second"), [System.Text.Encoding]::ASCII)
    & $exe -N $inputFile > $outputFile
    if ($LASTEXITCODE -ne 0) { throw "less failed while copying input." }
    $output = @([System.IO.File]::ReadAllLines($outputFile) | Where-Object { $_ -ne "" })
    if ($output.Count -ne 2 -or $output[0] -ne "1 first" -or $output[1] -ne "2 second") {
        throw "less did not apply line numbers to redirected output."
    }

    & $exe --help *> $null
    if ($LASTEXITCODE -ne 0) { throw "less --help failed." }
    & $exe --unsupported 2>&1 | Out-Null
    if ($LASTEXITCODE -eq 0) { throw "less accepted an unsupported option." }
    & $exe (Join-Path $testDir "missing.txt") 2>&1 | Out-Null
    if ($LASTEXITCODE -eq 0) { throw "less reported success for a missing file." }
    Write-Host "less tests passed."
}
finally {
    Remove-Item -LiteralPath $inputFile, $outputFile -Force -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $testDir -Force -ErrorAction SilentlyContinue
}
$global:LASTEXITCODE = 0
