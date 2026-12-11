[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$RepositoryRoot = Split-Path -Parent $PSScriptRoot
$BinaryDirectory = Join-Path $RepositoryRoot 'bin'
$PortableBuild = Join-Path $RepositoryRoot 'portable\build.ps1'
$InstallerBuild = Join-Path $RepositoryRoot 'installer\build.ps1'
$ReleaseDirectory = Join-Path $RepositoryRoot 'Release'
$PortablePath = Join-Path $ReleaseDirectory 'CrossShell-For-UNIX-bin.zip'
$WorkingDirectory = Join-Path ([IO.Path]::GetTempPath()) `
    ('crossshell-package-' + [Guid]::NewGuid().ToString('N'))
$ExtractedDirectory = Join-Path $WorkingDirectory 'portable'
$MsiPath = Join-Path $WorkingDirectory 'CrossShell-for-UNIX-verification.msi'
$DecompiledPath = Join-Path $WorkingDirectory 'decompiled.wxs'

function Get-Sha256 {
    param([string]$Path)

    (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
}

try {
    if (-not (Test-Path -LiteralPath (Join-Path $BinaryDirectory 'xsh.exe'))) {
        throw 'bin\xsh.exe is missing. Build CrossShell before packaging.'
    }

    & $PortableBuild
    if (-not (Test-Path -LiteralPath $PortablePath)) {
        throw "Portable package was not created: $PortablePath"
    }

    Expand-Archive -LiteralPath $PortablePath -DestinationPath $ExtractedDirectory
    $PackagedBin = Join-Path $ExtractedDirectory 'bin'
    $PackagedXsh = Join-Path $PackagedBin 'xsh.exe'
    if (-not (Test-Path -LiteralPath $PackagedXsh)) {
        throw 'Portable package does not contain bin\xsh.exe.'
    }

    $SourceExecutables = @(Get-ChildItem -LiteralPath $BinaryDirectory -Filter '*.exe' -File)
    $PackagedExecutables = @(Get-ChildItem -LiteralPath $PackagedBin -Filter '*.exe' -File)
    if ($SourceExecutables.Count -ne $PackagedExecutables.Count) {
        throw "Portable package executable count differs: source=$($SourceExecutables.Count), package=$($PackagedExecutables.Count)."
    }

    foreach ($SourceExecutable in $SourceExecutables) {
        $PackagedExecutable = Join-Path $PackagedBin $SourceExecutable.Name
        if (-not (Test-Path -LiteralPath $PackagedExecutable)) {
            throw "Portable package is missing $($SourceExecutable.Name)."
        }
        if ((Get-Sha256 $SourceExecutable.FullName) -ne (Get-Sha256 $PackagedExecutable)) {
            throw "Portable package changed $($SourceExecutable.Name)."
        }
    }

    $VersionOutput = & $PackagedXsh --version 2>&1
    if ($LASTEXITCODE -ne 0 -or ($VersionOutput -join "`n") -notmatch 'CrossShell 3\.0\.0') {
        throw "Packaged xsh.exe failed its version smoke test: $VersionOutput"
    }
    $SmokeOutput = & $PackagedXsh /D /Q /C 'echo packaged-xsh-ok' 2>&1
    if ($LASTEXITCODE -ne 0 -or ($SmokeOutput -join "`n").Trim() -ne 'packaged-xsh-ok') {
        throw "Packaged xsh.exe failed its command smoke test: $SmokeOutput"
    }

    & $InstallerBuild -OutputPath $MsiPath
    $Wix = Get-Command wix.exe -ErrorAction Stop
    & $Wix.Source msi decompile -o $DecompiledPath $MsiPath
    if ($LASTEXITCODE -ne 0) {
        throw "Could not inspect the generated MSI (exit $LASTEXITCODE)."
    }
    $Decompiled = Get-Content -LiteralPath $DecompiledPath -Raw
    if ($Decompiled -notmatch '<File[^>]+Name="xsh\.exe"') {
        throw 'Generated MSI does not contain xsh.exe.'
    }

    $PortableHash = Get-Sha256 $PortablePath
    $MsiHash = Get-Sha256 $MsiPath
    $PortableChecksum = Join-Path $ReleaseDirectory `
        'CrossShell-For-UNIX-bin.zip.sha256'
    $MsiChecksum = "$MsiPath.sha256"
    if (-not (Test-Path -LiteralPath $PortableChecksum)) {
        throw 'Portable package checksum was not created.'
    }
    if ((Get-Content -LiteralPath $PortableChecksum -Raw).Trim() -notmatch "^$PortableHash  ") {
        throw 'Portable package checksum does not match the artifact.'
    }
    if ((Get-Content -LiteralPath $MsiChecksum -Raw).Trim() -notmatch "^$MsiHash  ") {
        throw 'MSI checksum does not match the artifact.'
    }
    Write-Host "Portable SHA256: $PortableHash"
    Write-Host "MSI SHA256: $MsiHash"
    Write-Host "PASS release packages contain executable xsh 3.0.0"
}
finally {
    if (Test-Path -LiteralPath $WorkingDirectory) {
        Remove-Item -LiteralPath $WorkingDirectory -Recurse -Force
    }
}
