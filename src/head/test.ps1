$ErrorActionPreference = "Stop"
$headExe = Join-Path $PSScriptRoot "..\..\bin\head.exe"
if (-not (Test-Path -LiteralPath $headExe)) {
    throw "head.exe not found. Run build.ps1 first."
}

$testDirectory = Join-Path ([System.IO.Path]::GetTempPath()) ("crossshell-head-" + [guid]::NewGuid().ToString("N"))
[void][System.IO.Directory]::CreateDirectory($testDirectory)
$utf8NoBom = New-Object System.Text.UTF8Encoding($false)
$linesFile = Join-Path $testDirectory "lines.txt"
$structuredFile = Join-Path $testDirectory "structured.txt"
$invalidUtf8File = Join-Path $testDirectory "invalid-utf8.bin"

function Invoke-Head {
    param([string[]]$Arguments)
    $output = @(& $script:headExe @Arguments 2>$null)
    $exitCode = $LASTEXITCODE
    return [pscustomobject]@{
        Output = $output
        ExitCode = $exitCode
    }
}

try {
    [System.IO.File]::WriteAllText($linesFile, "one`ntwo`nthree`n", $utf8NoBom)
    $result = Invoke-Head @("-n", "2", $linesFile)
    if ($result.ExitCode -ne 0 -or ($result.Output -join "`n") -cne "one`ntwo") {
        throw "Line limit test failed."
    }
    $result = Invoke-Head @("-c", "4", $linesFile)
    if ($result.ExitCode -ne 0 -or ($result.Output -join "`n") -cne "one") {
        throw "Byte limit test failed."
    }
    $result = Invoke-Head @("--lines=0", $linesFile)
    if ($result.ExitCode -ne 0 -or $result.Output.Count -ne 0) {
        throw "Zero line count test failed."
    }

    $structuredContent = "quote `"word`"`npath\file`n"
    [System.IO.File]::WriteAllText($structuredFile, $structuredContent, $utf8NoBom)
    $result = Invoke-Head @("--json", $structuredFile)
    if ($result.ExitCode -ne 0) { throw "JSON formatting returned an error." }
    try {
        $json = ($result.Output -join "`n") | ConvertFrom-Json
    } catch {
        throw "JSON output was not valid JSON."
    }
    if ($json.output -cne $structuredContent) {
        throw "JSON output did not preserve quotes, backslashes, and newlines."
    }

    $result = Invoke-Head @("--csv", $structuredFile)
    $csvText = $result.Output -join "`n"
    if ($result.ExitCode -ne 0 -or $csvText -notmatch '(?s)^output\n"quote ""word""\npath\\file\n"$') {
        throw "CSV output did not quote and escape the selected content correctly."
    }

    $result = Invoke-Head @("--table", $linesFile)
    if ($result.ExitCode -ne 0 -or ($result.Output -join "`n") -cne "OUTPUT`n------`none`ntwo`nthree") {
        throw "Table output header test failed."
    }

    [System.IO.File]::WriteAllBytes($invalidUtf8File, [byte[]]@(0xff, 0x0a))
    $result = Invoke-Head @("--json", $invalidUtf8File)
    if ($result.ExitCode -ne 0) { throw "Invalid UTF-8 JSON formatting returned an error." }
    $invalidJson = ($result.Output -join "`n") | ConvertFrom-Json
    if ($invalidJson.output -cne "ÿ`n") {
        throw "Invalid UTF-8 input was not represented by a valid escaped JSON string."
    }

    $result = Invoke-Head @("--pipe", "cmd.exe /d /c more >NUL", $linesFile)
    if ($result.ExitCode -ne 0) { throw "Successful pipe command returned an error." }
    $result = Invoke-Head @("--pipe", "cmd.exe /d /c exit 7", $linesFile)
    if ($result.ExitCode -eq 0) { throw "Failed pipe command was reported as successful." }
    $result = Invoke-Head @("--pipe", "", $linesFile)
    if ($result.ExitCode -eq 0) { throw "Empty pipe command was reported as successful." }

    Write-Host "All head regression tests passed."
} finally {
    foreach ($path in @($linesFile, $structuredFile, $invalidUtf8File)) {
        if (Test-Path -LiteralPath $path) {
            Remove-Item -LiteralPath $path -Force
        }
    }
    if (Test-Path -LiteralPath $testDirectory) {
        Remove-Item -LiteralPath $testDirectory
    }
}
