[CmdletBinding()]
param(
    [ValidateSet('auto','clang','cl')][string]$Compiler='auto',
    [switch]$Clean,
    [switch]$NoInstall
)
$ErrorActionPreference='Stop'
$ToolName='yum'
Push-Location $PSScriptRoot
try {
    if($Clean){Remove-Item *.obj,*.o,"$ToolName.exe",*.pdb,*.ilk -Force -ErrorAction SilentlyContinue;return}
    $SourceFiles=@(Get-Content 'build_sources.txt' | Where-Object { $_.Trim() -ne '' })
    $MissingSources=@($SourceFiles | Where-Object { -not (Test-Path -LiteralPath $_ -PathType Leaf) })
    if($MissingSources.Count -gt 0){throw "Missing source module(s): $($MissingSources -join ', ')"}
    $UnlistedSources=@(Get-ChildItem -File -Filter '*.c' | Where-Object { $_.Name -notin $SourceFiles })
    if($UnlistedSources.Count -gt 0){throw "Source module(s) missing from build_sources.txt: $(($UnlistedSources.Name) -join ', ')"}
    if($Compiler -eq 'auto'){
        if(Get-Command clang -ErrorAction SilentlyContinue){$Compiler='clang'}
        elseif(Get-Command cl.exe -ErrorAction SilentlyContinue){$Compiler='cl'}
        else{throw 'A Windows C compiler is required: clang or cl.exe.'}
    }
    if($Compiler -eq 'clang'){
        & clang -std=c17 -O2 -Wall -Wextra @SourceFiles -o "$ToolName.exe"
    }else{
        & cl.exe /nologo /std:c17 /TC /O2 /W4 "/Fe:$ToolName.exe" @SourceFiles
    }
    if($LASTEXITCODE -ne 0){throw "Build failed for $ToolName (exit $LASTEXITCODE)."}
    if(-not $NoInstall){
        $BinDir=Join-Path $PSScriptRoot '../../bin'
        New-Item -ItemType Directory $BinDir -Force|Out-Null
        Copy-Item "$ToolName.exe" $BinDir -Force
    }
}finally{Pop-Location}