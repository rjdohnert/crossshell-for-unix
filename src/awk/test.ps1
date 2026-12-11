$ErrorActionPreference = "Stop"
$scriptRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$exe = Join-Path $scriptRoot "awk.exe"
$fixtures = Join-Path $scriptRoot "fixtures"
$work = Join-Path $scriptRoot "test-work"
$failures = 0
$tests = 0

if (!(Test-Path $exe)) { throw "Build awk.exe before running tests." }
New-Item -ItemType Directory -Path $work -Force | Out-Null

function Invoke-Awk {
    param(
        [string[]]$Arguments,
        [string]$InputText = "",
        [string]$InputFile = "",
        [int]$ExpectedExit = 0
    )
    $script:tests++
    if ($InputFile) { $Arguments += $InputFile }
    $psi = [System.Diagnostics.ProcessStartInfo]::new()
    $psi.FileName = $exe
    $psi.UseShellExecute = $false
    $psi.RedirectStandardInput = $true
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    foreach ($argument in $Arguments) { [void]$psi.ArgumentList.Add($argument) }
    $process = [System.Diagnostics.Process]::new()
    $process.StartInfo = $psi
    [void]$process.Start()
    $stdoutTask = $process.StandardOutput.ReadToEndAsync()
    $stderrTask = $process.StandardError.ReadToEndAsync()
    $process.StandardInput.Write($InputText)
    $process.StandardInput.Close()
    $process.WaitForExit()
    $stdout = ($stdoutTask.GetAwaiter().GetResult() -replace "`r`n", "`n").TrimEnd("`r", "`n")
    $errors = ($stderrTask.GetAwaiter().GetResult() -replace "`r`n", "`n").TrimEnd("`r", "`n")
    $code = $process.ExitCode
    if ($code -ne $ExpectedExit) {
        throw "unexpected exit $code (expected $ExpectedExit); stderr: $errors; stdout: $stdout"
    }
    return [pscustomobject]@{ Stdout = $stdout; Stderr = $errors; Exit = $code }
}

function Assert-Equal {
    param($Actual, $Expected, [string]$Name)
    $script:tests++
    if ([string]$Actual -ne [string]$Expected) {
        Write-Host "FAIL: $Name" -ForegroundColor Red
        Write-Host " expected: [$Expected]"
        Write-Host " actual:   [$Actual]"
        $script:failures++
    }
}

try {
    $records = Get-Content (Join-Path $fixtures "records.txt") -Raw
    $basic = Invoke-Awk -Arguments @('{ print $2, NR }') -InputText $records
    Assert-Equal $basic.Stdout "one 1`nthree 2`nfive 3" "fields and counters"
    $filter = Invoke-Awk -Arguments @("-c", '$1 == "bravo"', "-F", " ") -InputFile (Join-Path $fixtures "records.txt")
    Assert-Equal $filter.Stdout "bravo three" "condition option filters files"
    $extraAction = Invoke-Awk -Arguments @("-e", '{ print $1 }', "-p", 'print NR') -InputText "a`nb"
    Assert-Equal $extraAction.Stdout "a`n1`nb`n2" "print option augments rules"

    $blocks = Invoke-Awk -Arguments @('BEGIN { print "BEGIN" } { x += $2; print $1, x } END { print NR }') -InputText "a 2`nb 3"
    Assert-Equal $blocks.Stdout "BEGIN`na 2`nb 5`n2" "BEGIN END and actions"

    $conditions = Invoke-Awk -Arguments @('{ if ($2 >= 3 && $1 !~ /z/) { print sprintf("[%s:%02d]", $1, $2) } else { print "skip" } }') -InputText "a 2`nb 4`nz 8"
    Assert-Equal $conditions.Stdout "skip`n[b:04]`nskip" "if else comparisons regex sprintf"

    $loops = Invoke-Awk -Arguments @('BEGIN { for (i=1; i<=3; i++) s += i; n=0; while(n<2) { s += n; n++ } print s }')
    Assert-Equal $loops.Stdout "7" "for while increment"

    $arrays = Invoke-Awk -Arguments @('BEGIN { split("a,b,c", a, ","); for (k in a) print k, a[k] }')
    Assert-Equal $arrays.Stdout "1 a`n2 b`n3 c" "split and associative arrays"

    $math = Invoke-Awk -Arguments @('BEGIN { print 2 + 3 * 4; print 10 - 3 - 2; print 2 ^ 3; print length("hé"), substr("héllo", 2, 2), index("banana","na"), tolower("AbC") }')
    Assert-Equal $math.Stdout "14`n5`n8`n2 él 3 abc" "precedence strings and functions"
    $separators = Invoke-Awk -Arguments @('-v', 'FS=:', '-v', 'OFS=|', 'BEGIN { FS=":" } { print $1, $2 }') -InputText "a:b"
    Assert-Equal $separators.Stdout "a|b" "mutable FS and OFS"

    $concat = Invoke-Awk -Arguments @('BEGIN { a="x"; print "<" a ">"; print "a" "b" }')
    Assert-Equal $concat.Stdout "<x>`nab" "concatenation"
    $escapes = Invoke-Awk -Arguments @('BEGIN { print "a\nb", sprintf("%s", "c\t41") }')
    Assert-Equal $escapes.Stdout "a`nb c`t41" "string escape decoding"

    $big = Invoke-Awk -Arguments @("-M", 'BEGIN { x=9007199254740993; x++; print x; print 999999999999999999 * 9; print -9007199254740993; print 9007199254740993 == 9007199254740992 }')
    Assert-Equal $big.Stdout "9007199254740994`n8999999999999999991`n-9007199254740993`nfalse" "arbitrary precision integers"

    $hex = Invoke-Awk -Arguments @("--non-decimal-data", 'BEGIN { print 0x10 + 1 }')
    Assert-Equal $hex.Stdout "17" "non-decimal data"

    $locale = Invoke-Awk -Arguments @("--use-lc-numeric", 'BEGIN { printf "%.2f\n", 1.5 }')
    Assert-Equal $locale.Stdout "1.50" "locale numeric mode"

    $csv = Invoke-Awk -Arguments @("--csv", "-H", '{ print $name ":" $score }') -InputFile (Join-Path $fixtures "scores.csv")
    Assert-Equal $csv.Stdout "Ada:10`nBo:12" "CSV and named headers"

    $json = Invoke-Awk -Arguments @("-j", '{ print .user.name, .items[0] }') -InputText '{"user":{"name":"Ada"},"items":[7]}'
    Assert-Equal $json.Stdout "Ada 7" "JSON paths"

    $fromFile = Invoke-Awk -Arguments @("-f", (Join-Path $fixtures "program.awk")) -InputText "red 2`nblue 5"
    Assert-Equal $fromFile.Stdout "loaded`nblue=5`n2" "script file loading"

    $include = Invoke-Awk -Arguments @("--include", (Join-Path $fixtures "include.awk"), "-e", 'END { print total }') -InputText "1`n2"
    Assert-Equal $include.Stdout "3" "include source"

    $prettyPath = Join-Path $work "pretty.awk"
    Invoke-Awk -Arguments @("--pretty-print=$prettyPath", '-e', '{print $1}') | Out-Null
    Assert-Equal (Test-Path $prettyPath) "True" "pretty print output"

    $dumpPath = Join-Path $work "vars.txt"
    Invoke-Awk -Arguments @("--dump-variables=$dumpPath", 'BEGIN { answer=42 }') | Out-Null
    Assert-Equal ((Get-Content $dumpPath -Raw) -match 'answer = 42') "True" "variable dump"

    $profilePath = Join-Path $work "profile.txt"
    Invoke-Awk -Arguments @("--profile=$profilePath", '{ print $1 }') -InputText "x" | Out-Null
    Assert-Equal ((Get-Content $profilePath -Raw) -match 'rule 1: 1') "True" "execution profile"

    $malformed = Invoke-Awk -Arguments @('BEGIN { print 1 + }') -ExpectedExit 2
    Assert-Equal ($malformed.Stderr -match 'program error') "True" "malformed program rejection"
    Invoke-Awk -Arguments @('$1 >') -InputText "x" -ExpectedExit 2 | Out-Null

    Invoke-Awk -Arguments @("-F") -ExpectedExit 2 | Out-Null
    Invoke-Awk -Arguments @("--source") -ExpectedExit 2 | Out-Null
    Invoke-Awk -Arguments @("--include") -ExpectedExit 2 | Out-Null
    Invoke-Awk -Arguments @("--unknown") -ExpectedExit 2 | Out-Null

    Invoke-Awk -Arguments @("-f", (Join-Path $fixtures "missing.awk")) -ExpectedExit 2 | Out-Null
    Invoke-Awk -Arguments @("1", (Join-Path $fixtures "missing.txt")) -ExpectedExit 2 | Out-Null

    Invoke-Awk -Arguments @("--posix", '-j', '{ print .x }') -InputText '{"x":1}' -ExpectedExit 2 | Out-Null
    Invoke-Awk -Arguments @("--traditional", 'BEGIN { print 1 }') | Out-Null
    $lint = Invoke-Awk -Arguments @("--lint", '$1 ~ /[/ { print }') -InputText "x"
    Assert-Equal ($lint.Stderr -match 'warning') "True" "lint diagnostic"
    Invoke-Awk -Arguments @("--sandbox", "--inplace", '{print}', "x") -ExpectedExit 2 | Out-Null

    $safe = Invoke-Awk -Arguments @('BEGIN { printf "%999999999s\n", "x" }') -ExpectedExit 2
    Assert-Equal ($safe.Stderr -match 'printf') "True" "bounded printf"
    Invoke-Awk -Arguments @('BEGIN { printf "%n", "x" }') -ExpectedExit 2 | Out-Null
    Assert-Equal (Invoke-Awk -Arguments @('BEGIN { printf "%300c", 65 }')).Stdout (" " * 299 + "A") "bounded character width"

    $inplace = Join-Path $work "inplace.txt"
    Set-Content $inplace "alpha`nbeta" -NoNewline
    Invoke-Awk -Arguments @("--inplace=.bak", '{ print toupper($0) }', $inplace) | Out-Null
    Assert-Equal (Get-Content $inplace -Raw) "ALPHA`nBETA`n" "atomic inplace replacement"
    Assert-Equal (Get-Content "$inplace.bak" -Raw) "alpha`nbeta" "inplace backup"

    $functions = Invoke-Awk -Arguments @('function fact(n){ if(n<=1)return 1; return n*fact(n-1) } function put(a,k,v){ a[k]=v } BEGIN { put(items,"answer",42); print fact(6), items["answer"] }')
    Assert-Equal $functions.Stdout "720 42" "recursive and array-reference functions"

    $range = Invoke-Awk -Arguments @('/^b$/, /^d$/ { print } { if ($0 ~ /^[[:digit:]]+$/) print "digit" }') -InputText "12`nb`nc`nd`ne"
    Assert-Equal $range.Stdout "digit`nb`nc`nd" "pattern ranges and POSIX regex classes"

    $getlineFile = Join-Path $work "getline.txt"
    Set-Content $getlineFile "red`nblue" -NoNewline
    $fileRead = Invoke-Awk -Arguments @('BEGIN { while ((getline line < file) > 0) print line }', "-v", "file=$getlineFile")
    Assert-Equal $fileRead.Stdout "red`nblue" "getline from a file"

    $currentRead = Invoke-Awk -Arguments @('{ print NR,$0; if (getline saved) print NR,saved }') -InputText "one`ntwo`nthree"
    Assert-Equal $currentRead.Stdout "1 one`n2 two`n3 three" "getline from current input"

    $commandRead = Invoke-Awk -Arguments @('BEGIN { "cmd /c echo command-line" | getline line; print line }')
    Assert-Equal $commandRead.Stdout "command-line" "getline from a command"

    $redirectedPath = Join-Path $work "redirected.txt"
    Invoke-Awk -Arguments @("BEGIN { print ""one"" > path; printf ""%s\n"", ""two"" >> path; close(path) }", "-v", "path=$redirectedPath") | Out-Null
    Assert-Equal (Get-Content $redirectedPath -Raw) "one`ntwo`n" "print printf file redirection"

    $pipe = Invoke-Awk -Arguments @('BEGIN { command="cmd /c findstr pipe-ok"; print "pipe-ok" | command; close(command) }')
    Assert-Equal $pipe.Stdout "pipe-ok" "print command pipeline"

    $bigExtended = Invoke-Awk -Arguments @("-M", 'BEGIN { x=999999999999999999999; print x%7; print x^2; printf "%030d\n", x }')
    Assert-Equal $bigExtended.Stdout "5`n999999999999999999998000000000000000000001`n000000000999999999999999999999" "bignum modulo power and formatting"

    $gnuAwk = $null
    foreach ($candidateName in @("gawk", "awk")) {
        $candidate = Get-Command $candidateName -ErrorAction SilentlyContinue | Select-Object -First 1
        if (!$candidate) { continue }
        $version = & $candidate.Source --version 2>&1 | Select-Object -First 1
        if ($version -match "GNU Awk") {
            $gnuAwk = $candidate.Source
            break
        }
    }
    if ($gnuAwk) {
        $reference = & $gnuAwk -f (Join-Path $fixtures "differential.awk") (Join-Path $fixtures "differential.txt")
        $native = Invoke-Awk -Arguments @("-f", (Join-Path $fixtures "differential.awk")) -InputFile (Join-Path $fixtures "differential.txt")
        Assert-Equal $native.Stdout (($reference -join "`n").TrimEnd("`r","`n")) "GNU awk differential fixture"
    } else {
        Write-Host "SKIP: GNU awk differential fixture (GNU awk/gawk unavailable)"
    }

    if ($script:failures -ne 0) { throw "$script:failures assertion(s) failed" }
    Write-Host "PASS: $script:tests awk tests"
} finally {
    Remove-Item $work -Recurse -Force -ErrorAction SilentlyContinue
}
