[CmdletBinding()]
param([switch]$SkipBuild)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

function Assert([bool]$Condition, [string]$Message) {
    if (-not $Condition) { throw $Message }
}

function Invoke-ExpectFailure([string[]]$Arguments, [string]$Message) {
    & $script:Executable @Arguments *> $null
    Assert ($LASTEXITCODE -ne 0) $Message
}

Push-Location $PSScriptRoot
try {
    if (-not $SkipBuild) {
        & .\build.ps1 -Compiler auto -NoInstall
        Assert ($LASTEXITCODE -eq 0) 'xorriso build failed.'
    }
    $script:Executable = Join-Path $PSScriptRoot 'xorriso.exe'
    $TempRoot = Join-Path ([IO.Path]::GetTempPath()) ('crossshell-xorriso-test-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path (Join-Path $TempRoot 'source\nested\empty') -Force | Out-Null
    [IO.File]::WriteAllBytes((Join-Path $TempRoot 'source\hello.txt'), [Text.Encoding]::ASCII.GetBytes('hello xorriso'))
    [IO.File]::WriteAllBytes((Join-Path $TempRoot 'source\Résumé 2026.txt'), [Text.Encoding]::UTF8.GetBytes('Unicode name'))
    [IO.File]::WriteAllBytes((Join-Path $TempRoot 'source\a+b.txt'), [byte[]](1))
    [IO.File]::WriteAllBytes((Join-Path $TempRoot 'source\a=b.txt'), [byte[]](2))
    [IO.File]::WriteAllBytes((Join-Path $TempRoot 'source\nested\Very Long Original Filename.bin'), [byte[]](1, 2, 3, 4))
    [IO.File]::WriteAllBytes((Join-Path $TempRoot 'source\nested\large.bin'), (1..150000 | ForEach-Object { [byte]($_ % 251) }))
    $StressPath = Join-Path $TempRoot 'source\nested\stress.bin'
    $stream = [IO.File]::OpenWrite($StressPath)
    try {
        $block = [byte[]]::new(1MB)
        for ($blockIndex = 0; $blockIndex -lt 8; ++$blockIndex) { $stream.Write($block, 0, $block.Length) }
    } finally { $stream.Dispose() }
    [IO.File]::WriteAllBytes((Join-Path $TempRoot 'source\empty.dat'), @())

    $Image = Join-Path $TempRoot 'roundtrip.iso'
    & $Executable -as mkisofs -o $Image -V ROUNDTRIP (Join-Path $TempRoot 'source') *> $null
    Assert ($LASTEXITCODE -eq 0) 'ISO creation failed.'
    $ImageBytes = [IO.File]::ReadAllBytes($Image)
    Assert ($ImageBytes.Length % 2048 -eq 0) 'ISO length is not sector aligned.'
    Assert ([Text.Encoding]::ASCII.GetString($ImageBytes, 32769, 5) -eq 'CD001') 'PVD identifier is invalid.'
    Assert ([BitConverter]::ToUInt32($ImageBytes, 32768 + 156 + 2) -ne 0) 'Root directory extent is zero.'

    & $Executable -indev $Image -toc *> $null
    Assert ($LASTEXITCODE -eq 0) 'ISO inspection failed.'
    $Target = Join-Path $TempRoot 'output'
    & $Executable -extract $Image $Target *> $null
    Assert ($LASTEXITCODE -eq 0) 'ISO extraction failed.'
    Assert ([IO.File]::ReadAllText((Join-Path $Target 'hello.txt')) -eq 'hello xorriso') 'Round-trip content differs.'
    Assert ([IO.File]::ReadAllText((Join-Path $Target 'Résumé 2026.txt')) -eq 'Unicode name') 'Joliet Unicode name was not preserved.'
    Assert ((Get-Item (Join-Path $Target 'nested\large.bin')).Length -eq 150000) 'Large-file length differs.'
    Assert ((Get-Item (Join-Path $Target 'nested\stress.bin')).Length -eq 8MB) 'Multi-chunk file extraction differs.'
    Assert ((Get-Item (Join-Path $Target 'nested\Very Long Original Filename.bin')).Length -eq 4) 'Long filename was not preserved.'
    Assert (Test-Path (Join-Path $Target 'a+b.txt')) 'Colliding ISO identifier lost its first original name.'
    Assert (Test-Path (Join-Path $Target 'a=b.txt')) 'Colliding ISO identifier lost its second original name.'
    Assert ((Get-Item (Join-Path $Target 'empty.dat')).Length -eq 0) 'Empty file was not extracted.'
    Assert (Test-Path (Join-Path $Target 'nested\empty')) 'Empty directory was not extracted.'

    $LevelOneImage = Join-Path $TempRoot 'level1.iso'
    & $Executable -as mkisofs -iso-level 1 -o $LevelOneImage (Join-Path $TempRoot 'source') *> $null
    Assert ($LASTEXITCODE -eq 0) 'Level 1 ISO creation failed.'
    $LevelOneBytes = [IO.File]::ReadAllBytes($LevelOneImage)
    $RootExtent = [BitConverter]::ToUInt32($LevelOneBytes, 32768 + 158)
    $RootLength = [BitConverter]::ToUInt32($LevelOneBytes, 32768 + 166)
    $directory = [byte[]]::new($RootLength)
    [Array]::Copy($LevelOneBytes, $RootExtent * 2048, $directory, 0, $RootLength)
    $cursor = 0
    while ($cursor -lt $RootLength) {
        $recordLength = $directory[$cursor]
        if ($recordLength -eq 0) {
            $cursor += 2048 - ($cursor % 2048)
            continue
        }
        $nameLength = $directory[$cursor + 32]
        $primaryName = [Text.Encoding]::ASCII.GetString($directory, $cursor + 33, $nameLength)
        if ($nameLength -gt 1) {
            Assert ($primaryName -match '^[A-Z0-9_]{1,8}(\.[A-Z0-9_]{1,3})?;1$|^[A-Z0-9_]{1,8}$') "Invalid Level 1 identifier: $primaryName"
        }
        $cursor += $recordLength
    }

    $RockRidgeImage = Join-Path $TempRoot 'rockridge.iso'
    [IO.File]::WriteAllBytes($RockRidgeImage, $ImageBytes)
    $stream = [IO.File]::Open($RockRidgeImage, [IO.FileMode]::Open, [IO.FileAccess]::ReadWrite)
    try {
        $stream.Position = 34816
        $stream.WriteByte(0)
    } finally { $stream.Dispose() }
    $RockRidgeOutput = Join-Path $TempRoot 'rockridge-output'
    & $Executable -extract $RockRidgeImage $RockRidgeOutput *> $null
    Assert ($LASTEXITCODE -eq 0) 'Primary/Rock Ridge extraction failed.'
    Assert (Test-Path (Join-Path $RockRidgeOutput 'Résumé 2026.txt')) 'Rock Ridge NM name preservation failed.'

    Invoke-ExpectFailure @('-unknown') 'Unknown command-line options must fail.'
    Invoke-ExpectFailure @('-as', 'mkisofs', '-o') 'Missing option values must fail.'
    Invoke-ExpectFailure @('-as', 'mkisofs', '-o', (Join-Path $TempRoot 'source\inside.iso'), (Join-Path $TempRoot 'source')) 'Output inside the source tree must fail.'

    $Malformed = Join-Path $TempRoot 'malformed.iso'
    [IO.File]::WriteAllBytes($Malformed, $ImageBytes)
    $stream = [IO.File]::Open($Malformed, [IO.FileMode]::Open, [IO.FileAccess]::ReadWrite)
    try {
            foreach ($descriptor in @(32768, 34816)) {
                $stream.Position = $descriptor + 158
                $stream.Write([byte[]](0xff, 0xff, 0xff, 0xff), 0, 4)
                $stream.Position = $descriptor + 162
                $stream.Write([byte[]](0xff, 0xff, 0xff, 0xff), 0, 4)
            }
    } finally { $stream.Dispose() }
    $BadOutput = Join-Path $TempRoot 'bad-output'
    Invoke-ExpectFailure @('-extract', $Malformed, $BadOutput) 'Out-of-range directory extents must fail.'
    Assert (-not (Test-Path $BadOutput)) 'Failed extraction must not leave a partial target.'

    $Traversal = Join-Path $TempRoot 'traversal.iso'
    [IO.File]::WriteAllBytes($Traversal, $ImageBytes)
    $Needle = [byte[]](0, 104, 0, 101, 0, 108, 0, 108, 0, 111, 0, 46, 0, 116, 0, 120, 0, 116)
    $Replacement = [byte[]](0, 46, 0, 46, 0, 47, 0, 69, 0, 86, 0, 73, 0, 76)
    $position = -1
    for ($i = 0; $i -le $ImageBytes.Length - $Needle.Length; ++$i) {
        $match = $true
        for ($j = 0; $j -lt $Needle.Length; ++$j) {
            if ($ImageBytes[$i + $j] -ne $Needle[$j]) { $match = $false; break }
        }
        if ($match) { $position = $i; break }
    }
    Assert ($position -ge 0) 'Test fixture did not contain the expected ISO filename.'
    $stream = [IO.File]::Open($Traversal, [IO.FileMode]::Open, [IO.FileAccess]::ReadWrite)
    try {
        $stream.Position = $position
        $stream.Write($Replacement, 0, $Replacement.Length)
    } finally { $stream.Dispose() }
    $TraversalOutput = Join-Path $TempRoot 'traversal-output'
    Invoke-ExpectFailure @('-extract', $Traversal, $TraversalOutput) 'Path traversal records must be rejected.'
    Assert (-not (Test-Path (Join-Path $TempRoot 'EVIL.TXT'))) 'Path traversal created a file outside the target.'

    $Existing = Join-Path $TempRoot 'existing'
    New-Item -ItemType Directory -Path $Existing | Out-Null
    Invoke-ExpectFailure @('-extract', $Image, $Existing) 'Extraction must reject an existing target instead of merging.'

    for ($case = 0; $case -lt 32; ++$case) {
        $Fuzz = Join-Path $TempRoot "fuzz-$case.iso"
        $FuzzBytes = [byte[]]::new($ImageBytes.Length)
        [Array]::Copy($ImageBytes, $FuzzBytes, $ImageBytes.Length)
        $FuzzBytes[32768 + ($case % 2048)] = [byte](($FuzzBytes[32768 + ($case % 2048)] + 0x41) -band 0xff)
        [IO.File]::WriteAllBytes($Fuzz, $FuzzBytes)
        $FuzzOutput = Join-Path $TempRoot "fuzz-output-$case"
        & $Executable -extract $Fuzz $FuzzOutput *> $null
        if (Test-Path $FuzzOutput) {
            Assert ($LASTEXITCODE -eq 0) 'A failed fuzz extraction left an output tree.'
        }
    }

    if (Get-Command Mount-DiskImage -ErrorAction SilentlyContinue) {
        $mounted = Mount-DiskImage -ImagePath $Image -PassThru
        try {
            Start-Sleep -Milliseconds 300
            $volume = Get-Volume -DiskImage $mounted
            $drive = "$($volume.DriveLetter):"
            Assert (Test-Path (Join-Path $drive 'Résumé 2026.txt')) 'Windows could not read the generated Joliet image.'
        } finally {
            Dismount-DiskImage -ImagePath $Image
        }
    }

    Write-Host '[PASS] xorriso tests'
} finally {
    if (Get-Variable TempRoot -ErrorAction SilentlyContinue) {
        Remove-Item -LiteralPath $TempRoot -Recurse -Force -ErrorAction SilentlyContinue
    }
    Pop-Location
}

exit 0
