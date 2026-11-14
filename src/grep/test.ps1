$ErrorActionPreference = "Stop"
$grepExe = Join-Path $PSScriptRoot "..\..\bin\grep.exe"
if (-not (Test-Path -LiteralPath $grepExe)) {
    throw "grep.exe not found. Run build.ps1 first."
}

$testDirectory = Join-Path ([System.IO.Path]::GetTempPath()) ("crossshell-grep-" + [guid]::NewGuid().ToString("N"))
[void][System.IO.Directory]::CreateDirectory($testDirectory)
$patternFile = Join-Path $testDirectory "patterns.txt"
$inputFile = Join-Path $testDirectory "input.txt"
$utf8NoBom = New-Object System.Text.UTF8Encoding($false)

function Assert-Grep {
    param(
        [string]$Name,
        [string[]]$Arguments,
        [string[]]$InputLines,
        [string[]]$ExpectedOutput,
        [int]$ExpectedExit = 0
    )

    $actualOutput = @($InputLines | & $script:grepExe @Arguments 2>$null)
    $actualExit = $LASTEXITCODE
    $actualText = $actualOutput -join "`n"
    $expectedText = $ExpectedOutput -join "`n"
    if ($actualExit -ne $ExpectedExit -or $actualText -cne $expectedText) {
        throw "$Name failed. Expected exit $ExpectedExit/output '$expectedText'; got exit $actualExit/output '$actualText'."
    }
}

try {
    $invalidOutput = @("anything" | & $grepExe "-E" "[" 2>&1)
    $invalidExit = $LASTEXITCODE
    if ($invalidExit -ne 2 -or ($invalidOutput -join "`n") -notmatch "invalid regular expression") {
        throw "invalid ERE failed to report the pattern error and return status 2."
    }
    Assert-Grep "default BRE" @("a|b") @("a", "b", "a|b") @("a|b")
    Assert-Grep "extended ERE" @("-E", "a|b") @("a", "b", "a|b") @("a", "b", "a|b")
    Assert-Grep "fixed strings" @("-F", "a.b") @("axb", "a.b") @("a.b")
    Assert-Grep "case-insensitive fixed strings" @("-F", "-i", "A.B") @("a.b", "axb") @("a.b")

    [System.IO.File]::WriteAllText($patternFile, "one`ntwo`n", $utf8NoBom)
    Assert-Grep "pattern file" @("-f", $patternFile) @("one", "two", "three") @("one", "two")
    Assert-Grep "missing pattern file" @("-f", (Join-Path $testDirectory "missing.txt")) @("line") @() 2

    Assert-Grep "only matching" @("-o", "hit") @("hit hit", "miss") @("hit", "hit")
    Assert-Grep "count takes precedence over only matching" @("-c", "-o", "hit") @("hit hit", "miss") @("1")
    Assert-Grep "max count applies to counts" @("-c", "-m", "1", "hit") @("hit", "hit") @("1")
    Assert-Grep "quiet suppresses output" @("-q", "-c", "-o", "hit") @("hit") @()

    [System.IO.File]::WriteAllText($inputFile, "hit`nmiss`n", $utf8NoBom)
    Assert-Grep "files-with-matches precedence" @("-l", "-c", "hit", $inputFile) @() @($inputFile)

    Write-Host "All grep regression tests passed."
} finally {
    foreach ($path in @($patternFile, $inputFile)) {
        if (Test-Path -LiteralPath $path) {
            Remove-Item -LiteralPath $path -Force
        }
    }
    if (Test-Path -LiteralPath $testDirectory) {
        Remove-Item -LiteralPath $testDirectory
    }
}
