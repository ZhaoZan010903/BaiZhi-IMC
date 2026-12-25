#requires -Version 7.0
# Full key-by-key replay in a temporary Session profile. No keyboard install.
[CmdletBinding()]
param(
    [string]$Prepared='build/agent-corpus',
    [string]$InputDirectory='build/generalization',
    [string]$Out='build/generalization-results',
    [string]$Dictionary='build/baizhi.lex',
    [string]$ToolBin='.tools/llvm-mingw-20261202-ucrt-x86_64/bin',
    [ValidateSet('dev','test')][string]$Split='dev',
    [switch]$ShortRun
)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
Push-Location -LiteralPath (Join-Path $PSScriptRoot '..')
try {
    $objects=@('build/x86_64-decode.o','build/x86_64-session.o')
    foreach ($file in $objects+@($Dictionary,'build/test-boundaries.exe')) {
        if (!(Test-Path -LiteralPath $file -PathType Leaf)) {throw "Run Build.ps1 -Test first. Missing $file"}
    }
    $argsForData=@('tests/generalization.js',$Prepared,$InputDirectory)
    if (Test-Path -LiteralPath (Join-Path $InputDirectory 'report.json')) { $argsForData+='--verify' }
    & node @argsForData
    if ($LASTEXITCODE) {throw 'Corpus selection or digest check failed'}
    New-Item -ItemType Directory -Force -Path $Out | Out-Null
    $cc=Join-Path $ToolBin 'clang++.exe'
    $options=@('-std=c++20','-O2','-DNOMINMAX','-DUNICODE','-D_UNICODE','-D_WIN32_WINNT=0x0A00',
        '-DWINVER=0x0A00','-Iengine','-Iinclude','-static','-municode','-Wl,--gc-sections')
    $app=Join-Path $Out 'replay.exe'
    & $cc @options @objects tests/longtext-bench.cpp -lpsapi -o $app
    if ($LASTEXITCODE) {throw 'Failed to build the sentence probe'}
    & ./build/test-boundaries.exe --cuts "$InputDirectory/$Split-cuts.tsv" > "$Out/$Split-cuts.log"
    if ($LASTEXITCODE) {throw 'Segmentation replay failed'}
    Get-Content -LiteralPath "$Out/$Split-cuts.log" -Tail 1
    $name=if ($ShortRun) {"$Split-keys"} else {$Split}
    $source=Join-Path $InputDirectory "$name.tsv"
    $log=Join-Path $Out "$name-real.tsv"
    & $app $Dictionary $source --verbose > $log
    if ($LASTEXITCODE) {throw 'End-to-end replay failed'}
    $rows=@(Get-Content -LiteralPath $source -Encoding utf8)
    $lines=@(Get-Content -LiteralPath $log -Encoding utf8)
    if (!$rows.Count -or $rows.Count%4 -or $lines.Count -ne $rows.Count+4) {throw 'Incomplete result'}
    for ($i=0;$i -lt $rows.Count;++$i) {
        $item=$rows[$i].Split([char]9)
        $result=$lines[$i].Split([char]9)
        if ($item[0] -cne $result[0] -or $item[2] -cne $result[1] -or $item[3] -cne $result[2]) {
            throw "Label mismatch on line $($i+1)"
        }
    }
    $lines[-4..-1]
    Get-FileHash -LiteralPath $source,$Dictionary,$log | Format-Table Path,Hash -AutoSize
} finally {
    Pop-Location
}
