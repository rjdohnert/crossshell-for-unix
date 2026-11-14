$ErrorActionPreference = "Stop"
$exe = (Resolve-Path (Join-Path $PSScriptRoot "..\..\bin\install.exe")).Path
$temp = Join-Path $env:TEMP ("crossshell-install-test-" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $temp | Out-Null

function Invoke-Install([string[]]$Arguments) {
    $null = & $exe @Arguments 2>$null
    $exitCode = $LASTEXITCODE
    return $exitCode
}

function Assert-Equal([object]$Actual, [object]$Expected, [string]$Label) {
    if ($Actual -ne $Expected) { throw "$Label`: expected '$Expected', got '$Actual'" }
}

try {
    $source = Join-Path $temp "source"
    $destination = Join-Path $temp "destination"
    New-Item -ItemType Directory -Path (Join-Path $source "sub") -Force | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $source "empty") -Force | Out-Null
    Set-Content -LiteralPath (Join-Path $source "root.txt") -Value "root payload" -NoNewline
    Set-Content -LiteralPath (Join-Path $source "sub\child.txt") -Value "child payload" -NoNewline

    $copyStatus = Invoke-Install @("--all-subdirs", "--retries", "0", "--wait", "0", $source, $destination)
    Assert-Equal $copyStatus 1 "copy exit status"
    Assert-Equal (Get-Content -Raw (Join-Path $destination "root.txt")) "root payload" "root copy"
    Assert-Equal (Get-Content -Raw (Join-Path $destination "sub\child.txt")) "child payload" "subdirectory copy"
    if (-not (Test-Path (Join-Path $destination "empty"))) { throw "empty directory was not copied" }

    $extraFile = Join-Path $destination "extra.txt"
    $extraDir = Join-Path $destination "extra-dir"
    Set-Content -LiteralPath $extraFile -Value "extra"
    New-Item -ItemType Directory -Path $extraDir | Out-Null
    Set-Content -LiteralPath (Join-Path $extraDir "extra.txt") -Value "extra"
    $mirrorStatus = Invoke-Install @("--mirror", "--retries=0", "--wait=0", $source, $destination)
    if (($mirrorStatus -band 2) -eq 0) { throw "mirror did not report destination extras" }
    if ((Test-Path $extraFile) -or (Test-Path $extraDir)) { throw "mirror did not remove destination extras" }

    $dryDestination = Join-Path $temp "dry-run-target"
    $dryStatus = Invoke-Install @("--dry-run", "--all-subdirs", "--retries=0", "--wait=0", $source, $dryDestination)
    Assert-Equal $dryStatus 0 "dry-run exit status"
    if (Test-Path $dryDestination) { throw "dry-run created the destination tree" }

    $zeroDestination = Join-Path $temp "zero-target"
    $zeroStatus = Invoke-Install @("--create-zero", "--retries=0", "--wait=0", $source, $zeroDestination)
    Assert-Equal $zeroStatus 1 "create-zero exit status"
    if ((Get-Item (Join-Path $zeroDestination "root.txt")).Length -ne 0) {
        throw "create-zero destination file is not empty"
    }
    if (-not (Test-Path (Join-Path $source "root.txt"))) {
        throw "create-zero removed a source file"
    }

    $nestedDestination = Join-Path $source "nested-target"
    $nestedStatus = Invoke-Install @("--retries=0", "--wait=0", $source, $nestedDestination)
    Assert-Equal $nestedStatus 16 "nested destination rejection"
    if (Test-Path $nestedDestination) { throw "overlap validation created a nested destination" }

    $invalidNumberStatus = Invoke-Install @("--retries", "-1", $source, (Join-Path $temp "bad-target"))
    Assert-Equal $invalidNumberStatus 16 "invalid retry value"
    $invalidSizeStatus = Invoke-Install @("--max-size=-1", $source, (Join-Path $temp "bad-size-target"))
    Assert-Equal $invalidSizeStatus 16 "negative size value"
    $invalidMoveStatus = Invoke-Install @("--create-zero", "--move-files", $source, (Join-Path $temp "bad-move-target"))
    Assert-Equal $invalidMoveStatus 16 "unsafe create-zero/move combination"

    $moveSource = Join-Path $temp "move-source"
    $moveDestination = Join-Path $temp "move-destination"
    New-Item -ItemType Directory -Path (Join-Path $moveSource "sub") -Force | Out-Null
    Set-Content -LiteralPath (Join-Path $moveSource "sub\move.txt") -Value "move me" -NoNewline
    $moveStatus = Invoke-Install @("--move-all", "--all-subdirs", "--retries=0", "--wait=0", $moveSource, $moveDestination)
    Assert-Equal $moveStatus 1 "move-all exit status"
    if (Test-Path $moveSource) { throw "move-all did not remove the copied source tree" }
    Assert-Equal (Get-Content -Raw (Join-Path $moveDestination "sub\move.txt")) "move me" "move-all destination"

    Write-Host "install tests passed"
} finally {
    Remove-Item -LiteralPath $temp -Recurse -Force -ErrorAction SilentlyContinue
}
