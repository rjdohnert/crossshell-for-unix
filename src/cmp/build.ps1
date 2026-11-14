param(
    [string]$Action = "build"
)

$ErrorActionPreference = "Stop"
$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
Push-Location $scriptDir

try {
    if ($Action -eq "clean") {
        Remove-Item -Force -ErrorAction SilentlyContinue cmp.exe, cmp, *.obj, *.o, *.pdb, *.ilk
        Write-Host "[cmp] Clean complete."
        return
    }

    if (-not (Get-Command clang++ -ErrorAction SilentlyContinue)) {
        Write-Error "[cmp] Error: clang++ not found in PATH."
        exit 1
    }

    $sources = @(
        "cmp.cpp", "byte_stream.cpp", "formatter.cpp", "file_comparator.cpp",
        "arg_parser.cpp", "help_system.cpp", "cmp_application.cpp"
    )
    Write-Host "[cmp] Compiling with clang++..."
    & clang++ -std=c++17 -O2 @sources "-Wl,/subsystem:console" -o cmp.exe
    if ($LASTEXITCODE -ne 0) {
        Write-Error "[cmp] Build failed."
        exit $LASTEXITCODE
    }

    Write-Host "[cmp] Build successful: cmp.exe"
    if ($Action -ne "noinstall") {
        New-Item -ItemType Directory -Force "..\..\bin" | Out-Null
        Copy-Item -Force cmp.exe "..\..\bin\cmp.exe"
        Write-Host "[cmp] Installed to ..\..\bin\cmp.exe"
    }
}
finally {
    Pop-Location
}
