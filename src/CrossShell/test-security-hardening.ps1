param(
    [string]$Xsh = (Join-Path $PSScriptRoot "..\..\bin\xsh.exe")
)

$ErrorActionPreference = "Stop"
$xshPath = (Resolve-Path $Xsh).Path
$temp = Join-Path ([IO.Path]::GetTempPath()) ("xsh-security-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory $temp | Out-Null
$driveRoot = [IO.Path]::GetPathRoot($xshPath)
$plantedName = "xsh-security-plant-" + [Guid]::NewGuid().ToString("N") + ".exe"
$plantedPath = Join-Path $driveRoot $plantedName

function Invoke-Xsh {
    param([string[]]$Arguments)
    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = $xshPath
    $start.UseShellExecute = $false
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $start.CreateNoWindow = $true
    $quoted = foreach ($argument in $Arguments) {
        if ($argument -notmatch '[ \t"]') {
            $argument
            continue
        }
        $builder = [Text.StringBuilder]::new()
        [void]$builder.Append('"')
        $slashes = 0
        for ($i = 0; $i -lt $argument.Length; $i++) {
            $character = $argument[$i]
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
    $start.Arguments = $quoted -join " "
    $process = [Diagnostics.Process]::Start($start)
    $stdout = $process.StandardOutput.ReadToEnd()
    $stderr = $process.StandardError.ReadToEnd()
    $process.WaitForExit()
    [pscustomobject]@{
        ExitCode = $process.ExitCode
        Output = ($stdout + $stderr).Replace("`r`n", "`n").Trim()
    }
}

try {
    Push-Location $temp

    $probeSource = @'
using System;
public static class ArgumentProbe {
    public static int Main(string[] args) {
        Console.WriteLine(args.Length);
        foreach (string arg in args) Console.WriteLine("[" + arg + "]");
        return 0;
    }
}
'@
    $probe = Join-Path $temp "argument-probe.exe"
    Add-Type -TypeDefinition $probeSource -OutputType ConsoleApplication -OutputAssembly $probe
    $env:XSH_SECURITY_VALUE = 'prefix" --injected suffix'

    $posixProbe = $probe.Replace('\', '/')
    $posixCommand = "`"$posixProbe`" `"`$XSH_SECURITY_VALUE`" tail"
    $posix = Invoke-Xsh @(
        "--posix", "/C",
        $posixCommand
    )
    $expected = "2`n[prefix`" --injected suffix]`n[tail]"
    if ($posix.Output -ne $expected) {
        throw "POSIX argument injection regression:`n$($posix.Output)"
    }

    $cmd = Invoke-Xsh @(
        "/C",
        "`"$probe`" `"%XSH_SECURITY_VALUE%`" tail"
    )
    if ($cmd.Output -ne $expected) {
        throw "CMD argument injection regression:`n$($cmd.Output)"
    }

    $long = "A" * 1024
    $overflowCases = @(
        @("--posix", "/C", "compound$long.member=value"),
        @("--posix", "/C", "let $($long)++"),
        @("--posix", "/C", "printf '%$("0" * 1024)s' value")
    )
    foreach ($arguments in $overflowCases) {
        $result = Invoke-Xsh $arguments
        if ($result.ExitCode -lt 0) {
            throw "Stack overflow probe crashed: $($arguments[-1])"
        }
    }

    $env:XSH_COMMAND_DATA = 'safe; echo INJECTED'
    $command = Invoke-Xsh @(
        "--posix", "/C",
        "command printf '%s' `"`$XSH_COMMAND_DATA`""
    )
    if ($command.Output -ne "safe; echo INJECTED") {
        throw "command reparsed shell metacharacters as syntax: $($command.Output)"
    }
    $builtin = Invoke-Xsh @(
        "--posix", "/C",
        "builtin printf '%s' `"`$XSH_COMMAND_DATA`""
    )
    if ($builtin.Output -ne "safe; echo INJECTED") {
        throw "builtin reparsed shell metacharacters as syntax: $($builtin.Output)"
    }
    Set-Content "identity-copy.txt" "identity" -NoNewline
    $sameFile = Invoke-Xsh @(
        "/C", "copy /Y identity-copy.txt identity-copy.txt"
    )
    if ($sameFile.ExitCode -eq 0 -or (Get-Content "identity-copy.txt" -Raw) -ne "identity") {
        throw "Copying a file onto itself was not identity-safe: $($sameFile.Output)"
    }
    $wide = Invoke-Xsh @("--posix", "/C", "printf '%ls' text")
    if ($wide.ExitCode -eq 0) {
        throw "printf accepted a wide-string conversion for a narrow argument"
    }
    Remove-Item Env:XSH_COMMAND_DATA

    New-Item -ItemType Directory "trusted" | Out-Null
    Copy-Item $probe $plantedPath
    $pathValue = $env:PATH
    $env:PATH = (Join-Path $temp "trusted")
    try {
        $plant = Invoke-Xsh @(
            "--posix", "/C", $plantedName
        )
        if ($plant.ExitCode -ne 127) {
            throw "POSIX command search accepted the current directory: $($plant.Output)"
        }
        $env:PATH = "."
        $explicit = Invoke-Xsh @(
            "--posix", "/C",
            "`"$($plantedPath.Replace('\', '/'))`" explicit"
        )
        if ($explicit.ExitCode -ne 0) {
            throw "Explicit executable path failed"
        }
    }
    finally { $env:PATH = $pathValue }

    New-Item -ItemType Directory "junction-root", "outside" | Out-Null
    Set-Content "outside\survive.txt" "safe" -NoNewline
    New-Item -ItemType Junction -Path "junction-root\link" `
        -Target (Join-Path $temp "outside") | Out-Null
    $delete = Invoke-Xsh @(
        "/C", "rd /S /Q `"$temp\junction-root`""
    )
    if (!(Test-Path "outside\survive.txt")) {
        throw "Recursive delete traversed a junction target"
    }
    if ($delete.ExitCode -ne 0) {
        throw "Recursive junction removal failed: $($delete.Output)"
    }

    New-Item -ItemType Directory "copy-source", "copy-outside" | Out-Null
    Set-Content "copy-source\payload.txt" "payload" -NoNewline
    New-Item -ItemType Junction -Path "copy-destination" `
        -Target (Join-Path $temp "copy-outside") | Out-Null
    $copy = Invoke-Xsh @(
        "/C",
        "xcopy /S /I /Y `"$temp\copy-source`" `"$temp\copy-destination`""
    )
    if (Test-Path "copy-outside\payload.txt") {
        throw "Copy followed a destination junction"
    }
    if ($copy.ExitCode -eq 0) {
        throw "Copy unexpectedly accepted a destination junction"
    }

    $nested = "true " + ("&& true " * 200)
    $nesting = Invoke-Xsh @("--posix", "/C", $nested)
    if ($nesting.ExitCode -lt 0) { throw "Deep command list crashed" }

    $pattern = "a" * 300
    Set-Content "long-regex.txt" ("a" * 300) -NoNewline
    $regex = Invoke-Xsh @(
        "/C", "findstr /R `"$pattern`" long-regex.txt"
    )
    if ($regex.ExitCode -lt 0) { throw "Oversized regex crashed" }

    Write-Output "PASS security hardening probes"
}
finally {
    if (Test-Path Env:XSH_SECURITY_VALUE) { Remove-Item Env:XSH_SECURITY_VALUE }
    if (Test-Path $plantedPath) { Remove-Item $plantedPath -Force }
    Pop-Location
    Remove-Item $temp -Recurse -Force
}
