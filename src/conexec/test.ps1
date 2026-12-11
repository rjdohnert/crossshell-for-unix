[CmdletBinding()]
param(
    [string]$Conexec = (Join-Path $PSScriptRoot '..\..\bin\conexec.exe'),
    [ValidateSet('auto', 'clang', 'cl')]
    [string]$Compiler = 'auto'
)

$ErrorActionPreference = 'Stop'
$conexecPath = (Resolve-Path -LiteralPath $Conexec).Path
$testRoot = Join-Path ([IO.Path]::GetTempPath()) ("conexec-tests-" + [Guid]::NewGuid().ToString('N'))
$testExecutable = Join-Path ([IO.Path]::GetTempPath()) ("conexec-security-tests-" + [Guid]::NewGuid().ToString('N') + '.exe')
$preservedWorkspaces = [Collections.Generic.List[string]]::new()
New-Item -ItemType Directory -Path $testRoot | Out-Null

function Invoke-Conexec {
    param(
        [string[]]$Arguments,
        [string]$InputText = ''
    )

    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = $conexecPath
    $start.WorkingDirectory = $testRoot
    $start.UseShellExecute = $false
    $start.RedirectStandardInput = $true
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $start.CreateNoWindow = $true
    foreach ($argument in $Arguments) {
        $start.ArgumentList.Add($argument)
    }

    $process = [Diagnostics.Process]::Start($start)
    $stdoutTask = $process.StandardOutput.ReadToEndAsync()
    $stderrTask = $process.StandardError.ReadToEndAsync()
    if ($InputText) {
        $process.StandardInput.WriteLine($InputText)
    }
    $process.StandardInput.Close()
    $process.WaitForExit()
    [pscustomobject]@{
        ExitCode = $process.ExitCode
        Output = $stdoutTask.Result + $stderrTask.Result
    }
}

function Get-PreservedWorkspace {
    param([string]$Output)
    $plainOutput = $Output -replace "`e\[[0-9;]*m", ''
    $match = [regex]::Match(
        $plainOutput,
        '(?:Sandboxed output preserved in:|Staged outputs remain at)\s*(.+)')
    if (-not $match.Success) {
        throw "conexec did not report the preserved workspace: $plainOutput"
    }
    $workspacePath = $match.Groups[1].Value.Trim()
    $preservedWorkspaces.Add($workspacePath)
    $workspacePath
}

try {
    if ($Compiler -eq 'auto') {
        if (Get-Command clang++ -ErrorAction SilentlyContinue) {
            $Compiler = 'clang'
        } elseif (Get-Command cl.exe -ErrorAction SilentlyContinue) {
            $Compiler = 'cl'
        } else {
            throw 'The conexec security tests require clang++ or cl.exe.'
        }
    }

    $testSource = Join-Path $PSScriptRoot 'tests\security_engine_tests.cpp'
    $engineSource = Join-Path $PSScriptRoot 'security_engine.cpp'
    if ($Compiler -eq 'clang') {
        & clang++ -std=c++17 -DWIN32_LEAN_AND_MEAN -DNOMINMAX `
            -o $testExecutable $testSource $engineSource -ladvapi32 -luserenv
    } else {
        & cl.exe /nologo /EHsc /std:c++17 /DWIN32_LEAN_AND_MEAN /DNOMINMAX `
            "/Fe:$testExecutable" $testSource $engineSource advapi32.lib userenv.lib
    }
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to build the conexec security tests (exit $LASTEXITCODE)."
    }
    & $testExecutable
    if ($LASTEXITCODE -ne 0) {
        throw "The conexec security engine tests failed (exit $LASTEXITCODE)."
    }

    $stagingRoot = Join-Path $testRoot 'staging'
    $outsideRoot = Join-Path $testRoot 'outside'
    New-Item -ItemType Directory -Path $stagingRoot, $outsideRoot | Out-Null
    Set-Content -LiteralPath (Join-Path $outsideRoot 'secret.txt') -Value 'outside' -Encoding Ascii
    Set-Content -LiteralPath (Join-Path $stagingRoot 'seed.txt') -Value 'before' -Encoding Ascii
    New-Item -ItemType Junction -Path (Join-Path $stagingRoot 'linked') -Target $outsideRoot | Out-Null

    $staged = Invoke-Conexec @(
        '-4', '-s', '-d', $stagingRoot, '--', 'cmd.exe', '/c',
        'echo modified>seed.txt & echo created>output.txt'
    )
    if ($staged.ExitCode -ne 0) {
        throw "AppContainer staging smoke test failed: $($staged.Output)"
    }
    $workspace = Get-PreservedWorkspace $staged.Output
    if (Test-Path -LiteralPath (Join-Path $workspace 'linked')) {
        throw 'Staging followed or copied a junction instead of skipping the reparse point.'
    }
    if ((Get-Content -LiteralPath (Join-Path $workspace 'seed.txt') -Raw).Trim() -ne 'modified' -or
        (Get-Content -LiteralPath (Join-Path $workspace 'output.txt') -Raw).Trim() -ne 'created') {
        throw 'The AppContainer could not modify staged files and create workspace output.'
    }
    Remove-Item -LiteralPath $workspace -Recurse -Force

    $successRoot = Join-Path $testRoot 'successful-commit'
    New-Item -ItemType Directory -Path $successRoot | Out-Null
    $successfulCommit = Invoke-Conexec @(
        '-3', '-d', $successRoot, '--', 'cmd.exe', '/c', 'echo committed>result.txt'
    ) 'y'
    if ($successfulCommit.ExitCode -ne 0 -or
        (Get-Content -LiteralPath (Join-Path $successRoot 'result.txt') -Raw).Trim() -ne 'committed') {
        throw "Successful output commit test failed: $($successfulCommit.Output)"
    }

    $hardLinkRoot = Join-Path $testRoot 'hardlink-commit'
    $hardLinkTarget = Join-Path $testRoot 'hardlink-target.txt'
    New-Item -ItemType Directory -Path $hardLinkRoot | Out-Null
    Set-Content -LiteralPath $hardLinkTarget -Value 'outside' -Encoding Ascii
    New-Item -ItemType HardLink -Path (Join-Path $hardLinkRoot 'linked.txt') -Target $hardLinkTarget | Out-Null
    $hardLinkCommit = Invoke-Conexec @(
        '-3', '-d', $hardLinkRoot, '--', 'cmd.exe', '/c', 'echo sandbox>linked.txt'
    ) 'y'
    if ($hardLinkCommit.ExitCode -ne 0 -or
        (Get-Content -LiteralPath $hardLinkTarget -Raw).Trim() -ne 'outside' -or
        (Get-Content -LiteralPath (Join-Path $hardLinkRoot 'linked.txt') -Raw).Trim() -ne 'sandbox') {
        throw "Hard-link commit isolation test failed: $($hardLinkCommit.Output)"
    }

    $commitRoot = Join-Path $testRoot 'commit'
    $escapeTarget = Join-Path $testRoot 'escape-target'
    New-Item -ItemType Directory -Path $commitRoot, $escapeTarget | Out-Null
    New-Item -ItemType Junction -Path (Join-Path $commitRoot 'escape') -Target $escapeTarget | Out-Null
    $escapeCommit = Invoke-Conexec @(
        '-3', '-s', '-d', $commitRoot, '--', 'cmd.exe', '/c',
        'mkdir escape & echo blocked>escape\blocked.txt'
    ) 'y'
    if ($escapeCommit.ExitCode -eq 0 -or
        (Test-Path -LiteralPath (Join-Path $escapeTarget 'blocked.txt'))) {
        throw "Commit containment test failed: $($escapeCommit.Output)"
    }
    $workspace = Get-PreservedWorkspace $escapeCommit.Output
    Remove-Item -LiteralPath $workspace -Recurse -Force

    $copyFailureRoot = Join-Path $testRoot 'copy-failure'
    New-Item -ItemType Directory -Path $copyFailureRoot | Out-Null
    Set-Content -LiteralPath (Join-Path $copyFailureRoot 'blocked') -Value 'file' -Encoding Ascii
    $copyFailure = Invoke-Conexec @(
        '-3', '-d', $copyFailureRoot, '--', 'cmd.exe', '/c',
        'del /f /q blocked & mkdir blocked & echo blocked>blocked\child.txt'
    ) 'y'
    if ($copyFailure.ExitCode -eq 0 -or
        $copyFailure.Output -notmatch 'Commit incomplete' -or
        $copyFailure.Output -match 'Successfully committed') {
        throw "Failed-copy reporting test failed: $($copyFailure.Output)"
    }
    $workspace = Get-PreservedWorkspace $copyFailure.Output
    Remove-Item -LiteralPath $workspace -Recurse -Force

    Write-Host 'PASS conexec Windows integration tests'
} finally {
    if (Test-Path -LiteralPath $testExecutable) {
        Remove-Item -LiteralPath $testExecutable -Force
    }
    $workspacePrefix = Join-Path ([IO.Path]::GetTempPath()) 'runcon_ws_'
    foreach ($workspacePath in $preservedWorkspaces) {
        $resolvedWorkspace = [IO.Path]::GetFullPath($workspacePath)
        if ($resolvedWorkspace.StartsWith($workspacePrefix, [StringComparison]::OrdinalIgnoreCase) -and
            (Test-Path -LiteralPath $resolvedWorkspace)) {
            Remove-Item -LiteralPath $resolvedWorkspace -Recurse -Force
        }
    }
    if (Test-Path -LiteralPath $testRoot) {
        Remove-Item -LiteralPath $testRoot -Recurse -Force
    }
}
