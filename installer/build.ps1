param(
    [string]$OutputPath = ""
)

$ErrorActionPreference = "Stop"
$installerDirectory = Split-Path -Parent $MyInvocation.MyCommand.Path
$repositoryRoot = Split-Path -Parent $installerDirectory
$binaryDirectory = Join-Path $repositoryRoot "bin"
$executables = @(Get-ChildItem -LiteralPath $binaryDirectory -File -Filter "*.exe" | Sort-Object Name)

if ($executables.Count -eq 0) {
    throw "No executables found in $binaryDirectory"
}
if (-not ($executables.Name -contains "gzip.exe")) {
    throw "gzip.exe is missing from $binaryDirectory. Run src\gzip\build.ps1 first."
}
if (-not ($executables.Name -contains "getfacl.exe")) {
    throw "getfacl.exe is missing from $binaryDirectory. Run src\getfacl\build.ps1 first."
}
if (-not ($executables.Name -contains "getent.exe")) {
    throw "getent.exe is missing from $binaryDirectory. Run src\getent\build.ps1 first."
}
if (-not ($executables.Name -contains "handles.exe")) {
    throw "handles.exe is missing from $binaryDirectory. Run src\handles\build.ps1 first."
}
if (-not ($executables.Name -contains "groupadd.exe")) {
    throw "groupadd.exe is missing from $binaryDirectory. Run src\groupadd\build.ps1 first."
}
if (-not ($executables.Name -contains "groupdel.exe")) {
    throw "groupdel.exe is missing from $binaryDirectory. Run src\groupdel\build.ps1 first."
}
if (-not ($executables.Name -contains "groupmod.exe")) {
    throw "groupmod.exe is missing from $binaryDirectory. Run src\groupmod\build.ps1 first."
}
if (-not ($executables.Name -contains "groups.exe")) {
    throw "groups.exe is missing from $binaryDirectory. Run src\groups\build.ps1 first."
}
if (-not ($executables.Name -contains "useradd.exe")) {
    throw "useradd.exe is missing from $binaryDirectory. Run src\useradd\build.ps1 first."
}
if (-not ($executables.Name -contains "userdel.exe")) {
    throw "userdel.exe is missing from $binaryDirectory. Run src\userdel\build.ps1 first."
}
if (-not ($executables.Name -contains "usermod.exe")) {
    throw "usermod.exe is missing from $binaryDirectory. Run src\usermod\build.ps1 first."
}

$wixCommand = Get-Command wix.exe -ErrorAction Stop
$wixPath = $wixCommand.Source
if ([string]::IsNullOrWhiteSpace($OutputPath)) {
    $outputDirectory = Join-Path $repositoryRoot "Release"
    $OutputPath = Join-Path $outputDirectory "CrossShell-for-UNIX-16.0.0.msi"
} else {
    $OutputPath = [System.IO.Path]::GetFullPath($OutputPath)
    $outputDirectory = Split-Path -Parent $OutputPath
}
$null = New-Item -ItemType Directory -Path $outputDirectory -Force

$workingDirectory = Join-Path ([System.IO.Path]::GetTempPath()) ("crossshell-msi-" + [guid]::NewGuid().ToString("N"))
$null = New-Item -ItemType Directory -Path $workingDirectory
$generatedSource = Join-Path $workingDirectory "Executables.wxs"
$writerSettings = [System.Xml.XmlWriterSettings]::new()
$writerSettings.Indent = $true
$writerSettings.Encoding = [System.Text.UTF8Encoding]::new($false)
$writer = [System.Xml.XmlWriter]::Create($generatedSource, $writerSettings)

try {
    $writer.WriteStartDocument()
    $writer.WriteStartElement("Wix", "http://wixtoolset.org/schemas/v4/wxs")
    $writer.WriteStartElement("Fragment")
    $writer.WriteStartElement("ComponentGroup")
    $writer.WriteAttributeString("Id", "CrossShellExecutables")

    foreach ($executable in $executables) {
        $identifier = [System.IO.Path]::GetFileNameWithoutExtension($executable.Name) -replace "[^A-Za-z0-9_.]", "_"
        $writer.WriteStartElement("Component")
        $writer.WriteAttributeString("Id", "Component_$identifier")
        $writer.WriteAttributeString("Guid", "*")
        $writer.WriteAttributeString("Directory", "INSTALLBINFOLDER")
        $writer.WriteStartElement("File")
        $writer.WriteAttributeString("Id", "File_$identifier")
        $writer.WriteAttributeString("Source", $executable.FullName)
        $writer.WriteAttributeString("KeyPath", "yes")
        if ($executable.Name -ieq "ksh.exe") {
            $writer.WriteAttributeString("DefaultVersion", "3.2.3.0")
        }
        $writer.WriteEndElement()
        $writer.WriteEndElement()
    }

    $writer.WriteEndElement()
    $writer.WriteEndElement()
    $writer.WriteEndDocument()
    $writer.Dispose()

    & $wixPath build `
        -arch x64 `
        -ext WixToolset.UI.wixext `
        -d "InstallerDirectory=$installerDirectory" `
        -pdbtype none `
        -o $OutputPath `
        (Join-Path $installerDirectory "Product.wxs") `
        $generatedSource
    if ($LASTEXITCODE -ne 0) {
        throw "WiX failed to build the MSI (exit code $LASTEXITCODE)."
    }

    $hash = (Get-FileHash -LiteralPath $OutputPath -Algorithm SHA256).Hash
    $hashPath = "$OutputPath.sha256"
    "$hash  $([IO.Path]::GetFileName($OutputPath))" |
        Set-Content -LiteralPath $hashPath -Encoding Ascii
    Write-Host "Created $OutputPath"
    Write-Host "SHA256 written to $hashPath"
    Write-Host "Embedded executables: $($executables.Count)"
    Write-Host 'Install directory: %ProgramFiles%\CrossShellUNIX\bin'
    Write-Host 'Added the install directory to the system PATH.'
} finally {
    if ($writer) {
        $writer.Dispose()
    }
    if (Test-Path -LiteralPath $workingDirectory) {
        Remove-Item -LiteralPath $workingDirectory -Recurse -Force
    }
}
