$ErrorActionPreference = "Stop"
$exe = (Resolve-Path (Join-Path $PSScriptRoot "..\..\bin\iconv.exe")).Path
$temp = Join-Path $env:TEMP ("crossshell-iconv-test-" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $temp | Out-Null

function Assert-Bytes([byte[]]$Actual, [byte[]]$Expected, [string]$Label) {
    if ($Actual.Length -ne $Expected.Length) {
        throw "$Label length mismatch: expected $($Expected.Length), got $($Actual.Length)"
    }
    for ($i = 0; $i -lt $Expected.Length; $i++) {
        if ($Actual[$i] -ne $Expected[$i]) {
            throw "$Label mismatch at byte $i"
        }
    }
}

try {
    $utf8 = [System.Text.UTF8Encoding]::new($false)
    $input = Join-Path $temp "input.txt"
    $utf16 = Join-Path $temp "utf16.bin"
    $roundTrip = Join-Path $temp "roundtrip.txt"
    $text = "Grüße"
    [IO.File]::WriteAllBytes($input, $utf8.GetBytes($text))

    & $exe -f UTF-8 -t UTF-16LE $input -o $utf16
    if ($LASTEXITCODE -ne 0) { throw "UTF-8 to UTF-16LE conversion failed" }
    Assert-Bytes ([IO.File]::ReadAllBytes($utf16)) ([Text.Encoding]::Unicode.GetBytes($text)) "UTF-16LE"

    & $exe -f UTF-16LE -t UTF-8 $utf16 -o $roundTrip
    if ($LASTEXITCODE -ne 0) { throw "UTF-16LE to UTF-8 conversion failed" }
    Assert-Bytes ([IO.File]::ReadAllBytes($roundTrip)) ($utf8.GetBytes($text)) "UTF-8 round trip"

    $utf32be = Join-Path $temp "utf32be.bin"
    $asciiOutput = Join-Path $temp "ascii.txt"
    [IO.File]::WriteAllBytes($utf32be, [byte[]](0, 0, 0, 65))
    & $exe -f UTF-32BE -t ASCII $utf32be -o $asciiOutput
    if ($LASTEXITCODE -ne 0) { throw "UTF-32BE conversion failed" }
    Assert-Bytes ([IO.File]::ReadAllBytes($asciiOutput)) ([byte[]](65)) "UTF-32BE"

    $invalid = Join-Path $temp "invalid.bin"
    $discarded = Join-Path $temp "discarded.bin"
    [IO.File]::WriteAllBytes($invalid, [byte[]](97, 255, 98))
    & $exe -f UTF-8 -t UTF-8 $invalid -o $discarded 2>$null
    if ($LASTEXITCODE -ne 1) { throw "invalid UTF-8 should return status 1" }
    & $exe -c -f UTF-8 -t UTF-8 $invalid -o $discarded
    if ($LASTEXITCODE -ne 0) { throw "-c should discard the invalid UTF-8 byte" }
    Assert-Bytes ([IO.File]::ReadAllBytes($discarded)) ([byte[]](97, 98)) "discard invalid"

    $jsonLines = & $exe --json -f UTF-8 -t UTF-8 $input
    if ($LASTEXITCODE -ne 0) { throw "JSON conversion failed" }
    $record = ($jsonLines -join "`n") | ConvertFrom-Json
    if ($record.encoding -ne "UTF-8") { throw "JSON output is missing the canonical encoding" }
    Assert-Bytes ([Convert]::FromBase64String($record.data_base64)) ($utf8.GetBytes($text)) "JSON payload"

    & $exe --from-code 2>$null
    if ($LASTEXITCODE -ne 2) { throw "missing encoding value should return status 2" }

    Write-Host "iconv tests passed"
    exit 0
} finally {
    Remove-Item -LiteralPath $temp -Recurse -Force -ErrorAction SilentlyContinue
}
