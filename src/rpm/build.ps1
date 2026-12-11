[CmdletBinding()]
param(
    [ValidateSet('auto', 'clang', 'cl', 'gcc')]
    [string]$Compiler = 'auto',
    [switch]$Clean,
    [switch]$NoInstall
)
$ErrorActionPreference = 'Stop'
$ToolName = 'rpm'
$BuildConfig = @{}
foreach ($Line in Get-Content (Join-Path $PSScriptRoot 'build_config.txt')) {
    if ($Line -match '^([^=]+)=(.*)$') { $BuildConfig[$matches[1]] = $matches[2] }
}
$SourceFiles = @(Get-Content (Join-Path $PSScriptRoot 'build_sources.txt') | Where-Object { $_.Trim() })
$Defines = @($BuildConfig.DEFINES -split '\s+' | Where-Object { $_ } | ForEach-Object { "-D$_" })
$Libraries = @($BuildConfig.LIBRARIES -split '\s+' | Where-Object { $_ })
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
        'clang' { & clang++ "-std=c++$($BuildConfig.CPP_STANDARD)" "-$($BuildConfig.OPTIMIZATION)" @Defines -o "$ToolName.exe" @SourceFiles @($Libraries | ForEach-Object { "-l$_" }) }
        'cl' { & cl.exe /nologo "/std:c++$($BuildConfig.CPP_STANDARD)" "/$($BuildConfig.OPTIMIZATION)" /EHsc @($Defines | ForEach-Object { "/D$($_.Substring(2))" }) "/Fe:$ToolName.exe" @SourceFiles @($Libraries | ForEach-Object { "$_.lib" }) }
        'gcc' { & g++ "-std=c++$($BuildConfig.CPP_STANDARD)" "-$($BuildConfig.OPTIMIZATION)" @Defines -o "$ToolName.exe" @SourceFiles @($Libraries | ForEach-Object { "-l$_" }) }
    }
    if ($LASTEXITCODE -ne 0) { throw "Build failed for $ToolName (exit $LASTEXITCODE)." }
    if (-not $NoInstall) {
        $BinDir = Join-Path $PSScriptRoot '../../bin'
        New-Item -ItemType Directory -Path $BinDir -Force | Out-Null
        Copy-Item "$ToolName.exe" $BinDir -Force
    }
} finally { Pop-Location }
