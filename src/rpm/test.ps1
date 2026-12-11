$ErrorActionPreference = 'Stop'
$BuildConfig = @{}
foreach ($Line in Get-Content (Join-Path $PSScriptRoot 'build_config.txt')) {
    if ($Line -match '^([^=]+)=(.*)$') { $BuildConfig[$matches[1]] = $matches[2] }
}
$Sources = @(Get-Content (Join-Path $PSScriptRoot 'build_sources.txt') | Where-Object { $_ -and $_ -ne 'rpm.cpp' })
$Defines = @($BuildConfig.DEFINES -split '\s+' | Where-Object { $_ } | ForEach-Object { "-D$_" })
$Libraries = @($BuildConfig.LIBRARIES -split '\s+' | Where-Object { $_ } | ForEach-Object { "-l$_" })
$TestExecutable = Join-Path $PSScriptRoot 'tests\rpm_tests.exe'
Push-Location $PSScriptRoot
try {
    & clang++ "-std=c++$($BuildConfig.CPP_STANDARD)" "-$($BuildConfig.OPTIMIZATION)" @Defines -o $TestExecutable @Sources 'tests\rpm_tests.cpp' @Libraries
    if ($LASTEXITCODE -ne 0) { throw "RPM test build failed ($LASTEXITCODE)." }
    & $TestExecutable
    if ($LASTEXITCODE -ne 0) { throw "RPM tests failed ($LASTEXITCODE)." }
} finally {
    Remove-Item $TestExecutable -Force -ErrorAction SilentlyContinue
    Pop-Location
}
