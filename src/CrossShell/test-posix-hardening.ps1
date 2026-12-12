param(
    [string]$Xsh = (Join-Path $PSScriptRoot "..\..\bin\xsh.exe")
)

$ErrorActionPreference = "Stop"
if (Test-Path variable:PSNativeCommandUseErrorActionPreference) {
    $PSNativeCommandUseErrorActionPreference = $false
}
$xshPath = (Resolve-Path $Xsh).Path
$root = Join-Path ([IO.Path]::GetTempPath()) ("xsh-posix-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory $root | Out-Null

function Invoke-Posix {
    param([string]$Script, [string[]]$Arguments = @(),
          [string[]]$ShellOptions = @())
    $file = Join-Path $root ("case-" + [Guid]::NewGuid().ToString("N") + ".sh")
    [IO.File]::WriteAllText($file, $Script)
    $previous = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try { $output = & $xshPath --posix @ShellOptions $file @Arguments 2>&1 | Out-String }
    finally { $ErrorActionPreference = $previous }
    [pscustomobject]@{ ExitCode = $LASTEXITCODE; Output = $output.Replace("`r`n", "`n").TrimEnd() }
}

function Assert-Posix {
    param([string]$Name, [string]$Script, [string]$Expected, [int]$ExitCode = 0,
          [string[]]$Arguments = @())
    $actual = Invoke-Posix $Script $Arguments
    $Expected = $Expected.Replace("`r`n", "`n").TrimEnd()
    if ($actual.ExitCode -ne $ExitCode -or $actual.Output -ne $Expected) {
        throw "$Name failed`nExpected [$ExitCode]: $Expected`nActual [$($actual.ExitCode)]: $($actual.Output)"
    }
}

function Assert-BashParity {
    param([string]$Script)
    $bash = Get-Command bash -ErrorAction SilentlyContinue
    if (!$bash) { return }
    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = $bash.Source
    $start.UseShellExecute = $false
    $start.RedirectStandardInput = $true
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $start.CreateNoWindow = $true
    $process = [Diagnostics.Process]::Start($start)
    $utf8NoBom = [Text.UTF8Encoding]::new($false)
    $bytes = $utf8NoBom.GetBytes($Script.Replace("`r`n", "`n"))
    $process.StandardInput.BaseStream.Write($bytes, 0, $bytes.Length)
    $process.StandardInput.BaseStream.Flush()
    $process.StandardInput.Close()
    $bashOutput = $process.StandardOutput.ReadToEnd() +
                  $process.StandardError.ReadToEnd()
    $process.WaitForExit()
    $bashCode = $process.ExitCode
    $xsh = Invoke-Posix $Script
    $normalizedBash = $bashOutput.Replace("`r`n", "`n").TrimEnd()
    if ($xsh.ExitCode -ne $bashCode -or $xsh.Output -ne $normalizedBash) {
        throw "Bash differential failed`nScript: $Script`nBash [$bashCode]: $normalizedBash`nXSH [$($xsh.ExitCode)]: $($xsh.Output)"
    }
}

try {
    Push-Location $root

    New-Item -ItemType Directory -Path (Join-Path $root "drive-relative") | Out-Null
    $driveRelativePath = "$($root.Substring(0, 1)):drive-relative"
    Assert-Posix "drive-relative-path" `
        "test -d `"$driveRelativePath`" && echo drive-relative-ok" `
        "drive-relative-ok"

    Assert-Posix "parameter-parser" @'
unset X
echo "${X:-fallback}"
echo "$(printf "%s" "$(printf nested)")"
echo $((2 * (3 + 4)))
cat <<EOF
hello-$((5 + 6))
EOF
'@ @"
fallback
nested
14
hello-11
"@.TrimEnd()

    Assert-Posix "conditional-lists" @'
false && echo bad || echo first
true || echo bad && echo second
test -e missing && echo bad || echo tests-ok
'@ @"
first
second
tests-ok
"@.TrimEnd()

    Assert-Posix "quoting-field-splitting" @'
IFS=:
value=one:two
printf "<%s>\n" $value
printf "<%s>\n" "*"
unset IFS
printf "[%s]\n" "$(printf '%s' 'a b')"
'@ @"
<one>
<two>
<*>
[a b]
"@.TrimEnd()

    Assert-Posix "expansion-order" @'
word=expanded
printf '%s\n' "${word}-$(printf '%s' command)-$((2 + 3))"
value=
printf '%s\n' "${value:-default}-${value-default}"
'@ @"
expanded-command-5
default-
"@.TrimEnd()

    Assert-Posix "heredoc-expansion-policy" @'
name=world
cat <<EOF
hello $name
EOF
cat <<'LITERAL'
$name $(printf ignored)
LITERAL
'@ @'
hello world
$name $(printf ignored)
'@.TrimEnd()

    Assert-Posix "deferred-alias-and-trap" @'
late=first
alias show='printf "%s\n" "$late"'
late=second
show
trap 'printf "exit:%s\n" "$?"' EXIT
true
'@ @"
second
exit:0
"@.TrimEnd()

    Assert-Posix "printf-read-test" @'
printf "[%8.3s]\n" abcdef
IFS=:
printf "left:middle:right\n" | read -r first second
test "$first" = left && test "$second" = middle:right
echo "$first|$second"
test -n nonempty
'@ @"
[     abc]
left|middle:right
"@.TrimEnd()

    Assert-Posix "function-scope" @'
outer=global
typeset value=typed-global
f()
{
  local outer=local
  typeset value=typed-local
  if true; then
    local inside=block
  fi
  printf "%s-%s-%s\n" "$outer" "$inside" "$value"
  return 7
}
f
echo "$?-$outer-$value-${inside-unset}"
'@ @"
local-block-typed-local
7-global-typed-global-unset
"@.TrimEnd()

    Assert-Posix "types-arrays" @'
a=([3]=three [1]=one [0]=zero)
typeset -i integer=2
integer=integer+3
typeset -A map=([beta]=2 [alpha]=1)
printf "%s\n" "${a[*]}-${#a[@]}-$integer-${map[alpha]}"
typeset -p a
'@ @"
zero one three-3-5-1
declare -a a=([0]=zero [1]=one [3]=three)
"@.TrimEnd()

    Assert-Posix "getopts-shift" @'
set -- -ab argument tail
while getopts ":ab:" option; do
  printf "%s:%s\n" "$option" "$OPTARG"
done
printf "%s|%s|%s\n" "$#" "$1" "$*"
shift
printf "%s|%s|%s\n" "$#" "$1" "$*"
'@ @"
a:
b:argument
3|-ab|-ab argument tail
2|argument|argument tail
"@.TrimEnd()

    Assert-Posix "jobs-wait" @'
sleep 0.05 &
job=$!
wait "$job"
echo "waited:$?"
'@ @"
waited:0
"@.TrimEnd()

    $trap = Invoke-Posix @'
trap "echo exit-trap" EXIT
trap "echo signal-trap" INT TERM
trap -p
'@
    if ($trap.ExitCode -ne 0 -or $trap.Output -notmatch "signal-trap" -or
        $trap.Output -notmatch "exit-trap") {
        throw "trap handling failed: $($trap.Output)"
    }

    Assert-Posix "devices-redirection" @'
echo hidden >/dev/null
echo visible
'@ "visible"
    Assert-Posix "dev-tty-input" "true </dev/tty" ""
    Assert-Posix "dev-tty-output" ": >/dev/tty" ""
    Assert-Posix "dev-tty-rw" ": <>/dev/tty" ""
    Assert-Posix "dev-clipboard-rw" @'
printf 'clip-ok' >/dev/clipboard
cat </dev/clipboard
'@ "clip-ok"

    $shebangDir = Join-Path $root "shebang"
    New-Item -ItemType Directory -Path $shebangDir | Out-Null
    $shTool = Join-Path $shebangDir "mytool"
    [IO.File]::WriteAllText($shTool, "#!/usr/bin/env sh`necho shebang-env:`$1`n")
    $directTool = Join-Path $shebangDir "directtool"
    [IO.File]::WriteAllText($directTool, "#!/bin/sh`necho shebang-direct:`$1`n")
    Assert-Posix "shebang-execution" @"
PATH="$shebangDir;`$PATH"
mytool alpha
directtool beta
"@ "shebang-env:alpha`nshebang-direct:beta"

    $globDir = Join-Path $root "globtest"
    New-Item -ItemType Directory -Path $globDir | Out-Null
    [IO.File]::WriteAllText((Join-Path $globDir ".hidden"), "h")
    [IO.File]::WriteAllText((Join-Path $globDir "Visible.TXT"), "v")
    Assert-Posix "glob-polish" @"
cd "$globDir"
echo *.txt
shopt -s -q nocaseglob
echo *.txt
shopt -s -q dotglob
echo .* *.TXT
"@ "*.txt`nVisible.TXT`n.hidden Visible.TXT"

    Assert-Posix "home-normalization" @'
case "$HOME" in
  *\\*) exit 1 ;;
  *) echo home-ok ;;
esac
'@ "home-ok"

    Assert-Posix "set-positional-params" @'
set -- hello world
echo "$#:$1:$2" | cat
set --
echo "$#"
'@ "2:hello:world`n0"

    Assert-Posix "subshell-snapshot-pipeline" @'
unexported_var=from_parent
parent_pid=$$
check_pipe() {
    test "$unexported_var" = "from_parent" &&
    test "$$" = "$parent_pid" &&
    test "$BASHPID" != "$parent_pid" &&
    test "$1" = "arg-one" &&
    echo snapshot-pipe-ok
}
check_pipe "$1" | cat
'@ "snapshot-pipe-ok" 0 @("arg-one")

    Assert-Posix "subshell-snapshot-background" @'
local_bg=bg_parent_val
parent_pid=$$
check_bg() {
    test "$local_bg" = "bg_parent_val" &&
    test "$$" = "$parent_pid" &&
    test "$BASHPID" != "$parent_pid" &&
    echo snapshot-bg-ok
}
check_bg >bg_snapshot.txt &
wait
cat bg_snapshot.txt
'@ "snapshot-bg-ok"

    Assert-Posix "path-mounts" @'
test -e /usr/bin/where.exe
cd /usr/bin
pwd
mount /sample "$USERPROFILE"
cd /sample
test "$PWD" = "/sample"
'@ "/usr/bin"

    Assert-Posix "windows-path-lookup" @'
PATH="$SystemRoot/System32;$PATH"
command -v where.exe >/dev/null 2>&1
'@

    $pathEnvironmentScript = 'PATH="$SystemRoot/System32:$SystemRoot"; cmd.exe /C echo %PATH%'
    $windowsRoot = $env:SystemRoot.TrimEnd('\')
    $windowsPath = "$windowsRoot\System32;$windowsRoot"
    $nativePath = Invoke-Posix $pathEnvironmentScript @() @("--posix-env=windows")
    if ($nativePath.ExitCode -ne 0 -or $nativePath.Output -ne $windowsPath) {
        throw "Windows child PATH conversion failed: $($nativePath.Output)"
    }
    $preservedPath = Invoke-Posix $pathEnvironmentScript @() @("--posix-env=preserve")
    $posixPath = "$windowsRoot/System32:$windowsRoot"
    if ($preservedPath.ExitCode -ne 0 -or $preservedPath.Output -ne $posixPath) {
        throw "POSIX child PATH preservation failed: $($preservedPath.Output)"
    }
    $nativePipeline = Invoke-Posix `
        'PATH="$SystemRoot/System32:$SystemRoot"; cmd.exe /C echo %PATH% | findstr /R ".*"' `
        @() @("--posix-env=windows")
    if ($nativePipeline.ExitCode -ne 0 -or $nativePipeline.Output -ne $windowsPath) {
        throw "Windows PATH conversion was not retained in pipeline children: $($nativePipeline.Output)"
    }

    $previousOverride = $env:XSH_OVERRIDE_BUILTINS
    $env:XSH_OVERRIDE_BUILTINS = "printf"
    try {
        $xshBin = Split-Path -Parent $xshPath
        $overrideScript = "PATH=`"`$PWD;$xshBin;`$PATH`"; printf --version"
        $externalPrintf = Invoke-Posix -Script $overrideScript
        if ($externalPrintf.ExitCode -ne 0 -or
            $externalPrintf.Output -notmatch '^printf \(CrossShell\)') {
            throw "External built-in override failed: $($externalPrintf.Output)"
        }
        $pipelineOverride = Invoke-Posix -Script `
            "PATH=`"`$PWD;$xshBin;`$PATH`"; printf --version | head -n 1"
        if ($pipelineOverride.ExitCode -ne 0 -or
            $pipelineOverride.Output -notmatch '^printf \(CrossShell\)') {
            throw "External built-in override failed in a pipeline: $($pipelineOverride.Output)"
        }
    } finally {
        if ($null -eq $previousOverride) {
            Remove-Item Env:XSH_OVERRIDE_BUILTINS -ErrorAction SilentlyContinue
        } else {
            $env:XSH_OVERRIDE_BUILTINS = $previousOverride
        }
    }

    $terminalAuto = Invoke-Posix "echo terminal-auto" @() @("--terminal=auto")
    if ($terminalAuto.ExitCode -ne 0 -or $terminalAuto.Output -ne "terminal-auto") {
        throw "Automatic terminal mode failed: $($terminalAuto.Output)"
    }
    $terminalAnsi = Invoke-Posix "echo terminal-ansi" @() @("--terminal=ansi")
    if ($terminalAnsi.ExitCode -ne 0 -or $terminalAnsi.Output -ne "terminal-ansi") {
        throw "ANSI terminal mode failed: $($terminalAnsi.Output)"
    }
    $terminalWindows = Invoke-Posix "echo terminal-windows" @() @("--terminal=windows")
    if ($terminalWindows.ExitCode -ne 0 -or $terminalWindows.Output -ne "terminal-windows") {
        throw "Windows terminal mode failed: $($terminalWindows.Output)"
    }
    $invalidTerminal = Invoke-Posix "echo unreachable" @() @("--terminal=invalid")
    if ($invalidTerminal.ExitCode -ne 2 -or
        $invalidTerminal.Output -notmatch "--terminal expects") {
        throw "Invalid terminal mode was not rejected: $($invalidTerminal.Output)"
    }

    $errexit = Invoke-Posix @'
set -e
false
echo unreachable
'@
    if ($errexit.ExitCode -ne 1 -or $errexit.Output) {
        throw "errexit failed: [$($errexit.ExitCode)] $($errexit.Output)"
    }
    $nounset = Invoke-Posix @'
set -u
echo "$XSH_UNSET_FOR_TEST"
'@
    if ($nounset.ExitCode -eq 0) { throw "nounset accepted an unset variable" }

    @(
        'unset X; echo "${X:-fallback}"; echo "$(printf nested)"',
        'false && echo bad || echo ok; true || echo bad && echo end',
        'printf "[%8.3s]\n" abcdef; a=(zero two four); echo "${a[*]}-${#a[@]}"',
        'f(){ local value=local; echo "$value"; }; value=global; f; echo "$value"',
        'v="a b"; printf "<%s>\n" "$v"; printf "<%s>\n" "*"'
    ) | ForEach-Object { Assert-BashParity $_ }

    Assert-Posix "subshell-isolation" @'
outer=keep
orig=$(pwd)
(outer=changed; cd /; printf "sub:%s\n" "$outer")
x=$(outer=sub2; cd /; printf "cmd:%s\n" "$outer")
printf "%s|%s|%s\n" "$outer" "$x" "$(test "$(pwd)" = "$orig" && echo same)"
'@ @"
sub:changed
keep|cmd:sub2|same
"@.TrimEnd()

    Assert-Posix "case-sensitive-vars" @'
foo=lower
FOO=UPPER
printf "%s-%s\n" "$foo" "$FOO"
'@ "lower-UPPER"

    Assert-Posix "multiline-blocks-and-case" @'
if true
then
  echo if-ok
fi # trailing comment
for item in "a b" c
do
  printf "<%s>\n" "$item"
done
case "hello.txt" in
  *.log)
    echo log
    ;;
  *.txt)
    echo txt1
    echo txt2
    ;;
esac
'@ @"
if-ok
<a b>
<c>
txt1
txt2
"@.TrimEnd()

    Assert-Posix "positional-10-and-at" @'
set -- a1 a2 a3 a4 a5 a6 a7 a8 a9 "tenth arg" "eleventh"
printf "%s|%s\n" "${10}" "${11}"
set -- "first arg" second
printf "<%s>\n" "$@"
'@ @"
tenth arg|eleventh
<first arg>
<second>
"@.TrimEnd()

    Assert-Posix "pattern-param-expansion" @'
p="/usr/local/bin/xsh"
printf "%s\n" "${p#*/}"
printf "%s\n" "${p##*/}"
printf "%s\n" "${p%/*}"
printf "%s\n" "${p%%/*}"
s="one-two-one"
printf "%s\n" "${s/one/X}"
printf "%s\n" "${s//one/X}"
'@ @"
usr/local/bin/xsh
xsh
/usr/local/bin

X-two-one
X-two-X
"@.TrimEnd()

    Assert-Posix "fds-and-quoted-redir" @'
echo 'literal > not-redirected'
tmpf="$TEMP/xsh-fd3-test.txt"
echo fd3-ok 3>"$tmpf" >&3
cat "$tmpf"
rm -f "$tmpf"
printf "a\nb\nc\n" | tr a-z A-Z | tr B Z
'@ @"
literal > not-redirected
fd3-ok
A
Z
C
"@.TrimEnd()

    Assert-Posix "conditionals-and-set-options" @'
test \( -n yes -a -z "" \) -o -n "" && echo test-ok
[[ -n yes && ( -z "" || -n no ) ]] && echo dbl-ok
set -o pipefail
false | true
echo "pipefail:$?"
set +o pipefail
noc="$TEMP/xsh-noclob-test.txt"
rm -f "$noc"
echo first > "$noc"
set -C
2>/dev/null echo second > "$noc" || echo noclob-blocked
echo forced >| "$noc"
cat "$noc"
rm -f "$noc"
'@ @"
test-ok
dbl-ok
pipefail:1
noclob-blocked
forced
"@.TrimEnd()

    Assert-Posix "multiline-continuations" @'
printf "%s\n" \
  "continued"
printf "one\ntwo\n" |
  tr a-z A-Z
true &&
  echo and-continued
'@ @"
continued
ONE
TWO
and-continued
"@.TrimEnd()

    Assert-Posix "streaming-builtin-pipeline" @'
gen() { printf "L1\nL2\nL3\n"; }
gen | head -n 2
'@ @"
L1
L2
"@.TrimEnd()

    Assert-Posix "windows-semantics-and-case-local-array" @'
test "$PWD" != "/" && echo cwd-preserved
f() {
  local x=lower
  local X=UPPER
  printf "%s-%s\n" "$x" "$X"
}
f
a=(one two)
A=(THREE)
printf "%s-%s\n" "${a[0]}" "${A[0]}"
plain="$TEMP/xsh-plain.txt"
printf "hello\n" > "$plain"
test -r "$plain" && echo readable
test -w "$plain" && echo writable
test -x "$plain" || echo not-exec
rm -f "$plain"
'@ @"
cwd-preserved
lower-UPPER
one-THREE
readable
writable
not-exec
"@.TrimEnd()

    Assert-Posix "nested-single-line-ast" @'
for i in 1 2; do if [ "$i" -eq 2 ]; then if true; then echo "nested:$i"; fi; fi; done
case ok in ok) if false; then echo no; else echo case-if; fi;; esac
n=0; { while [ "$n" -lt 2 ]; do echo "w:$n"; n=$((n+1)); done; }
( if true; then echo sub-if; fi )
! false && echo negated-ok
'@ @"
nested:2
case-if
w:0
w:1
sub-if
negated-ok
"@.TrimEnd()

    Assert-Posix "cygwin-inspired-features" @"
export cxVar=lower
export CXVAR=UPPER
"$($xshPath.Replace('\', '/'))" --posix /C 'printf "%s-%s\n" "`$cxVar" "`$CXVAR"'
tmpfd="`$TEMP/xsh-devfd-test.txt"
echo devfd-ok 3>"`$tmpfd" >/dev/fd/3
cat "`$tmpfd"
rm -f "`$tmpfd"
head -c 4 </dev/zero | wc -c | tr -d ' '
head -c 8 </dev/urandom | wc -c | tr -d ' '
read -r psub_line < <(printf "psub1\n")
printf "%s\n" "`$psub_line"
"@ @"
lower-UPPER
devfd-ok
4
8
psub1
"@.TrimEnd()

    Write-Output "PASS POSIX hardening suite"
}
finally {
    Pop-Location
    Remove-Item $root -Recurse -Force
}
