$ErrorActionPreference = "Stop"
$sedExe = Join-Path $PSScriptRoot "..\..\bin\sed.exe"
if (-not (Test-Path -LiteralPath $sedExe)) {
    throw "sed.exe not found. Run build.ps1 first."
}

$testDirectory = Join-Path ([System.IO.Path]::GetTempPath()) ("crossshell-sed-" + [guid]::NewGuid().ToString("N"))
[void][System.IO.Directory]::CreateDirectory($testDirectory)
$utf8NoBom = New-Object System.Text.UTF8Encoding($false)

function Assert-Sed {
    param(
        [string]$Name,
        [string[]]$Arguments,
        [string[]]$InputLines,
        [string[]]$ExpectedOutput,
        [int]$ExpectedExit = 0
    )

    $actualOutput = @($InputLines | & $script:sedExe @Arguments 2>$null)
    $actualExit = $LASTEXITCODE
    $actualText = $actualOutput -join "`n"
    $expectedText = $ExpectedOutput -join "`n"
    if ($actualExit -ne $ExpectedExit -or $actualText -cne $expectedText) {
        throw "$Name failed. Expected exit $ExpectedExit/output '$expectedText'; got exit $actualExit/output '$actualText'."
    }
}

try {
    $invalidCommand = @("line" | & $sedExe "bogus" 2>&1)
    if ($LASTEXITCODE -ne 2 -or ($invalidCommand -join "`n") -notmatch "unknown or malformed command") {
        throw "Unknown command was not reported with exit status 2."
    }
    Assert-Sed "malformed address" @("2,") @("first", "second") @() 2
    Assert-Sed "basic regular expressions" @("s/a|b/X/") @("a", "b", "a|b") @("a", "b", "X")
    Assert-Sed "extended regular expressions" @("-E", "s/a|b/X/") @("a", "b", "a|b") @("X", "X", "X|b")
    Assert-Sed "invalid regex reports error" @("-E", "s/[a-/X/") @("line") @() 2
    Assert-Sed "address regex mode" @("-E", "/a|b/d") @("a", "b", "keep") @("keep")
    Assert-Sed "quiet print command" @("-n", "s/foo/bar/p") @("foo", "other") @("bar")
    Assert-Sed "unsupported flags fail explicitly" @("--sandbox", "s/x/y/") @("x") @() 2

    $firstInputFile = Join-Path $testDirectory "first.txt"
    $secondInputFile = Join-Path $testDirectory "second.txt"
    [System.IO.File]::WriteAllText($firstInputFile, "one`n", $utf8NoBom)
    [System.IO.File]::WriteAllText($secondInputFile, "two`n", $utf8NoBom)
    Assert-Sed "line addresses continue across files" @("1d", $firstInputFile, $secondInputFile) @() @("two")
    Assert-Sed "separate file line addresses" @("-s", "1d", $firstInputFile, $secondInputFile) @() @()

    $quitInputFile = Join-Path $testDirectory "quit.txt"
    [System.IO.File]::WriteAllText($quitInputFile, "one`ntwo`n", $utf8NoBom)
    Assert-Sed "quit stops subsequent files" @("1q", $quitInputFile, $secondInputFile) @() @("one")

    $inPlaceFile = Join-Path $testDirectory "inplace.txt"
    $backupFile = "$inPlaceFile.bak"
    [System.IO.File]::WriteAllText($inPlaceFile, "cat dog cat`n", $utf8NoBom)
    $null = & $sedExe "-i.bak" "s/cat/fox/g" $inPlaceFile 2>$null
    if ($LASTEXITCODE -ne 0) { throw "In-place substitution with backup failed." }
    if ([System.IO.File]::ReadAllText($inPlaceFile) -cne "fox dog fox`n") {
        throw "In-place substitution did not update the original file."
    }
    if ([System.IO.File]::ReadAllText($backupFile) -cne "cat dog cat`n") {
        throw "In-place backup did not preserve the original file."
    }

    $jsonFile = Join-Path $testDirectory "predicate.txt"
    [System.IO.File]::WriteAllText($jsonFile, '{"flag":true}' + "`n", $utf8NoBom)
    $null = & $sedExe "-i" '.flag: set .flag = "updated"' $jsonFile 2>$null
    $expectedJson = '{"flag": "updated"}' + "`n"
    if ($LASTEXITCODE -ne 0 -or [System.IO.File]::ReadAllText($jsonFile) -cne $expectedJson) {
        throw "A script beginning with a dot was mistaken for an -i backup suffix."
    }

    $backupFailureFile = Join-Path $testDirectory "backup-failure.txt"
    [System.IO.File]::WriteAllText($backupFailureFile, "unchanged`n", $utf8NoBom)
    [void][System.IO.Directory]::CreateDirectory("$backupFailureFile.bak")
    $null = & $sedExe "-i.bak" "s/unchanged/changed/" $backupFailureFile 2>$null
    if ($LASTEXITCODE -ne 2) { throw "Backup failure did not produce exit status 2." }
    if ([System.IO.File]::ReadAllText($backupFailureFile) -cne "unchanged`n") {
        throw "The original file changed after backup creation failed."
    }

    Write-Host "All sed regression tests passed."
} finally {
    if (Test-Path -LiteralPath $testDirectory) {
        Get-ChildItem -LiteralPath $testDirectory -Force | ForEach-Object {
            if ($_.PSIsContainer) {
                    Remove-Item -LiteralPath $_.FullName -Force
            } else {
                Remove-Item -LiteralPath $_.FullName -Force
            }
        }
        Remove-Item -LiteralPath $testDirectory
    }
}
