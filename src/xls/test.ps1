[CmdletBinding()]
param([switch]$SkipBuild)

$ErrorActionPreference = 'Stop'
if (-not $SkipBuild) {
    & (Join-Path $PSScriptRoot 'build.ps1')
    if ($LASTEXITCODE -ne 0) { throw 'xls build failed.' }
}
$XlsPath = Join-Path $PSScriptRoot '..\..\bin\xls.exe'
if (-not (Test-Path -LiteralPath $XlsPath -PathType Leaf)) {
    throw "xls executable not found: $XlsPath"
}

$Work = Join-Path $PSScriptRoot "test-work-$PID"
New-Item -ItemType Directory -Path $Work -Force | Out-Null
$Passed = 0
$Skipped = 0

if (-not ('XlsTestAllocation' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class XlsTestAllocation {
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern uint GetCompressedFileSize(string path, out uint high);
    public static ulong Get(string path) {
        uint high;
        uint low = GetCompressedFileSize(path, out high);
        int error = Marshal.GetLastWin32Error();
        if (low == UInt32.MaxValue && error != 0) {
            throw new System.ComponentModel.Win32Exception(error);
        }
        return ((ulong)high << 32) | low;
    }
}
'@
}

function Invoke-Xls([string[]]$Arguments) {
    $stdoutPath = Join-Path $Work "stdout-$([guid]::NewGuid().ToString('N')).txt"
    $stderrPath = Join-Path $Work "stderr-$([guid]::NewGuid().ToString('N')).txt"
    $quotedArguments = foreach ($argument in $Arguments) {
        $escaped = $argument -replace '(\\*)"', '$1$1\"'
        $escaped = $escaped -replace '(\\+)$', '$1$1'
        '"' + $escaped + '"'
    }
    $process = Start-Process -FilePath $script:XlsPath -ArgumentList ($quotedArguments -join ' ') `
        -Wait -PassThru -RedirectStandardOutput $stdoutPath -RedirectStandardError $stderrPath
    $stdout = if (Test-Path -LiteralPath $stdoutPath) {
        [IO.File]::ReadAllText($stdoutPath, [Text.Encoding]::UTF8)
    } else { '' }
    $stderr = if (Test-Path -LiteralPath $stderrPath) {
        [IO.File]::ReadAllText($stderrPath, [Text.Encoding]::UTF8)
    } else { '' }
    Remove-Item -LiteralPath $stdoutPath, $stderrPath -Force -ErrorAction SilentlyContinue
    [pscustomobject]@{
        ExitCode = $process.ExitCode
        Output = $stdout + $stderr
    }
}

function Assert-True([bool]$Condition, [string]$Message) {
    if (-not $Condition) { throw $Message }
    $script:Passed++
}

function Format-XlsSize([uint64]$Bytes) {
    $units = @('B', 'KB', 'MB', 'GB', 'TB')
    $value = [double]$Bytes
    $index = 0
    while ($value -ge 1024 -and $index -lt 4) {
        $value /= 1024
        $index++
    }
    if ($index -eq 0) { return "$Bytes B" }
    return $value.ToString('0.0', [Globalization.CultureInfo]::InvariantCulture) + ' ' + $units[$index]
}

try {
    $unicodeDir = Join-Path $Work 'Unicode-雪'
    $childDir = Join-Path $unicodeDir 'child'
    New-Item -ItemType Directory -Path $childDir -Force | Out-Null
    $dataPath = Join-Path $childDir 'data-é.txt'
    [IO.File]::WriteAllBytes($dataPath, [byte[]](1, 2, 3, 4, 5))

    $missing = Invoke-Xls @('-n', (Join-Path $Work 'does-not-exist'))
    Assert-True ($missing.ExitCode -ne 0 -and $missing.Output -match 'Cannot query volume|Cannot enumerate') `
        'Missing paths must produce an error and a nonzero exit code.'

    $multi = Invoke-Xls @('-n', $unicodeDir, $childDir)
    Assert-True ($multi.ExitCode -ne 0 -and $multi.Output -match 'Multiple path operands') `
        'Additional path operands must be rejected explicitly.'

    $raw = Invoke-Xls @('-n', '-l', '-b', $childDir)
    Assert-True ($raw.ExitCode -eq 0 -and $raw.Output -match '\s5\s+data-é\.txt') `
        'Raw byte mode must print unformatted byte counts.'

    $human = Invoke-Xls @('-n', '-l', '-h', $childDir)
    Assert-True ($human.ExitCode -eq 0 -and $human.Output -match '\s5 B\s+data-é\.txt') `
        'Human-readable mode must print unit suffixes.'

    $combined = Invoke-Xls @('-nla', $childDir)
    Assert-True ($combined.ExitCode -eq 0 -and $combined.Output.Contains('On-disk allocation')) `
        'Combined short options must be accepted.'

    $sortDir = Join-Path $Work 'sort'
    New-Item -ItemType Directory -Path (Join-Path $sortDir 'zdir'), (Join-Path $sortDir 'adir') -Force | Out-Null
    [IO.File]::WriteAllBytes((Join-Path $sortDir 'z.txt'), [byte[]](1))
    [IO.File]::WriteAllBytes((Join-Path $sortDir 'a.txt'), [byte[]](1))
    $reverse = Invoke-Xls @('-n', '-r', $sortDir)
    $reverseNames = @()
    foreach ($line in ($reverse.Output -split '\r?\n')) {
        if ($line -match '^(adir|zdir|a\.txt|z\.txt)\s') {
            $reverseNames += $matches[1]
        }
    }
    Assert-True ($reverse.ExitCode -eq 0 -and
        $reverseNames.Count -eq 4 -and
        $reverseNames[0] -in @('adir', 'zdir') -and
        $reverseNames[1] -in @('adir', 'zdir') -and
        $reverseNames[2] -in @('a.txt', 'z.txt') -and
        $reverseNames[3] -in @('a.txt', 'z.txt')) `
        'Reverse sorting must retain directories before files.'

    $deepRoot = Join-Path $Work 'deep'
    $deepCursor = $deepRoot
    New-Item -ItemType Directory -Path $deepCursor -Force | Out-Null
    for ($depth = 0; $depth -lt 40; ++$depth) {
        $deepCursor = Join-Path $deepCursor "d$depth"
        New-Item -ItemType Directory -Path $deepCursor -Force | Out-Null
    }
    [IO.File]::WriteAllText((Join-Path $deepCursor 'bottom.txt'), 'deep')
    $deep = Invoke-Xls @('-n', '-R', $deepRoot)
    Assert-True ($deep.ExitCode -eq 0 -and $deep.Output.Contains('bottom.txt')) `
        'Iterative recursive traversal must handle deep directory trees.'

    $listing = Invoke-Xls @('-R', '-l', '-c', '-h', $unicodeDir)
    Assert-True ($listing.ExitCode -eq 0) "Unicode recursive listing failed: $($listing.Output)"
    Assert-True ($listing.Output.Contains('Unicode-雪') -and $listing.Output.Contains('data-é.txt') -and
        $listing.Output.Contains('On-disk allocation')) `
        'Listing must show the Unicode fixture file and allocation metadata.'
    $expectedAllocation = [XlsTestAllocation]::Get($dataPath)
    Assert-True ($listing.Output -match ([regex]::Escape((Format-XlsSize $expectedAllocation)) + '\s+data-é\.txt')) `
        "Reported allocation must match GetCompressedFileSizeW ($expectedAllocation bytes)."
    Assert-True (-not $listing.Output.Contains([string][char]27)) `
        'Redirected output must not contain ANSI color sequences.'

    $sparsePath = Join-Path $childDir 'sparse.dat'
    [IO.File]::WriteAllBytes($sparsePath, [byte[]]@())
    $fsutilPath = Join-Path $env:SystemRoot 'System32\fsutil.exe'
    $sparseCreated = $false
    if (Test-Path -LiteralPath $fsutilPath) {
        & $fsutilPath sparse setflag $sparsePath 2>$null | Out-Null
        if ($LASTEXITCODE -eq 0) {
            try {
                $stream = [IO.File]::Open($sparsePath, [IO.FileMode]::Open, [IO.FileAccess]::ReadWrite)
                try {
                    $stream.SetLength(1048576)
                    $stream.Position = 1048575
                    $stream.WriteByte(7)
                } finally {
                    $stream.Dispose()
                }
                $sparseCreated = $true
            } catch {
                $Skipped++
                Write-Host "SKIP: Sparse fixture unavailable ($($_.Exception.Message))"
            }
        } else {
            $Skipped++
            Write-Host 'SKIP: Filesystem does not permit sparse-file fixtures.'
        }
    } else {
        $Skipped++
        Write-Host 'SKIP: fsutil.exe is unavailable for sparse-file fixtures.'
    }
    if ($sparseCreated) {
        $sparseListing = Invoke-Xls @('-n', '-l', '-h', $childDir)
        $sparseAllocation = [XlsTestAllocation]::Get($sparsePath)
        $sparseRow = @($sparseListing.Output -split '\r?\n' |
            Where-Object { $_ -match 'sparse\.dat' } | Select-Object -First 1)
        Assert-True ($sparseListing.ExitCode -eq 0 -and
            $sparseRow.Count -eq 1 -and $sparseRow[0] -match 'P' -and
            $sparseAllocation -lt 1048576 -and
            $sparseRow[0].Contains((Format-XlsSize $sparseAllocation))) `
            'Sparse-file listing must identify the sparse attribute and report its on-disk allocation.'
    }

    $junctionPath = Join-Path $childDir 'back-to-root'
    $junctionCreated = $false
    try {
        New-Item -ItemType Junction -Path $junctionPath -Target $unicodeDir -ErrorAction Stop | Out-Null
        $junctionCreated = $true
    } catch {
        $Skipped++
        Write-Host "SKIP: Junction fixture unavailable ($($_.Exception.Message))"
    }
    if ($junctionCreated) {
        $loop = Invoke-Xls @('-n', '-R', $unicodeDir)
        Assert-True ($loop.ExitCode -eq 0 -and $loop.Output -match 'Not following reparse-point directory') `
            'Recursive traversal must list but not follow a junction.'
    }

    $protectedPath = Join-Path $env:SystemDrive 'System Volume Information'
    if (Test-Path -LiteralPath $protectedPath -PathType Container) {
        $isInaccessible = $false
        try {
            Get-ChildItem -LiteralPath $protectedPath -ErrorAction Stop | Select-Object -First 1 | Out-Null
        } catch {
            $isInaccessible = $true
        }
        if ($isInaccessible) {
            $inaccessible = Invoke-Xls @('-n', $protectedPath)
            Assert-True ($inaccessible.ExitCode -ne 0) `
                'An inaccessible system directory must produce a nonzero exit code.'
        } else {
            $Skipped++
            Write-Host 'SKIP: System Volume Information is accessible in this security context.'
        }
    } else {
        $Skipped++
        Write-Host 'SKIP: System Volume Information is not available.'
    }

    foreach ($fixture in @(
        @{ Name = 'UNC'; Variable = 'XLS_TEST_UNC_PATH' },
        @{ Name = 'mount-point'; Variable = 'XLS_TEST_MOUNT_PATH' },
        @{ Name = 'inaccessible'; Variable = 'XLS_TEST_INACCESSIBLE_PATH' }
    )) {
        $path = [Environment]::GetEnvironmentVariable($fixture.Variable)
        if ([string]::IsNullOrWhiteSpace($path) -or
            -not (Test-Path -LiteralPath $path -PathType Container)) {
            $Skipped++
            Write-Host "SKIP: Optional $($fixture.Name) fixture not configured."
            continue
        }
        $result = Invoke-Xls @('-n', $path)
        if ($fixture.Name -eq 'inaccessible') {
            Assert-True ($result.ExitCode -ne 0) 'Inaccessible path must fail with a nonzero exit code.'
        } else {
            Assert-True ($result.ExitCode -eq 0) "$($fixture.Name) path failed: $($result.Output)"
        }
    }

    Write-Host "xls tests passed: $Passed; skipped optional fixtures: $Skipped."
} finally {
    Remove-Item -LiteralPath $Work -Recurse -Force -ErrorAction SilentlyContinue
}
