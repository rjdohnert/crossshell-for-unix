[CmdletBinding()]
param(
    [switch]$SkipBuild,
    [ValidateSet('auto', 'clang++', 'cl', 'g++')]
    [string]$Compiler = 'auto'
)

$ErrorActionPreference = 'Stop'
if (Test-Path variable:PSNativeCommandUseErrorActionPreference) {
    $PSNativeCommandUseErrorActionPreference = $false
}

$BuildScript = Join-Path $PSScriptRoot 'build.ps1'
$Autotool = Join-Path $PSScriptRoot '..\..\bin\autotool.exe'
if (-not $SkipBuild) {
    & $BuildScript -Compiler $Compiler
}
if (-not (Test-Path -LiteralPath $Autotool)) {
    throw "autotool executable not found: $Autotool"
}
$Autotool = (Resolve-Path -LiteralPath $Autotool).Path

function Invoke-Autotool {
    param(
        [string]$WorkingDirectory,
        [string[]]$Arguments
    )

    Push-Location $WorkingDirectory
    try {
        $output = & $Autotool @Arguments 2>&1
        $exitCode = $LASTEXITCODE
        [pscustomobject]@{
            ExitCode = $exitCode
            Output = ($output -join "`n")
        }
    }
    finally {
        Pop-Location
    }
}

$temp = Join-Path ([IO.Path]::GetTempPath()) `
    ('autotool-tests-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $temp | Out-Null

try {
    $version = Invoke-Autotool $temp @('--version')
    if ($version.ExitCode -ne 0 -or $version.Output -notmatch 'autotool 4\.4\.2') {
        throw "Version command failed: $($version.Output)"
    }

    $unknownHelp = Invoke-Autotool $temp @('help', 'unknown-topic')
    if ($unknownHelp.ExitCode -eq 0) {
        throw 'Unknown help topics must return a failing exit status.'
    }

    $missingMakefile = Invoke-Autotool $temp @('automake', 'missing.Makefile.am')
    if ($missingMakefile.ExitCode -eq 0) {
        throw 'automake succeeded even though its input file was missing.'
    }

    $missingConfigure = Invoke-Autotool $temp @('autoconf', 'missing.configure.ac')
    if ($missingConfigure.ExitCode -eq 0) {
        throw 'autoconf succeeded even though its input file was missing.'
    }

    $invalidJobs = Invoke-Autotool $temp @('build', '-j0')
    if ($invalidJobs.ExitCode -eq 0 -or $invalidJobs.Output -notmatch 'invalid job count') {
        throw "Invalid build job count was not rejected: $($invalidJobs.Output)"
    }

    $badSubsystem = Invoke-Autotool $temp @('port', '--subsystem=MINGW64;echo injected', $temp)
    if ($badSubsystem.ExitCode -eq 0 -or $badSubsystem.Output -notmatch 'unsupported subsystem') {
        throw "Invalid port subsystem was not rejected: $($badSubsystem.Output)"
    }

    $compilerNames = switch ($Compiler) {
        'clang++' { @('clang++.exe', 'clang++') }
        'cl' { @('cl.exe', 'cl') }
        'g++' { @('g++.exe', 'g++') }
        default { @('clang++.exe', 'clang++', 'cl.exe', 'cl', 'g++.exe', 'g++') }
    }
    $compilerCommand = $null
    foreach ($name in $compilerNames) {
        $command = Get-Command $name -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($command) {
            $compilerCommand = $command.Source
            break
        }
    }
    if (-not $compilerCommand) {
        throw 'No compiler executable is available for probe and libtool regression tests.'
    }

    $isMsvc = [IO.Path]::GetFileName($compilerCommand) -match '^cl(\.exe)?$'
    $includeFlag = if ($isMsvc) { '/I' } else { '-I' }
    $probeProject = Join-Path $temp 'probe project'
    $probeInclude = Join-Path $probeProject 'include space'
    New-Item -ItemType Directory -Path $probeInclude -Force | Out-Null
    [IO.File]::WriteAllText((Join-Path $probeInclude 'probe-header.h'), "#define PROBE_HEADER_OK 1`n")
    [IO.File]::WriteAllText((Join-Path $probeProject 'configure.ac'), @'
AC_INIT([probe], [1.0])
AC_PROG_CC
AC_CHECK_HEADERS([probe-header.h])
'@)
    $probeFlags = 'CFLAGS=' + $includeFlag + '"include space"'
    $probe = Invoke-Autotool $probeProject @(
        'autoconf', '--run', 'configure.ac', "CC=$compilerCommand", $probeFlags
    )
    if ($probe.ExitCode -ne 0 -or $probe.Output -notmatch 'checking for probe-header\.h\.\.\. yes') {
        throw "Autoconf probe failed with a quoted include path: $($probe.Output)"
    }
    $malformedFlags = Invoke-Autotool $probeProject @(
        'autoconf', '--run', 'configure.ac', "CC=$compilerCommand", 'CFLAGS=-I"unterminated'
    )
    if ($malformedFlags.ExitCode -eq 0) {
        throw 'Autoconf accepted an unterminated quoted compiler flag.'
    }

    $project = Join-Path $temp 'build project'
    New-Item -ItemType Directory -Path $project | Out-Null
    [IO.File]::WriteAllText((Join-Path $project 'main & entry.cpp'), @'
#include <iostream>
int answer();
int main() {
    std::cout << answer() << "\n";
    return 0;
}
'@)
    [IO.File]::WriteAllText((Join-Path $project 'helper.cpp'), @'
int answer() {
    return 42;
}
'@)

    $build = Invoke-Autotool $project @('build', '--jobs=2')
    if ($build.ExitCode -ne 0) {
        throw "Native build failed for a source path containing spaces/metacharacters: $($build.Output)"
    }
    $builtExecutable = Join-Path $project 'bin\app.exe'
    if (-not (Test-Path -LiteralPath $builtExecutable)) {
        throw "Native build did not create $builtExecutable"
    }
    $programOutput = & $builtExecutable 2>&1
    if ($LASTEXITCODE -ne 0 -or ($programOutput -join "`n").Trim() -ne '42') {
        throw "Built executable returned unexpected output: $programOutput"
    }

    $libtoolObject = 'libtool objects\main object.obj'
    $libtoolCompile = Invoke-Autotool $project @(
        'libtool', '--mode=compile', "--compiler=$compilerCommand",
        '--cflags=-O0', '-o', $libtoolObject, 'main & entry.cpp'
    )
    if ($libtoolCompile.ExitCode -ne 0 -or
        -not (Test-Path -LiteralPath (Join-Path $project $libtoolObject))) {
        throw "Libtool compile failed for paths containing spaces: $($libtoolCompile.Output)"
    }
    $malformedLibtoolFlags = Invoke-Autotool $project @(
        'libtool', '--mode=compile', "--compiler=$compilerCommand",
        '--cflags="-DUNFINISHED', '-o', 'malformed.obj', 'helper.cpp'
    )
    if ($malformedLibtoolFlags.ExitCode -eq 0) {
        throw 'Libtool accepted an unterminated quoted compiler flag.'
    }

    $libtoolHelper = 'libtool objects\helper object.obj'
    $helperCompile = Invoke-Autotool $project @(
        'libtool', '--mode=compile', "--compiler=$compilerCommand",
        '--cflags=-O0', '-o', $libtoolHelper, 'helper.cpp'
    )
    if ($helperCompile.ExitCode -ne 0 -or
        -not (Test-Path -LiteralPath (Join-Path $project $libtoolHelper))) {
        throw "Libtool helper compile failed: $($helperCompile.Output)"
    }
    $libtoolExecutable = 'libtool app.exe'
    $libtoolLink = Invoke-Autotool $project @(
        'libtool', '--mode=link', "--compiler=$compilerCommand",
        '-o', $libtoolExecutable, $libtoolObject, $libtoolHelper
    )
    if ($libtoolLink.ExitCode -ne 0 -or
        -not (Test-Path -LiteralPath (Join-Path $project $libtoolExecutable))) {
        throw "Libtool link failed for paths containing spaces: $($libtoolLink.Output)"
    }
    $libtoolOutput = & (Join-Path $project $libtoolExecutable) 2>&1
    if ($LASTEXITCODE -ne 0 -or ($libtoolOutput -join "`n").Trim() -ne '42') {
        throw "Libtool-linked executable returned unexpected output: $libtoolOutput"
    }

    $incremental = Invoke-Autotool $project @('build', '-j', '2')
    if ($incremental.ExitCode -ne 0 -or $incremental.Output -notmatch 'up to date') {
        throw "Incremental no-op build failed: $($incremental.Output)"
    }

    $brokenProject = Join-Path $temp 'broken project'
    New-Item -ItemType Directory -Path $brokenProject | Out-Null
    [IO.File]::WriteAllText((Join-Path $brokenProject 'broken.cpp'), 'not valid C++')
    $brokenBuild = Invoke-Autotool $brokenProject @('build', '-j1')
    if ($brokenBuild.ExitCode -eq 0) {
        throw 'Native build returned success after a compiler failure.'
    }

    $makeProject = Join-Path $temp 'automake project'
    New-Item -ItemType Directory -Path $makeProject | Out-Null
    [IO.File]::WriteAllText((Join-Path $makeProject 'Makefile.am'), "bin_PROGRAMS = sample`n")
    $automake = Invoke-Autotool $makeProject @('automake', 'Makefile.am')
    if ($automake.ExitCode -ne 0 -or
        -not (Test-Path -LiteralPath (Join-Path $makeProject 'Makefile.in'))) {
        throw "Valid automake input failed: $($automake.Output)"
    }

    Write-Output 'PASS autotool CLI, argv process execution, probe flags, libtool paths, and build tests'
}
finally {
    Remove-Item -LiteralPath $temp -Recurse -Force
}
