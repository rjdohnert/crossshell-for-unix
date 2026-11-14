param(
    [string]$Action = "build"
)

$ErrorActionPreference = "Stop"
$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
Push-Location $scriptDir

try {
    if ($Action -eq "clean") {
        Remove-Item -Force -ErrorAction SilentlyContinue getent.exe, *.obj, *.o, *.pdb, *.ilk
        Write-Host "[getent] Clean complete."
        return
    }

    if (-not (Get-Command clang++ -ErrorAction SilentlyContinue)) {
        Write-Error "[getent] Error: clang++ not found in PATH."
        exit 1
    }

    Write-Host "[getent] Compiling with clang++..."
    $compilerArguments = @(
        "-std=c++17",
        "-O2",
        "-DWIN32_LEAN_AND_MEAN",
        "-DNOMINMAX",
        "getent.cpp",
        "util.cpp",
        "accounts.cpp",
        "netdb.cpp",
        "registry.cpp",
        "cli.cpp",
        "app.cpp",
        "-lnetapi32",
        "-lws2_32",
        "-liphlpapi",
        "-ladvapi32",
        "-lshell32",
        "-Wl,/subsystem:console",
        "-o",
        "getent.exe"
    )
    & clang++ @compilerArguments
    if ($LASTEXITCODE -ne 0) {
        Write-Error "[getent] Build failed."
        exit $LASTEXITCODE
    }

    Write-Host "[getent] Build successful: getent.exe"

    if ($Action -ne "noinstall") {
        $binDirectory = Join-Path $scriptDir "..\..\bin"
        $null = New-Item -ItemType Directory -Path $binDirectory -Force
        Copy-Item -Force getent.exe (Join-Path $binDirectory "getent.exe")
        Write-Host "[getent] Installed to $binDirectory\getent.exe"
    }
}
finally {
    Pop-Location
}
