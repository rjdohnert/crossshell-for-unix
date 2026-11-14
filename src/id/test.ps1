$ErrorActionPreference = "Stop"
$exe = (Resolve-Path (Join-Path $PSScriptRoot "..\..\bin\id.exe")).Path

function Quote-Argument([string]$Value) {
    return '"' + $Value.Replace('"', '\"') + '"'
}

function Invoke-Id([string[]]$Arguments) {
    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = $exe
    $start.UseShellExecute = $false
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    if ($start.PSObject.Properties.Name -contains "ArgumentList") {
        foreach ($argument in $Arguments) { $start.ArgumentList.Add($argument) }
    } else {
        $start.Arguments = (($Arguments | ForEach-Object { Quote-Argument $_ }) -join " ")
    }
    $process = [Diagnostics.Process]::Start($start)
    $stdout = $process.StandardOutput.ReadToEnd()
    $stderr = $process.StandardError.ReadToEnd()
    $process.WaitForExit()
    return [pscustomobject]@{ ExitCode = $process.ExitCode; Output = $stdout; Error = $stderr }
}

$user = Invoke-Id @("-u")
if ($user.ExitCode -ne 0 -or $user.Output.Trim() -notmatch "^S-\d-\d+-") {
    throw "id -u did not return the current user's SID: $($user.Error)"
}

$group = Invoke-Id @("-g")
if ($group.ExitCode -ne 0 -or $group.Output.Trim() -notmatch "^S-\d-\d+-") {
    throw "id -g did not return the primary group's SID: $($group.Error)"
}

$groups = Invoke-Id @("-Gn")
if ($groups.ExitCode -ne 0 -or [string]::IsNullOrWhiteSpace($groups.Output)) {
    throw "grouped short options -Gn failed: $($groups.Error)"
}

$real = Invoke-Id @("--real", "-u")
if ($real.ExitCode -ne 0 -or $real.Output -ne $user.Output) {
    throw "the Windows compatibility -r flag should report the same token identity"
}

$jsonResult = Invoke-Id @("--json")
if ($jsonResult.ExitCode -ne 0) { throw "JSON output failed: $($jsonResult.Error)" }
$record = $jsonResult.Output | ConvertFrom-Json
if ([string]::IsNullOrWhiteSpace($record.output)) { throw "JSON output field is empty" }

$invalidOption = Invoke-Id @("--invalid-option")
if ($invalidOption.ExitCode -ne 2) { throw "invalid option should return status 2" }

$extraOperand = Invoke-Id @("one", "two")
if ($extraOperand.ExitCode -ne 2) { throw "extra operand should return status 2" }

$missingPipe = Invoke-Id @("--pipe")
if ($missingPipe.ExitCode -ne 2) { throw "missing pipe command should return status 2" }

Write-Host "id tests passed"
