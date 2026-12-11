param(
    [string]$Xsh = (Join-Path $PSScriptRoot "..\..\bin\xsh.exe")
)

$ErrorActionPreference = "Stop"
if (Test-Path variable:PSNativeCommandUseErrorActionPreference) {
    $PSNativeCommandUseErrorActionPreference = $false
}
$xshPath = (Resolve-Path $Xsh).Path
$cmdPath = $env:ComSpec
$root = Join-Path ([IO.Path]::GetTempPath()) ("xsh-cmd-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory $root | Out-Null

function Invoke-Line {
    param([string]$Shell, [string]$Command)
    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = $Shell
    $start.Arguments = "/D /Q /C $Command"
    $start.WorkingDirectory = (Get-Location).Path
    $start.UseShellExecute = $false
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $start.CreateNoWindow = $true
    $process = [Diagnostics.Process]::Start($start)
    $stdout = $process.StandardOutput.ReadToEnd()
    $stderr = $process.StandardError.ReadToEnd()
    $process.WaitForExit()
    [pscustomobject]@{
        ExitCode = $process.ExitCode
        Output = $stdout + $stderr
    }
}

function Normalize-Output {
    param([string]$Text)
    $lines = ($Text -replace "`r`n", "`n") -split "`n"
    (($lines | ForEach-Object { $_.TrimEnd() }) -join "`n").Trim()
}

function Assert-LineParity {
    param([string]$Command)
    $xsh = Invoke-Line $xshPath $Command
    $cmd = Invoke-Line $cmdPath $Command
    if ($xsh.ExitCode -ne $cmd.ExitCode -or
        (Normalize-Output $xsh.Output) -ne (Normalize-Output $cmd.Output)) {
        throw "Differential failure: $Command`nXSH[$($xsh.ExitCode)]: $($xsh.Output)`nCMD[$($cmd.ExitCode)]: $($cmd.Output)"
    }
}

try {
    Push-Location $root

    $forwardSlashDirectory = Join-Path $root "CrossShell"
    New-Item -ItemType Directory -Path $forwardSlashDirectory | Out-Null
    $forwardSlashXshPath = Join-Path $forwardSlashDirectory "xsh.exe"
    Copy-Item $xshPath $forwardSlashXshPath
    $forwardSlashXsh = $forwardSlashXshPath.Replace('\', '/')
    $pathOptionProbe = Invoke-Line $forwardSlashXsh 'echo raw-option-tail-ok'
    if ($pathOptionProbe.ExitCode -ne 0 -or
        (Normalize-Output $pathOptionProbe.Output) -ne 'raw-option-tail-ok') {
        throw "Command option lookup matched the executable path instead of /C: $($pathOptionProbe.Output)"
    }

    @(
        'echo A ^& echo B',
        'echo left && echo right',
        'echo ok || echo skipped',
        'if "a b"=="a b" echo quoted',
        'if /I AbC==abc (echo case) else (echo bad)',
        'for /L %I in (1,2,5) do echo %I',
        'for /F "tokens=1,3 delims=:" %I in ("a:b:c") do echo %I-%J',
        'for /D %I in (moved) do echo %~nxI',
        'for /R . %I in (*.one) do echo %~nxI',
        'echo %MISSING_XSH_VARIABLE%'
    ) | ForEach-Object { Assert-LineParity $_ }

    [IO.File]::WriteAllText((Join-Path $root "tokens.txt"), "z:1`r`na:2`r`n")
    Assert-LineParity 'for /F "tokens=1,2 delims=:" %I in (tokens.txt) do echo %I-%J'
    Assert-LineParity 'for /F "usebackq tokens=2" %I in (`echo alpha beta`) do echo %I'
    Assert-LineParity 'echo A ^& echo B'
    Assert-LineParity 'echo first > quoted-out.txt 2> quoted-err.txt'
    Assert-LineParity 'if defined PATH (echo YES) else (echo NO)'

    @'
@echo off
echo first^
second
call :value one
echo return-%1
exit /b 0
:value
echo sub-%1
goto :eof
'@ | Set-Content "continuation.cmd" -Encoding Ascii
    $continued = & $xshPath continuation.cmd original 2>&1 | Out-String
    if ($continued -notmatch "firstsecond" -or $continued -notmatch "sub-one" -or
        $continued -notmatch "return-original") {
        throw "Continuation/CALL fidelity failure: $continued"
    }

    & $xshPath /D /Q /C "echo output>redirect.txt 2>errors.txt" | Out-Null
    if ((Get-Content redirect.txt -Raw).Trim() -ne "output" -or
        (Get-Content errors.txt -Raw).Length -ne 0) {
        throw "Ordered redirection failure"
    }
    & $xshPath /D /Q /C "echo hidden>NUL" | Out-Null

    @'
@echo off
echo %~nx0
echo %~1
echo %~$PATH:1
setlocal
set X=localized
endlocal
call :sub inner
echo %1
exit /b 7
:sub
echo %1
goto :eof
'@ | Set-Content "flow.cmd" -Encoding Ascii
    Copy-Item "flow.cmd" "found-on-path.cmd"
    $oldPath = $env:PATH
    $env:PATH = "$root;$oldPath"
    $xsh = & $xshPath flow.cmd found-on-path.cmd 2>&1 | Out-String
    if ($LASTEXITCODE -ne 7 -or $xsh -notmatch "found-on-path.cmd" -or $xsh -notmatch "inner") {
        throw "Batch scope/modifier failure:`n$xsh"
    }
    $env:PATH = $oldPath

    "@echo off`necho PATHEXT-OK`n" | Set-Content "pathexttool.cmd" -Encoding Ascii
    $env:PATH = "$root;$oldPath"
    $pathext = & $xshPath /D /Q /C "pathexttool" 2>&1 | Out-String
    $env:PATH = $oldPath
    if ($pathext.Trim() -ne "PATHEXT-OK") { throw "PATHEXT resolution failure: $pathext" }

    $xsh = & $xshPath /V:ON /D /Q /C "set V=one&set V=two&echo !V!" 2>&1 | Out-String
    if ($xsh.Trim() -ne "two") { throw "Delayed expansion failure: $xsh" }

    Set-Content "a.one" "A" -NoNewline
    Set-Content "b.one" "B" -NoNewline
    New-Item -ItemType Directory "moved" | Out-Null
    & $xshPath /D /Q /C "move /Y *.one moved" | Out-Null
    if (@(Get-ChildItem moved -Filter "*.one").Count -ne 2) {
        throw "Wildcard MOVE failure"
    }

    [IO.File]::WriteAllText((Join-Path $root "data.txt"), "alpha`r`nbeta`r`nalpha`r`n")
    New-Item -ItemType Directory "sub" | Out-Null
    Copy-Item "data.txt" "sub\data.txt"
    $search = & $xshPath /D /Q /C "findstr /S /M alpha *.txt" 2>&1 | Out-String
    if ($search -notmatch "sub\\data.txt") { throw "Recursive FINDSTR failure" }

    $help = & $xshPath /D /Q /C "help" 2>&1 | Out-String
    foreach ($command in @("WHERE", "CHOICE", "FINDSTR", "SORT", "COMP", "FC",
                           "TREE", "ATTRIB", "SUBST", "LABEL", "TASKLIST",
                           "TASKKILL", "XCOPY", "ROBOCOPY")) {
        if ($help -notmatch $command) { throw "Help registration missing: $command" }
    }

    [IO.File]::WriteAllText((Join-Path $root "more.txt"),
                             "skip`r`n`tvalue`r`nend`r`n")
    $more = & $xshPath /D /Q /C "more /T4 +1 more.txt" 2>&1 | Out-String
    if ($more -notmatch "    value" -or $more -notmatch "end" -or
        $more -match "skip") { throw "MORE qualifiers failed: $more" }
    & $xshPath /D /Q /C "find /OFF ""alpha"" data.txt" | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "FIND /OFF handling failed" }
    $previous = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    & $xshPath /D /Q /C "sort /BOGUS data.txt" 2>$null | Out-Null
    $ErrorActionPreference = $previous
    if ($LASTEXITCODE -eq 0) { throw "SORT accepted an unknown qualifier" }

    @'
@echo off
if defined PATH (
    rem comment inside block
    :: double-colon comment inside block
    echo block-one
    echo block-two
)
for /L %%I in (1,1,5) do (
    if %%I==3 goto :loop_done
    echo loop-%%I
)
echo should-not-run
:loop_done
echo after-loop
'@ | Set-Content "multiline-goto.cmd" -Encoding Ascii
    $mg = (& $xshPath multiline-goto.cmd 2>&1 | Out-String).Replace("`r`n", "`n").Trim()
    $expectedMg = "block-one`nblock-two`nloop-1`nloop-2`nafter-loop"
    if ($mg -ne $expectedMg) {
        throw "Multi-line (...) / GOTO unwind failure:`nExpected:`n$expectedMg`nActual:`n$mg"
    }

    @'
@echo off
doskey greet=echo hi $1 $T echo all:$*
greet world again
set TWO_PHASE=resolved
call echo %%TWO_PHASE%%
echo ^%TWO_PHASE^%
doskey /reinstall
'@ | Set-Content "doskey-twophase.cmd" -Encoding Ascii
    $dk = (& $xshPath doskey-twophase.cmd 2>&1 | Out-String).Replace("`r`n", "`n").Trim()
    $expectedDk = "hi world`nall:world again`nresolved`nresolved"
    if ($dk -ne $expectedDk) {
        throw "DOSKEY / two-phase expansion failure:`nExpected:`n$expectedDk`nActual:`n$dk"
    }

    Write-Output "PASS CMD hardening differential suite"
}
finally {
    Pop-Location
    Remove-Item $root -Recurse -Force
}
