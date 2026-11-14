param(
    [string]$Action = "build"
)

$ErrorActionPreference = "Stop"
$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
Push-Location $scriptDir

try {
    if ($Action -eq "clean") {
        Remove-Item -Force -ErrorAction SilentlyContinue getfacl.exe, *.obj, *.o, *.pdb, *.ilk
        Write-Host "[getfacl] Clean complete."
        return
    }

    if (-not (Get-Command clang++ -ErrorAction SilentlyContinue)) {
        Write-Error "[getfacl] Error: clang++ not found in PATH."
        exit 1
    }

    Write-Host "[getfacl] Compiling with clang++..."
    $compilerArguments = @(
        "-std=c++17",
        "-O2",
        "-DWIN32_LEAN_AND_MEAN",
        "-DNOMINMAX",
        "getfacl.cpp",
        "app.cpp",
        "cli.cpp",
        "format.cpp",
        "win_acl.cpp",
        "-ladvapi32",
        "-Wl,/subsystem:console",
        "-o",
        "getfacl.exe"
    )
    & clang++ @compilerArguments
    if ($LASTEXITCODE -ne 0) {
        Write-Error "[getfacl] Build failed."
        exit $LASTEXITCODE
    }

    Write-Host "[getfacl] Build successful: getfacl.exe"

    if ($Action -ne "noinstall") {
        $binDirectory = Join-Path $scriptDir "..\..\bin"
        $null = New-Item -ItemType Directory -Path $binDirectory -Force
        Copy-Item -Force getfacl.exe (Join-Path $binDirectory "getfacl.exe")
        Write-Host "[getfacl] Installed to $binDirectory\getfacl.exe"
    }
}
finally {
    Pop-Location
}
