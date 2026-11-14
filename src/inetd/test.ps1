$ErrorActionPreference = "Stop"
$exe = (Resolve-Path (Join-Path $PSScriptRoot "..\..\bin\inetd.exe")).Path
$temp = Join-Path $env:TEMP ("crossshell-inetd-test-" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $temp | Out-Null

function Invoke-Inetd([string[]]$Arguments) {
    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = $exe
    $start.UseShellExecute = $false
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    if ($start.PSObject.Properties.Name -contains "ArgumentList") {
        foreach ($argument in $Arguments) { $start.ArgumentList.Add($argument) }
    } else {
        $start.Arguments = (($Arguments | ForEach-Object { '"' + $_.Replace('"', '\"') + '"' }) -join " ")
    }
    $process = [Diagnostics.Process]::Start($start)
    $stdout = $process.StandardOutput.ReadToEnd()
    $stderr = $process.StandardError.ReadToEnd()
    $process.WaitForExit()
    return [pscustomobject]@{ ExitCode = $process.ExitCode; Output = $stdout; Error = $stderr }
}

try {
    $valid = Join-Path $temp "valid.conf"
    @'
echo stream tcp nowait - internal # trailing comment
example stream tcp nowait - "C:\Program Files\service#name.exe" "arg with spaces"
'@ | Set-Content -LiteralPath $valid -Encoding ascii
    $checked = Invoke-Inetd @("--check-config", "--config", $valid)
    if ($checked.ExitCode -ne 0 -or $checked.Output -notmatch "2 services") {
        throw "quoted config fields or comments were not parsed: $($checked.Error)"
    }
    $positional = Invoke-Inetd @("--check-config", $valid)
    if ($positional.ExitCode -ne 0) { throw "positional config path was not accepted" }

    $malformed = Join-Path $temp "malformed.conf"
    'echo stream tcp nowait - "internal' | Set-Content -LiteralPath $malformed -Encoding ascii
    if ((Invoke-Inetd @("--check-config", "-c", $malformed)).ExitCode -ne 1) {
        throw "unterminated quoted field should fail config validation"
    }

    $unsupportedUdp = Join-Path $temp "udp.conf"
    'custom dgram udp wait - C:\Windows\System32\cmd.exe' |
        Set-Content -LiteralPath $unsupportedUdp -Encoding ascii
    if ((Invoke-Inetd @("--check-config", "-c", $unsupportedUdp)).ExitCode -ne 1) {
        throw "external UDP service should be rejected explicitly"
    }

    $invalidOption = Invoke-Inetd @("--unknown")
    if ($invalidOption.ExitCode -ne 2) { throw "unknown option should return status 2" }

    $listener = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 0)
    $listener.Start()
    $port = $listener.LocalEndpoint.Port
    $listener.Stop()
    $echoConfig = Join-Path $temp "echo.conf"
    "$port stream tcp nowait - internal echo" | Set-Content -LiteralPath $echoConfig -Encoding ascii
    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = $exe
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $start.Arguments = "-c `"$echoConfig`""
    $server = [Diagnostics.Process]::Start($start)
    try {
        $client = $null
        for ($attempt = 0; $attempt -lt 50 -and $null -eq $client; $attempt++) {
            if ($server.HasExited) { throw "inetd exited before accepting a connection" }
            try {
                $client = [Net.Sockets.TcpClient]::new()
                $client.Connect([Net.IPAddress]::Loopback, $port)
            } catch {
                if ($client) { $client.Dispose(); $client = $null }
                Start-Sleep -Milliseconds 100
            }
        }
        if ($null -eq $client) { throw "inetd did not bind the test TCP port" }
        $stream = $client.GetStream()
        $stream.ReadTimeout = 3000
        $payload = [Text.Encoding]::ASCII.GetBytes("ping")
        $stream.Write($payload, 0, $payload.Length)
        $client.Client.Shutdown([Net.Sockets.SocketShutdown]::Send)
        $response = New-Object byte[] 16
        $received = 0
        while ($received -lt $payload.Length) {
            $amount = $stream.Read($response, $received, $response.Length - $received)
            if ($amount -eq 0) { break }
            $received += $amount
        }
        if ($received -ne $payload.Length -or [Text.Encoding]::ASCII.GetString($response, 0, $received) -ne "ping") {
            throw "built-in TCP echo returned an unexpected response"
        }
        $client.Dispose()
    } finally {
        if ($server -and -not $server.HasExited) {
            $server.Kill()
            $server.WaitForExit()
        }
    }

    Write-Host "inetd tests passed"
} finally {
    Remove-Item -LiteralPath $temp -Recurse -Force -ErrorAction SilentlyContinue
}
