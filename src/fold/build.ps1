param(
    [string]$Action = "build"
)

$ErrorActionPreference = "Stop"
$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
Push-Location $scriptDir

try {
    if ($Action -eq "clean") {
        Remove-Item -Force -ErrorAction SilentlyContinue fold.exe, *.obj, *.o, *.pdb, *.ilk
        Write-Host "[fold] Clean complete."
        return
    }

    if (-not (Get-Command clang++ -ErrorAction SilentlyContinue)) {
        Write-Error "[fold] Error: the Windows clang++ compiler was not found in PATH."
        exit 1
    }

    Write-Host "[fold] Compiling with clang++..."
    $compilerArguments = @(
        "-std=c++17",
        "-O2",
        "-DWIN32_LEAN_AND_MEAN",
        "-DNOMINMAX",
        "fold.cpp",
        "cli.cpp",
        "fold_engine.cpp",
        "fold_format.cpp",
        "app.cpp",
        "-Wl,/subsystem:console",
        "-o",
        "fold.exe"
    )
    & clang++ @compilerArguments
    if ($LASTEXITCODE -ne 0) {
        Write-Error "[fold] Build failed."
        exit $LASTEXITCODE
    }

    Write-Host "[fold] Build successful: fold.exe"

    if ($Action -ne "noinstall") {
        $binDirectory = Join-Path $scriptDir "..\..\bin"
        $null = New-Item -ItemType Directory -Path $binDirectory -Force
        Copy-Item -Force fold.exe (Join-Path $binDirectory "fold.exe")
        Write-Host "[fold] Installed to $binDirectory\fold.exe"
    }
}
finally {
    Pop-Location
}
