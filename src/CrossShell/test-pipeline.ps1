param(
    [string]$Xsh = (Join-Path $PSScriptRoot '..\..\bin\xsh.exe')
)

$ErrorActionPreference = 'Stop'
$xshPath = (Resolve-Path -LiteralPath $Xsh).Path
$root = Join-Path ([IO.Path]::GetTempPath()) `
    ('xsh-pipeline-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $root | Out-Null

function Invoke-Xsh {
    param([string[]]$Arguments)
    $previous = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        $output = & $xshPath @Arguments 2>&1 | Out-String
    }
    finally {
        $ErrorActionPreference = $previous
    }
    [pscustomobject]@{ ExitCode = $LASTEXITCODE; Output = $output.Replace("`r`n", "`n").Trim() }
}

try {
    Push-Location $root

    & $xshPath /D /Q /C 'echo stdout>ordered.txt 2>&1' | Out-Null
    if ((Get-Content ordered.txt -Raw).Trim() -ne 'stdout') {
        throw 'Ordered 2>&1 redirection failed.'
    }
    & $xshPath /D /Q /C 'echo hidden>NUL' | Out-Null
    if ($LASTEXITCODE -ne 0) { throw 'NUL redirection failed.' }
    $console = Invoke-Xsh @('/D', '/Q', '/C', 'echo console>CON')
    if ($console.Output -notmatch 'console') { throw 'CON redirection failed.' }

    [IO.File]::WriteAllText((Join-Path $root 'input.txt'), "input-data`r`n")
    $inputResult = Invoke-Xsh @('/D', '/Q', '/C', 'findstr input-data<input.txt')
    if ($inputResult.Output -ne 'input-data') { throw 'Input redirection failed.' }

    $external = Invoke-Xsh @(
        '/D', '/Q', '/C',
        'whoami.exe | findstr.exe /C:UNKNOWN_USER'
    )
    if ($external.ExitCode -ne 1) {
        throw "External pipeline did not preserve final failure: $external"
    }

    $builtin = Invoke-Xsh @('/D', '/Q', '/C', 'echo alpha | findstr alpha')
    if ($builtin.ExitCode -ne 0 -or $builtin.Output -ne 'alpha') {
        throw "Built-in pipeline failed: $($builtin.Output)"
    }

    '@echo alpha' | Set-Content 'producer.cmd' -Encoding Ascii
    '@findstr alpha' | Set-Content 'filter.cmd' -Encoding Ascii
    $native = Invoke-Xsh @('/D', '/Q', '/C', 'producer.cmd | filter.cmd')
    if ($native.ExitCode -ne 0 -or $native.Output -ne 'alpha') {
        throw "Native pipeline subprocess path failed: $($native.Output)"
    }

    $posixScript = @'
false | true
printf '%s\n' "${PIPESTATUS[0]} ${PIPESTATUS[1]}"
f() { tr a-z A-Z; }
printf 'mixed\n' | f
'@
    [IO.File]::WriteAllText((Join-Path $root 'pipeline.sh'), $posixScript)
    $posix = Invoke-Xsh @('--posix', (Join-Path $root 'pipeline.sh'))
    if ($posix.ExitCode -ne 0 -or
        $posix.Output -notmatch '1 0' -or
        $posix.Output -notmatch 'MIXED') {
        throw "POSIX fallback/function pipeline failed:`n$($posix.Output)"
    }

    & $xshPath /D /Q /C 'echo fd9 9>fd9.txt >&9' | Out-Null
    if ($LASTEXITCODE -ne 0 -or (Get-Content fd9.txt -Raw).Trim() -ne 'fd9') {
        throw 'FD 9 redirection in CMD mode failed.'
    }

    $invalid = Invoke-Xsh @('/D', '/Q', '/C', 'echo invalid 1>&9')
    if ($invalid.ExitCode -eq 0) {
        throw "Unopened descriptor duplication was not rejected cleanly: $($invalid.Output)"
    }

    Write-Output 'PASS redirection and pipeline focused suite'
}
finally {
    Pop-Location
    Remove-Item -LiteralPath $root -Recurse -Force
}
