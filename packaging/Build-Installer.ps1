#requires -Version 5.1
[CmdletBinding()]
param([switch]$Test,[string]$ToolBin)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    if (!$ToolBin) { $ToolBin = Join-Path $PWD '.tools\llvm-mingw-20261202-ucrt-x86_64\bin' }
    $cc=Join-Path $ToolBin 'clang++.exe'
    $common=@('-std=c++20','-O2','-Wextra','-Wall','-static','-s','-municode','-DUNICODE','-D_UNICODE',
        '-DNOMINMAX','-D_WIN32_WINNT=0x0A00','-DWINVER=0x0A00','-ffunction-sections','-fdata-sections',
        '-Wl,--gc-sections','-Wl,--no-insert-timestamp')
    $exe='release\BaiZhi-IMC-0.7.0-Setup.exe'
    & $cc @common packaging/gui/pack.cpp -lcabinet -lbcrypt -o build/pack.exe
    if($LASTEXITCODE) { throw 'Packer build failed' }
    & .\build\pack.exe release build/baizhi.pack
    if($LASTEXITCODE) { throw 'Packing failed' }
    & (Join-Path $ToolBin 'windres.exe') --codepage=65001 -I. packaging/gui/setup.rc -o build/setup.res -O res
    if ($LASTEXITCODE) {throw 'Setup resources failed'}
    & $cc @common -mwindows packaging/gui/main.cpp build/setup.res -o $exe -lcabinet -lbcrypt -lgdiplus -lgdi32 -luser32 -lcomctl32 -ldwmapi -lshell32 -lole32 -luuid -ladvapi32
    if($LASTEXITCODE) {throw 'Installer build failed'}
    if($Test) {
        foreach($mode in '--check','--preview') {
            $result=Start-Process -FilePath $exe -ArgumentList $mode -WorkingDirectory (Resolve-Path 'build').Path -WindowStyle Hidden -PassThru -Wait
            if($result.ExitCode) {throw "Installer test $mode returned $($result.ExitCode)"}
            Write-Output "PASS installer $mode"
        }
    }
    $digest = Get-FileHash -LiteralPath $exe -Algorithm SHA256
    $digest.Hash + '  ' + (Split-Path -Leaf $exe) | Set-Content -LiteralPath 'release\SHA256SUMS.txt' -Encoding Ascii
    $digest | Format-List Path,Hash
} finally { Pop-Location }
