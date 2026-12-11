param(
    [string]$Xsh = (Join-Path $PSScriptRoot '..\..\bin\xsh.exe'),
    [switch]$Sanitize
)

$ErrorActionPreference = 'Stop'
$xshPath = (Resolve-Path -LiteralPath $Xsh).Path
$root = Join-Path ([IO.Path]::GetTempPath()) `
    ('xsh-stress-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $root | Out-Null

function Invoke-Bounded {
    param([string[]]$Arguments, [int]$TimeoutMilliseconds = 10000)

    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = $xshPath
    $start.UseShellExecute = $false
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $start.CreateNoWindow = $true
    $start.WorkingDirectory = $root
    $quoted = foreach ($argument in $Arguments) {
        if ($argument -notmatch '[ \t"]') {
            $argument
            continue
        }
        $builder = [Text.StringBuilder]::new()
        [void]$builder.Append('"')
        $slashes = 0
        foreach ($character in $argument.ToCharArray()) {
            if ($character -eq '\') {
                $slashes++
                continue
            }
            if ($character -eq '"') {
                [void]$builder.Append(('\' * (2 * $slashes + 1)))
                [void]$builder.Append('"')
                $slashes = 0
                continue
            }
            if ($slashes) {
                [void]$builder.Append(('\' * $slashes))
                $slashes = 0
            }
            [void]$builder.Append($character)
        }
        if ($slashes) { [void]$builder.Append(('\' * (2 * $slashes))) }
        [void]$builder.Append('"')
        $builder.ToString()
    }
    $start.Arguments = $quoted -join ' '
    $process = [Diagnostics.Process]::Start($start)
    $stdoutTask = $process.StandardOutput.ReadToEndAsync()
    $stderrTask = $process.StandardError.ReadToEndAsync()
    if (-not $process.WaitForExit($TimeoutMilliseconds)) {
        Stop-Process -Id $process.Id -Force
        throw "xsh timed out for: $Arguments"
    }
    $stdout = $stdoutTask.GetAwaiter().GetResult()
    $stderr = $stderrTask.GetAwaiter().GetResult()
    $crash = (($process.ExitCode -band 0xFFFFFFFFL) -band 0xF0000000L) -eq 0xC0000000L
    [pscustomobject]@{
        ExitCode = $process.ExitCode
        Output = $stdout + $stderr
        Crashed = $crash -or (($stdout + $stderr) -match 'ERROR: AddressSanitizer')
    }
}

try {
    if ($Sanitize) {
        $sanitized = Join-Path $root 'xsh-asan.exe'
        & (Join-Path $PSScriptRoot 'build.ps1') -Compiler clang-cl `
            -Sanitize -OutputPath $sanitized
        $xshPath = $sanitized
        $clangRoot = Split-Path -Parent (Get-Command clang-cl.exe -ErrorAction Stop).Source
        $asanRuntime = Get-ChildItem (Join-Path (Split-Path -Parent $clangRoot) 'lib\clang') `
            -Recurse -Filter 'clang_rt.asan_dynamic-x86_64.dll' |
            Select-Object -First 1
        if ($asanRuntime) {
            Copy-Item -LiteralPath $asanRuntime.FullName -Destination $root -Force
        }
        $env:ASAN_OPTIONS = 'halt_on_error=1:abort_on_error=0'
    }

    $cmdCases = @(
        'echo "unterminated',
        'if (echo grouped',
        'echo %~$PATH:1',
        'echo !unset!',
        'echo left 2>&1 9>closed.txt',
        'for %I in ("a b" c) do echo %I',
        'echo ^',
        'echo (((()))) && echo ok || echo no',
        'copy /Y missing missing 2>NUL',
        'type < > NUL'
    )
    foreach ($command in $cmdCases) {
        $result = Invoke-Bounded @('/D', '/Q', '/C', $command)
        if ($result.Crashed) {
            throw "CMD parser crashed for '$command': $($result.Output)"
        }
    }

    $posixCases = @(
        'echo "$unterminated',
        'echo ${missing',
        'echo $(printf nested',
        'echo $((1 + (2 * 3))',
        '[[ value =~ ( ]]',
        'for ((i=0;i<3;i++)); do echo "$i"; done',
        'cat <<LIMIT',
        'printf "%ls" value',
        'a=([3]=three [0]=zero); echo "${a[999]}"',
        'echo one \| two \&\& three'
    )
    foreach ($command in $posixCases) {
        $result = Invoke-Bounded @('--posix', '/C', $command)
        if ($result.Crashed) {
            throw "POSIX parser crashed for '$command': $($result.Output)"
        }
    }

    $random = [Random]::new(20261208)
    $alphabet = @("'`"", '$', '{', '}', '(', ')', '[', ']', '<', '>', '&',
        '|', ';', '\', '/', '%', '!', '*', '?', '=', ':', ' ', "a", "z",
        [char]0x00e9) 
    for ($case = 0; $case -lt 60; $case++) {
        $length = $random.Next(1, 600)
        $builder = [Text.StringBuilder]::new()
        for ($i = 0; $i -lt $length; $i++) {
            [void]$builder.Append($alphabet[$random.Next($alphabet.Count)])
        }
        $mode = if (($case % 2) -eq 0) { '/D' } else { '--posix' }
        $result = Invoke-Bounded @($mode, '/Q', '/C', $builder.ToString())
        if ($result.Crashed) {
            throw "Seeded parser case $case crashed: $($result.Output)"
        }
    }

    $limitScript = Join-Path $root 'limit.cmd'
    [IO.File]::WriteAllText($limitScript, 'echo ' + ('A' * 32700))
    $limit = Invoke-Bounded @($limitScript) 20000
    if ($limit.Crashed) {
        throw "Near-limit parser input crashed: $($limit.Output)"
    }

    Write-Output "PASS parser stress corpus$(if ($Sanitize) { ' under AddressSanitizer' })"
}
finally {
    if (Test-Path Env:ASAN_OPTIONS) { Remove-Item Env:ASAN_OPTIONS }
    Remove-Item -LiteralPath $root -Recurse -Force
}
