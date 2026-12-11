param(
    [string]$Executable
)

$ErrorActionPreference = "Stop"
$grepExe = if ($Executable) {
    (Resolve-Path -LiteralPath $Executable).Path
} else {
    Join-Path $PSScriptRoot "..\..\bin\grep.exe"
}
if (-not (Test-Path -LiteralPath $grepExe)) {
    throw "grep.exe not found. Run build.ps1 first."
}

$testDirectory = Join-Path $PSScriptRoot (".grep-tests-" + [guid]::NewGuid().ToString("N"))
[void][System.IO.Directory]::CreateDirectory($testDirectory)
$utf8NoBom = New-Object System.Text.UTF8Encoding($false)
$script:testCount = 0

function Invoke-TextGrep {
    param([string[]]$Arguments, [string[]]$InputLines = @())
    $script:lastStderr = ""
    $stdout = @($InputLines | & $script:grepExe @Arguments 2>$null)
    return [pscustomobject]@{
        ExitCode = $LASTEXITCODE
        Output = ($stdout -join "`n")
    }
}

function Assert-Grep {
    param(
        [string]$Name,
        [string[]]$Arguments,
        [string[]]$InputLines = @(),
        [string[]]$ExpectedOutput = @(),
        [int]$ExpectedExit = 0
    )
    $actual = Invoke-TextGrep -Arguments $Arguments -InputLines $InputLines
    $expectedText = $ExpectedOutput -join "`n"
    if ($actual.ExitCode -ne $ExpectedExit -or $actual.Output -cne $expectedText) {
        throw "$Name failed. Expected exit $ExpectedExit/output '$expectedText'; got exit $($actual.ExitCode)/output '$($actual.Output)'."
    }
    $script:testCount++
}

function Assert-GrepContains {
    param(
        [string]$Name,
        [string[]]$Arguments,
        [string[]]$ExpectedText,
        [int[]]$AllowedExit = @(0)
    )
    $lines = @(& $script:grepExe @Arguments 2>$null)
    $exit = $LASTEXITCODE
    $text = $lines -join "`n"
    if ($AllowedExit -notcontains $exit -or
        @($ExpectedText | Where-Object { $text -cnotlike "*$_*" }).Count -ne 0) {
        throw "$Name failed. Exit $exit/output '$text'."
    }
    $script:testCount++
}

function Assert-Diagnostic {
    param([string]$Name, [string[]]$Arguments, [string]$Diagnostic, [int]$ExpectedExit = 2)
    $lines = @(& $script:grepExe @Arguments 2>&1)
    $exit = $LASTEXITCODE
    $text = $lines -join "`n"
    if ($exit -ne $ExpectedExit -or $text -cnotlike "*$Diagnostic*") {
        throw "$Name failed. Expected exit $ExpectedExit and '$Diagnostic'; got $exit/'$text'."
    }
    $script:testCount++
}

try {
    Assert-Grep "default BRE literal alternation" @("a|b") @("a", "b", "a|b") @("a|b")
    Assert-Grep "BRE escaped alternation" @("a\|b") @("a", "b", "c") @("a", "b")
    Assert-Grep "BRE escaped group and back-reference" @("\(ab\)\1") @("ab", "abab", "abaa") @("abab")
    Assert-Grep "BRE escaped interval" @("a\{2,3\}") @("a", "aa", "aaaa") @("aa", "aaaa")
    Assert-Grep "ERE alternation and interval" @("-E", "a(b|c){2}") @("abb", "acb", "a") @("abb", "acb")
    Assert-Grep "POSIX character class" @("-E", "[[:digit:]]+") @("abc", "x7") @("x7")
    Assert-Grep "fixed strings" @("-F", "a.b") @("axb", "a.b") @("a.b")
    Assert-Grep "fixed case insensitive" @("-F", "-i", "A.B") @("a.b", "axb") @("a.b")
    Assert-Grep "legacy y alias" @("-F", "-y", "HIT") @("hit") @("hit")
    Assert-Grep "whole word" @("-w", "hit") @("hit", "hitter", "pre-hit-post") @("hit", "pre-hit-post")
    Assert-Grep "whole line" @("-x", "hit") @("hit", "hit now") @("hit")
    Assert-Grep "invert" @("-v", "hit") @("hit", "miss") @("miss")
    Assert-Diagnostic "invalid ERE" @("-E", "[") "invalid regular expression"
    Assert-Diagnostic "invalid JSON predicate" @("--where", ".x ==") "invalid predicate expression"
    Assert-Grep "PCRE subset" @("-P", "\d+") @("x123") @("x123")
    Assert-Diagnostic "invalid directory action" @("-d", "delete", "x") "invalid action"
    Assert-Diagnostic "invalid device action" @("-D", "recurse", "x") "invalid action"
    Assert-Diagnostic "invalid binary action" @("--binary-files=maybe", "x") "invalid argument"
    Assert-Diagnostic "unsupported binary mode" @("-U", "x") "unsupported"
    Assert-Diagnostic "invalid negative count" @("-m", "-1", "x") "invalid non-negative"
    Assert-Diagnostic "missing option argument" @("-A") "requires an argument"
    Assert-Diagnostic "unknown option" @("--definitely-unknown") "unknown option"

    $patternFile = Join-Path $testDirectory "patterns.txt"
    [System.IO.File]::WriteAllText($patternFile, "one`r`ntwo`r`n", $utf8NoBom)
    Assert-Grep "repeatable pattern and pattern file" @("-f", $patternFile, "-e", "three") `
        @("one", "two", "three", "four") @("one", "two", "three")
    Assert-Diagnostic "missing pattern file" @("-f", (Join-Path $testDirectory "missing.txt")) "cannot open pattern file"

    Assert-Grep "only matching" @("-o", "hit") @("hit hit", "miss") @("hit", "hit")
    Assert-Grep "only matching with filename" @("-H", "-n", "-o", "hit") @("hit hit") `
        @("(standard input):1:hit", "(standard input):1:hit")
    Assert-Grep "count precedence" @("-c", "-o", "hit") @("hit hit", "miss") @("1")
    Assert-Grep "max count" @("-c", "-m", "1", "hit") @("hit", "hit") @("1")
    Assert-Grep "max count zero" @("-c", "-m", "0", "hit") @("hit") @("0") 1
    Assert-Grep "quiet suppression" @("-q", "-c", "-o", "hit") @("hit") @()
    Assert-Grep "quiet no match" @("-q", "missing") @("hit") @() 1

    $inputFile = Join-Path $testDirectory "input.txt"
    [System.IO.File]::WriteAllText($inputFile, "hit`nmiss`n", $utf8NoBom)
    Assert-Grep "files with matches precedence" @("-l", "-c", "hit", $inputFile) @() @($inputFile)
    Assert-Grep "files without match" @("-L", "absent", $inputFile) @() @($inputFile)
    Assert-Grep "forced filename" @("-H", "hit", $inputFile) @() @("$inputFile`:hit")
    Assert-Grep "suppressed filename" @("-h", "hit", $inputFile) @() @("hit")
    Assert-Grep "line number" @("-n", "hit", $inputFile) @() @("1:hit")
    Assert-Grep "filename count" @("-c", "hit", $inputFile) @() @("1")

    $lfFile = Join-Path $testDirectory "lf.txt"
    $crlfFile = Join-Path $testDirectory "crlf.txt"
    [System.IO.File]::WriteAllBytes($lfFile, [byte[]][char[]]"first`nhit")
    [System.IO.File]::WriteAllBytes($crlfFile, [byte[]][char[]]"one`r`nhit`r`nlast")
    Assert-Grep "LF no-final-newline offset" @("-b", "-n", "hit", $lfFile) @() @("6:2:hit")
    Assert-Grep "CRLF offsets and no-final-newline" @("-E", "-b", "-n", "hit|last", $crlfFile) @() `
        @("5:2:hit", "10:3:last")

    $binaryFile = Join-Path $testDirectory "binary.dat"
    [System.IO.File]::WriteAllBytes($binaryFile, [byte[]](97, 0, 10, 104, 105, 116, 10))
    Assert-Grep "binary default message" @("hit", $binaryFile) @() @("Binary file $binaryFile matches")
    Assert-Grep "binary text mode" @("-a", "-b", "-n", "hit", $binaryFile) @() @("3:2:hit")
    Assert-Grep "binary files text" @("--binary-files=text", "-b", "-n", "hit", $binaryFile) @() @("3:2:hit")
    Assert-Grep "binary ignored with I" @("-I", "hit", $binaryFile) @() @() 1
    Assert-Grep "binary ignored with long option" @("--binary-files=without-match", "hit", $binaryFile) @() @() 1
    Assert-Grep "binary file listing" @("-l", "hit", $binaryFile) @() @($binaryFile)
    Assert-Grep "binary files-without-match with I" @("-I", "-L", "hit", $binaryFile) @() @($binaryFile)
    $controlBinaryFile = Join-Path $testDirectory "control-binary.dat"
    [System.IO.File]::WriteAllBytes($controlBinaryFile, [byte[]](104, 105, 116, 10, 1, 120))
    Assert-Grep "binary control-byte detection" @("hit", $controlBinaryFile) @() `
        @("Binary file $controlBinaryFile matches")
    $invalidUtf8File = Join-Path $testDirectory "invalid-utf8.dat"
    [System.IO.File]::WriteAllBytes($invalidUtf8File, [byte[]](104, 105, 116, 10, 0xC3, 0x28))
    Assert-Grep "binary invalid UTF-8 detection" @("hit", $invalidUtf8File) @() `
        @("Binary file $invalidUtf8File matches")
    $replacementFile = Join-Path $testDirectory "replacement-character.txt"
    [System.IO.File]::WriteAllText($replacementFile,
        "hit " + [char]0xFFFD + "`n", $utf8NoBom)
    Assert-Grep "valid replacement character remains text" @("hit", $replacementFile) @() `
        @("hit " + [char]0xFFFD)

    Assert-Grep "suppressed I/O diagnostic" @("-s", "missing", (Join-Path $testDirectory "absent.txt")) @() @() 2
    Assert-Grep "device skip" @("-D", "skip", "hit", "NUL") @() @() 1

    $contextFile = Join-Path $testDirectory "context.txt"
    [System.IO.File]::WriteAllText($contextFile, "zero`nhit`nctx`ngap`nhit`ntail", $utf8NoBom)
    Assert-Grep "after context groups" @("-A", "1", "hit", $contextFile) @() `
        @("hit", "ctx", "--", "hit", "tail")
    Assert-Grep "before context groups" @("-B", "1", "hit", $contextFile) @() `
        @("zero", "hit", "--", "gap", "hit")
    Assert-Grep "overlapping context merges" @("-C", "2", "hit", $contextFile) @() `
        @("zero", "hit", "ctx", "gap", "hit", "tail")

    $nullOutput = Join-Path $testDirectory "null-output.bin"
    Start-Process -FilePath $grepExe -ArgumentList @("-Z", "-l", "hit", $inputFile) `
        -RedirectStandardOutput $nullOutput -Wait -NoNewWindow
    $nullBytes = [System.IO.File]::ReadAllBytes($nullOutput)
    if ($nullBytes.Length -ne ([System.Text.Encoding]::UTF8.GetByteCount($inputFile) + 1) -or
        $nullBytes[$nullBytes.Length - 1] -ne 0) {
        throw "-Z did not NUL-terminate the file name."
    }
    $script:testCount++

    $tree = Join-Path $testDirectory "tree"
    $vendor = Join-Path $tree "vendor"
    [void][System.IO.Directory]::CreateDirectory($vendor)
    $keep = Join-Path $tree "keep.txt"
    $log = Join-Path $tree "skip.log"
    $hidden = Join-Path $vendor "hidden.txt"
    [System.IO.File]::WriteAllText($keep, "needle`n", $utf8NoBom)
    [System.IO.File]::WriteAllText($log, "needle`n", $utf8NoBom)
    [System.IO.File]::WriteAllText($hidden, "needle`n", $utf8NoBom)
    Assert-GrepContains "recursive include exclusion" @("-r", "--include=*.txt", "--exclude=keep.txt", "needle", $tree) `
        @(($hidden + ":needle"))
    Assert-Grep -Name "recursive excluded directory" `
        -Arguments @("-r", "--exclude-dir=vendor", "--exclude=*.log", "needle", $tree) `
        -ExpectedOutput @(($keep + ":needle"))
    Assert-Grep -Name "directory recurse action" `
        -Arguments @("-d", "recurse", "--include=*.log", "needle", $tree) `
        -ExpectedOutput @(($log + ":needle"))
    Assert-Grep "directory skip action" @("-d", "skip", "needle", $tree) @() @() 1
    Assert-Diagnostic "directory read action" @("-d", "read", "needle", $tree) "Is a directory"

    $linkTarget = Join-Path $testDirectory "link-target"
    $linkRoot = Join-Path $testDirectory "link-root"
    [void][System.IO.Directory]::CreateDirectory($linkTarget)
    [void][System.IO.Directory]::CreateDirectory($linkRoot)
    $linkFile = Join-Path $linkTarget "linked.txt"
    [System.IO.File]::WriteAllText($linkFile, "linked-needle`n", $utf8NoBom)
    New-Item -ItemType Junction -Path (Join-Path $linkRoot "link") -Target $linkTarget | Out-Null
    Assert-Grep "recursive default skips directory junction" @("-r", "linked-needle", $linkRoot) @() @() 1
    Assert-GrepContains "dereference recursive directory junction" `
        @("-R", "linked-needle", $linkRoot) @("linked-needle")
    cmd.exe /d /c mklink /J (Join-Path $linkTarget "cycle") $linkRoot *> $null
    Assert-GrepContains "dereference recursion detects cycles" `
        @("-R", "linked-needle", $linkRoot) @("linked-needle")

    $jsonFile = Join-Path $testDirectory "objects.jsonl"
    [System.IO.File]::WriteAllText($jsonFile, '{"name":"alpha","ok":true,"value":3}' + "`n" +
        '{"name":"beta","ok":false,"value":9}' + "`nplain`n", $utf8NoBom)
    Assert-Grep "JSON key path" @("-j", "-k", ".name", "alp", $jsonFile) @() `
        @('{"name":"alpha","ok":true,"value":3}')
    Assert-Grep "JSON where and extract" @("-j", "--where", ".ok == true", "--extract", ".name", $jsonFile) `
        @() @("alpha")
    Assert-Grep "JSON logical predicate" @("-j", "--where", ".ok == false && .value >= 8", "--extract", ".name", $jsonFile) `
        @() @("beta")
    Assert-Grep "JSON only ignores text" @("-j", "plain", $jsonFile) @() @() 1

    $unicodeFile = Join-Path $testDirectory "unicode.txt"
    [System.IO.File]::WriteAllText($unicodeFile,
        ([char]0x00E9 + "lan`n" + [char]0x03B1 + "beta`n"), $utf8NoBom)
    Assert-Grep "Unicode whole word" @("-w", ([char]0x03B1 + "beta"), $unicodeFile) @() `
        @([char]0x03B1 + "beta")
    Assert-Grep "Unicode POSIX alpha class" @("-E", "[[:alpha:]]+", $unicodeFile) @() `
        @(([char]0x00E9 + "lan"), ([char]0x03B1 + "beta"))
    Assert-Grep "Unicode fixed ignore case" @("-F", "-i", "ÉLAN", $unicodeFile) @() `
        @([char]0x00E9 + "lan")
    $astral = [char]::ConvertFromUtf32(0x1F600)
    $astralFile = Join-Path $testDirectory "astral.txt"
    [System.IO.File]::WriteAllText($astralFile, $astral + "`n", $utf8NoBom)
    Assert-Grep "supplementary scalar is one regex character" @("-E", "-x", ".", $astralFile) `
        @() @($astral)
    Assert-Grep "supplementary scalar literal quantifier" @("-E", "-x", "$astral+", $astralFile) `
        @() @($astral)
    Assert-Grep "supplementary scalar character class" @("-E", "-x", "[$astral]", $astralFile) `
        @() @($astral)
    Assert-Grep "negated class treats supplementary scalar atomically" `
        @("-E", "-x", "[^x]", $astralFile) @() @($astral)
    $equivalenceFile = Join-Path $testDirectory "equivalence.txt"
    [System.IO.File]::WriteAllText($equivalenceFile, ([char]0x00C1 + "`n"), $utf8NoBom)
    Assert-Grep "POSIX locale equivalence" @("[[=a=]]", $equivalenceFile) @() `
        @([char]0x00C1)
    Assert-Grep "POSIX locale collation range" @("-E", "^[a-z]+$", $equivalenceFile) @() `
        @([char]0x00C1)
    $pcreFile = Join-Path $testDirectory "pcre.txt"
    [System.IO.File]::WriteAllText($pcreFile, "same-same 42`n", $utf8NoBom)
    Assert-Grep "PCRE named capture and back-reference" `
        @("-P", "-o", "(?<word>[a-z]+)-\k<word>") @("same-same 42") @("same-same")
    Assert-Grep "PCRE Unicode character class" `
        @("-P", "-o", "\w+-\w+", $pcreFile) @() @("same-same")
    Assert-Grep "PCRE lookahead" @("-P", "-o", "same(?=-same)", $pcreFile) @() @("same")
    Assert-Grep "PCRE lookbehind" @("-P", "-o", "(?<=same-)same", $pcreFile) @() @("same")
    $unicodePcreFile = Join-Path $testDirectory "pcre-unicode.txt"
    [System.IO.File]::WriteAllText($unicodePcreFile,
        ([char]0x03B1 + "-" + [char]0x03B2 + "`n"), $utf8NoBom)
    Assert-Grep "PCRE Unicode word class" `
        @("-P", "-o", "\w+-\w+", $unicodePcreFile) @() @([char]0x03B1 + "-" + [char]0x03B2)
    Assert-Grep "PCRE Unicode property" `
        @("-P", "-o", "\p{L}+-\p{L}+", $unicodePcreFile) @() @([char]0x03B1 + "-" + [char]0x03B2)
    Assert-Grep "PCRE Unicode code point escape" `
        @("-P", "-o", "\x{1F600}", $astralFile) @() @($astral)

    $colored = @("red" | & $grepExe "--color=always" "red")
    if (-not ($colored -join "").Contains("$([char]27)[1;31mred")) {
        throw "forced color failed to emit a colored match."
    }
    $script:testCount++
    $automatic = @("red" | & $grepExe "--color=auto" "red")
    if (($automatic -join "") -cne "red") { throw "redirected auto color did not disable ANSI output." }
    $script:testCount++

    $help = @(& $grepExe "--help")
    if ($LASTEXITCODE -ne 0 -or ($help -join "`n") -cnotlike "*PCRE-compatible regular expressions*") {
        throw "help did not document -P."
    }
    $script:testCount++

    if ([System.Environment]::OSVersion.Platform -eq [System.PlatformID]::Win32NT) {
        Assert-Diagnostic "registry invalid root" @("--registry", "BADROOT\Key", ".") "invalid registry root"
        $registryResult = & $grepExe "--registry" "HKCU\Environment" "."
        $registryExit = $LASTEXITCODE
        if ($registryExit -eq 2) { throw "valid registry key could not be read." }
        $script:testCount++
        & $grepExe "--wmi" "SELECT Name FROM Win32_OperatingSystem" "." *> $null
        if ($LASTEXITCODE -eq 2) { throw "WMI system query failed unexpectedly." }
        $script:testCount++
    }

    Write-Host "All $script:testCount grep regression tests passed."
} finally {
    if (Test-Path -LiteralPath $testDirectory) {
        Remove-Item -LiteralPath $testDirectory -Recurse -Force
    }
}
