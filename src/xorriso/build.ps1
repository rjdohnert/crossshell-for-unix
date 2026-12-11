[CmdletBinding()]
param(
    [ValidateSet('auto', 'clang', 'cl', 'gcc')]
    [string]$Compiler = 'auto',
    [switch]$Clean,
    [switch]$NoInstall
)
$ErrorActionPreference = 'Stop'
$ToolName = 'xorriso'
$SourceFiles = @("iso_builder.cpp", "iso_codec.cpp", "iso_extractor.cpp", "iso_inspector.cpp", "option_parser.cpp", "win32_handle.cpp", "xorriso_app.cpp", "xorriso.cpp")
Push-Location $PSScriptRoot
try {
    if ($Clean) {
        Remove-Item *.obj, *.o, "$ToolName.exe", *.pdb, *.ilk -Force -ErrorAction SilentlyContinue
        return
    }
    if ($Compiler -eq 'auto') {
        if (Get-Command clang++ -ErrorAction SilentlyContinue) { $Compiler = 'clang' }
        elseif (Get-Command cl.exe -ErrorAction SilentlyContinue) { $Compiler = 'cl' }
        elseif (Get-Command g++ -ErrorAction SilentlyContinue) { $Compiler = 'gcc' }
        else { throw 'No suitable C++ compiler found (clang++, cl, or g++ required).' }
    }
    switch ($Compiler) {
        'clang' { & clang++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -DWIN32_LEAN_AND_MEAN -DNOMINMAX -o "$ToolName.exe" @SourceFiles }
        'cl' { & cl.exe /nologo /std:c++17 /O2 /W4 /EHsc /DWIN32_LEAN_AND_MEAN /DNOMINMAX "/Fe:$ToolName.exe" @SourceFiles }
        'gcc' { & g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -DWIN32_LEAN_AND_MEAN -DNOMINMAX -o "$ToolName.exe" @SourceFiles }
    }
    if ($LASTEXITCODE -ne 0) { throw "Build failed for $ToolName (exit $LASTEXITCODE)." }
    if (-not $NoInstall) {
        $BinDir = Join-Path $PSScriptRoot '../../bin'
        New-Item -ItemType Directory -Path $BinDir -Force | Out-Null
        $InstalledPath = Join-Path $BinDir "$ToolName.exe"
        Copy-Item "$ToolName.exe" $InstalledPath -Force
        if (-not (Test-Path -LiteralPath $InstalledPath -PathType Leaf)) {
            throw "Failed to install $ToolName.exe in $BinDir."
        }
        Write-Host "[+] Installed $InstalledPath"
    }
} finally { Pop-Location }
