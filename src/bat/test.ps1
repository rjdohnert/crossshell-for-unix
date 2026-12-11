param(
    [string]$Executable = (Join-Path $PSScriptRoot "bat.exe")
)

$ErrorActionPreference = "Stop"
$fixture = Join-Path ([IO.Path]::GetTempPath()) "bat-tests-$([Guid]::NewGuid().ToString('N'))"
New-Item -ItemType Directory -Path $fixture | Out-Null
$failures = [Collections.Generic.List[string]]::new()

function Invoke-Bat([string[]]$arguments) {
    $output = & $Executable @arguments 2>&1
    return [pscustomobject]@{
        Output = ($output | Out-String)
        Code = $LASTEXITCODE
    }
}

function Assert-Contains([string]$name, $result, [string]$text) {
    if ($result.Output -notmatch [regex]::Escape($text)) {
        $failures.Add("$name did not contain '$text'")
    }
}

function Assert-Code([string]$name, $result, [int]$expected) {
    if ($result.Code -ne $expected) {
        $failures.Add("$name returned $($result.Code), expected $expected")
    }
}

try {
    $source = Join-Path $fixture "sample.c"
    $longIdentifier = "identifier_" + ("x" * 300)
    Set-Content -LiteralPath $source -Encoding Ascii -Value @(
        "#include <stdio.h>"
        "int $longIdentifier = 42;"
        "/* block"
        "comment */"
        "int main() { return $longIdentifier; }"
    )

    $plain = Invoke-Bat @("-p", $source)
    Assert-Code "plain" $plain 0
    Assert-Contains "long identifier" $plain $longIdentifier

    $numbered = Invoke-Bat @("-n", "-r", "2:3", $source)
    Assert-Code "range" $numbered 0
    Assert-Contains "range line two" $numbered "int $longIdentifier"
    Assert-Contains "range line three" $numbered "/* block"
    if ($numbered.Output -match "#include") {
        $failures.Add("range printed line one")
    }

    $showAll = Invoke-Bat @("-A", "-p", $source)
    Assert-Code "show-all" $showAll 0
    Assert-Contains "show-all EOL" $showAll "↵"

    foreach ($style in @("full", "plain", "numbers", "header", "grid")) {
        Assert-Code "style $style" (Invoke-Bat @("--style", $style, $source)) 0
    }

    foreach ($language in @(
        "c", "cpp", "python", "javascript", "json", "html", "xml",
        "batch", "powershell", "shell", "rust", "go", "java",
        "sql", "css", "text"
    )) {
        Assert-Code "language $language" (
            Invoke-Bat @("-p", "-l", $language, $source)
        ) 0
    }

    foreach ($arguments in @(
        @("-r", "invalid"),
        @("--tabs", "-1"),
        @("--tabs", "65"),
        @("-l", "unknown"),
        @("--style", "unknown")
    )) {
        $result = Invoke-Bat ($arguments + $source)
        if ($result.Code -eq 0) {
            $failures.Add("invalid arguments succeeded: $($arguments -join ' ')")
        }
    }

    $binary = Join-Path $fixture "binary.dat"
    [IO.File]::WriteAllBytes($binary, [byte[]](65, 0, 66))
    $binaryRejected = Invoke-Bat @($binary)
    if ($binaryRejected.Code -eq 0) {
        $failures.Add("binary input returned success without --force")
    }
    Assert-Code "binary force" (Invoke-Bat @("-f", "-p", $binary)) 0

    $missing = Invoke-Bat @((Join-Path $fixture "missing.txt"))
    if ($missing.Code -eq 0) {
        $failures.Add("missing file returned success")
    }

    $pipe = (
        "echo piped" |
        & $Executable -p
    )
    if ($LASTEXITCODE -ne 0 -or ($pipe | Out-String) -notmatch "piped") {
        $failures.Add("stdin pipeline failed")
    }

    $help = Invoke-Bat @($source, "--help")
    Assert-Code "help after operand" $help 0
    Assert-Contains "help text" $help "USAGE:"
} finally {
    Remove-Item -LiteralPath $fixture -Recurse -Force -ErrorAction SilentlyContinue
}

if ($failures.Count) {
    $failures | ForEach-Object { Write-Error $_ }
    exit 1
}

Write-Host "bat regression tests passed"
