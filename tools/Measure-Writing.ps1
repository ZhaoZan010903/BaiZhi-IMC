#requires -Version 7.0
# Build probes against the current system build. This script neither registers
# a keyboard nor opens an existing user profile. Raw evaluations stay in build/.
[CmdletBinding()]
param(
    [string]$Prepared='build/agent-corpus',
    [string]$ToolBin='.tools/llvm-mingw-20261202-ucrt-x86_64/bin',
    [switch]$WithCorpus
)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
function Invoke-BaiZhiMeasure([string]$App,[string[]]$Parameters,[string]$Log) {
    & $App @Parameters > $Log
    if($LASTEXITCODE){throw "Failed running $App, see $Log"}
    Get-Content -LiteralPath $Log -Encoding utf8 | Where-Object {$_ -match ' n=\d+ |^test dialogs=|^natural |^memory |^window='}
}
Push-Location -LiteralPath (Join-Path $PSScriptRoot '..')
try {
    $output='build/writing-eval'
    $quality='build/test-quality.exe'
    $lex='build/baizhi.lex'
    $decode='build/x86_64-decode.o'
    $session='build/x86_64-session.o'
    foreach($inputFile in $lex,$quality,$decode,$session) {
        if(!(Test-Path -LiteralPath $inputFile)){throw 'Run .\Build.ps1 -Test first.'}
    }
    New-Item -ItemType Directory -Force -Path $output | Out-Null
    $cc=Join-Path $ToolBin 'clang++.exe'
    $options=@('-std=c++20','-O2','-static','-Wall','-Wextra','-DNOMINMAX','-Iengine','-Iinclude')
    & $cc @options -municode '-Wl,--gc-sections' $decode $session tests/longtext-bench.cpp -o "$output/longtext.exe" -lpsapi
    if($LASTEXITCODE){throw 'Could not build long-text probe'}
    & node tests/corpus.js --mixed
    if($LASTEXITCODE){throw 'Cannot generate spelling variants'}
    foreach($file in 'quality','validation','segments','spelling-variants','independent','senses') {
        $base=if($file -in 'spelling-variants','independent'){'build'}elseif($file -eq 'senses'){'tests/examples'}else{'tests'}
        $mode=if($file -eq 'senses'){'--verbose'}else{'--verify'}
        Write-Output $file
        Invoke-BaiZhiMeasure $quality @($lex,"$base/$file.tsv",$mode) "$output/$file.log"
    }
    foreach($name in 'longtext','typing') {
        Write-Output $name
        Invoke-BaiZhiMeasure "$output/longtext.exe" @($lex,"tests/$name.tsv") "$output/$name.log"
    }
    if(!$WithCorpus){return}
    & node tests/heldout.js $Prepared $output
    if($LASTEXITCODE){throw 'Could not derive reading samples'}
    Invoke-BaiZhiMeasure "$output/longtext.exe" @($lex,"$output/test.tsv") "$output/test.log"
    if(Test-Path -LiteralPath "$Prepared/extension/heldout.txt") {
        & node tests/heldout.js $Prepared "$output/extension" --extension
        if($LASTEXITCODE){throw 'Could not derive the additional spelling tests'}
        Invoke-BaiZhiMeasure "$output/longtext.exe" @($lex,"$output/extension/test.tsv") "$output/extension/test.log"
    }
    & node tests/semantic-corpus.js $Prepared $output
    if($LASTEXITCODE){throw 'Could not derive homophone probes'}
    & $cc @options -municode '-Wl,--gc-sections' $decode $session tests/context-bench.cpp -o "$output/context.exe" -lpsapi
    if($LASTEXITCODE){throw 'Could not build context probe'}
    $inputs=@('tests/examples/senses.tsv',"$output/senses-heldout-full.tsv","$output/senses-meetings-heldout-full.tsv")
    Invoke-BaiZhiMeasure "$output/context.exe" (@($lex,'--rounds','4','--ranks')+$inputs) "$output/context.log"
    Invoke-BaiZhiMeasure "$output/context.exe" (@($lex,'--rounds','1','--split-comma','--ranks')+$inputs) "$output/context-commas.log"
    & $cc @options tools/forecast-eval.cpp -o "$output/forecast-eval.exe"
    if($LASTEXITCODE){throw 'Could not build turn probe'}
    foreach($dataset in 'heldout','meetings-heldout') {
        $stem="$output/initials-$dataset"
        Invoke-BaiZhiMeasure "$output/forecast-eval.exe" @('data/writing/forecast.bzf',
            "$Prepared/dialogs/$dataset.tsv",'test','260',"$stem-full.tsv") "$stem-retrieval.log"
        $rows=Get-Content -LiteralPath "$stem-full.tsv" -Encoding utf8
        foreach($size in 'empty','last') {
            $rows | ForEach-Object {
                $p=$_.Split("`t")
                $p[1]=if($size -eq 'empty'){''}else{($p[1] -split '\.\|')[-1]}
                $p -join "`t"
            } | Set-Content -LiteralPath "$stem-$size.tsv" -Encoding utf8NoBOM
        }
        foreach($group in 'initials','senses'){
            $windows=@('empty','last','full')
            if($group -eq 'senses') {
                $windows+=@('draft','document')
                if($dataset -eq 'heldout'){$windows+='alternating'}
            }
            foreach($size in $windows) {
                $name="$group-$dataset-$size"
                Write-Output $name
                Invoke-BaiZhiMeasure $quality @($lex,"$output/$name.tsv",'--verbose') "$output/$name.log"
            }
        }
    }
} finally {Pop-Location}
