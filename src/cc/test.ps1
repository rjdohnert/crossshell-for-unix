param(
    [string]$Executable = (Join-Path $PSScriptRoot "cc.exe")
)

$ErrorActionPreference = "Stop"
$fixture = Join-Path ([IO.Path]::GetTempPath()) "cc-tests-$([Guid]::NewGuid().ToString('N'))"
New-Item -ItemType Directory -Path $fixture | Out-Null
$failures = [Collections.Generic.List[string]]::new()

function Fail([string]$message) {
    $failures.Add($message)
}

try {
    $probeSource = Join-Path $fixture "probe.c"
    $probeExe = Join-Path $fixture "clang.exe"
    $probeOutput = Join-Path $fixture "arguments.txt"
    @'
    #define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#pragma comment(lib, "shell32.lib")

int main(void) {
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    const char *status = getenv("CC_PROBE_STATUS");
    FILE *file = NULL;
    if (!argv) return 90;
    fopen_s(&file, "arguments.txt", "w, ccs=UTF-8");
    if (file) {
        if (argc == 2 && argv[1][0] == L'@') {
            FILE *response = NULL;
            _wfopen_s(&response, argv[1] + 1, L"r, ccs=UTF-8");
            if (response) {
                wchar_t line[4096];
                while (fgetws(line, 4096, response)) {
                    size_t length = wcslen(line);
                    while (length > 0 &&
                           (line[length - 1] == L'\r' ||
                            line[length - 1] == L'\n')) {
                        line[--length] = L'\0';
                    }
                    if (length >= 2 && line[0] == L'"' &&
                        line[length - 1] == L'"') {
                        line[length - 1] = L'\0';
                        wchar_t decoded[8192];
                        size_t output = 0;
                        for (wchar_t *p = line + 1; *p; p++) {
                            if (*p == L'\\' && p[1] == L'\\') {
                                decoded[output++] = L'\\';
                                p++;
                            } else if (*p == L'\\' && p[1] == L'"') {
                                decoded[output++] = L'"';
                                p++;
                            } else {
                                decoded[output++] = *p;
                            }
                        }
                        decoded[output] = L'\0';
                        fwprintf(file, L"%s\n", decoded);
                    }
                }
                fclose(response);
            }
        } else {
            for (int i = 1; i < argc; i++) {
                fwprintf(file, L"%s\n", argv[i]);
            }
        }
        fclose(file);
    }
    LocalFree(argv);
    return status ? atoi(status) : 0;
}
'@ | Set-Content -LiteralPath $probeSource -Encoding Ascii

    $compiler = 'C:\Program Files\LLVM\bin\clang.exe'
    & $compiler $probeSource -o $probeExe -lshell32
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to build probe compiler"
    }

    Push-Location $fixture
    try {
        $normalArgs = @(
            "plain"
            "space value"
            'embedded"quote'
            'C:\trailing\'
            'C:\quote"slash\'
            ""
        )
        $env:CC_PROBE_STATUS = "0"
        & $Executable "--cc-use-path=$probeExe" @normalArgs
        if ($LASTEXITCODE -ne 0) {
            Fail("normal quoting returned nonzero")
        }
        $actual = Get-Content -LiteralPath $probeOutput -Encoding UTF8
        if (($actual -join "`n") -cne ($normalArgs -join "`n")) {
            Fail("normal argument quoting changed values")
        }

        $env:CC_PROBE_STATUS = "23"
        & $Executable "--cc-use-path=$probeExe" "status-check"
        if ($LASTEXITCODE -ne 23) {
            Fail("compiler exit status was not preserved")
        }

        $missing = Join-Path $fixture "missing-compiler.exe"
        & $Executable "--cc-use-path=$missing" "--cc-show-path" *> $null
        if ($LASTEXITCODE -eq 0) {
            Fail("missing explicit compiler was accepted by --cc-show-path")
        }

        $dryRun = (& $Executable "--cc-use-path=$probeExe" --cc-dry-run @normalArgs 2>&1 | Out-String)
        if ($dryRun -notmatch [regex]::Escape($probeExe)) {
            Fail("dry run did not include compiler path")
        }

        $longArgs = for ($i = 0; $i -lt 120; $i++) {
            "-DVALUE_$i=" + ("x" * 100)
        }
        $longArgs[-1] = 'C:\response"quoted\'
        $env:CC_PROBE_STATUS = "0"
        & $Executable "--cc-use-path=$probeExe" @longArgs
        if ($LASTEXITCODE -ne 0) {
            Fail("response-file invocation failed")
        }
        $receivedLong = Get-Content -LiteralPath $probeOutput -Encoding UTF8
        if ($receivedLong.Count -ne $longArgs.Count) {
            Fail("response file changed argument count")
        }
        for ($i = 0; $i -lt $longArgs.Count; $i++) {
            if ($receivedLong[$i] -cne $longArgs[$i]) {
                Fail("response file changed argument $i")
                break
            }
        }

        $rspFiles = Get-ChildItem -Path ([IO.Path]::GetTempPath()) `
            -Filter "cc*.tmp" -ErrorAction SilentlyContinue
        if ($rspFiles) {
            Fail("response files were not cleaned up")
        }
    } finally {
        Pop-Location
        Remove-Item Env:CC_PROBE_STATUS -ErrorAction SilentlyContinue
    }

} finally {
    Remove-Item -LiteralPath $fixture -Recurse -Force -ErrorAction SilentlyContinue
}

if ($failures.Count) {
    $failures | ForEach-Object { Write-Error $_ }
    exit 1
}

Write-Host "cc regression tests passed"
