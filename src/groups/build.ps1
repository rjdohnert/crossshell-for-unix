param(
    [string]$Action = "build"
)

$ErrorActionPreference = "Stop"
$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
Push-Location $scriptDir

try {
    if ($Action -eq "clean") {
        Remove-Item -Force -ErrorAction SilentlyContinue groups.exe, *.obj, *.o, *.pdb, *.ilk
        Write-Host "[groups] Clean complete."
        return
    }
    if ($Action -notin @("build", "noinstall")) {
        throw "[groups] Unknown action '$Action'. Use 'build', 'noinstall', or 'clean'."
    }

    if (-not (Get-Command clang++ -ErrorAction SilentlyContinue)) {
        Write-Error "[groups] Error: clang++ not found in PATH."
        exit 1
    }

    Write-Host "[groups] Compiling with clang++..."
    $sources = @(
        "groups.cpp", "groups_cli.cpp", "groups_input.cpp",
        "groups_query.cpp", "groups_app.cpp"
    )
    $arguments = @("-std=c++17", "-O2") + $sources +
        @("-lnetapi32", "-ladvapi32", "-Wl,/subsystem:console", "-o", "groups.exe")
    & clang++ @arguments
    if ($LASTEXITCODE -ne 0) {
        Write-Error "[groups] Build failed."
        exit $LASTEXITCODE
    }

    Write-Host "[groups] Build successful: groups.exe"

    if ($Action -ne "noinstall") {
        $binaryDirectory = Join-Path $scriptDir "..\..\bin"
        New-Item -ItemType Directory -Force $binaryDirectory | Out-Null
        Copy-Item -Force groups.exe (Join-Path $binaryDirectory "groups.exe")
        Write-Host "[groups] Installed to $binaryDirectory\groups.exe"
    }
}
finally {
    Pop-Location
}
