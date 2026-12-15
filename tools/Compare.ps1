#requires -Version 7.0
# After Build.ps1 -Test. Rebuild the tagged baseline, adapt its namespace only
# and run the same Session inputs without touching a live keyboard or profile.
[CmdletBinding()]
param([ValidateRange(1,51)][int]$Runs=9,[string]$ToolBin)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
function Invoke-Checked([string]$Program,[string[]]$Parameters) {
    & $Program @Parameters
    if ($LASTEXITCODE) {throw "$Program exited with $LASTEXITCODE"}
}
function Measure-Input([string]$Version,[string]$Engine,[string]$Dictionary,[string]$Neural,[int]$Round) {
    foreach ($test in 'typing','context') {
        $lines=if ($test -eq 'typing') {Invoke-Checked $Engine @($Dictionary,'--bench')}
               else {Invoke-Checked $Neural @($Dictionary)}
        $sample=@($lines | Select-String 'warm .*?us p50=([\d.]+) p95=([\d.]+) p99=([\d.]+)')
        if ($sample.Count -ne 1) {throw "Missing $test timing"}
        $v=$sample[0].Matches[0].Groups
        [pscustomobject]@{Version=$Version;Test=$test;Round=$Round;p50=[double]$v[1].Value;
            p95=[double]$v[2].Value;p99=[double]$v[3].Value}
    }
}
function Get-Median([double[]]$Values) {
    $sorted=@($Values | Sort-Object)
    $i=$sorted.Count -shr 1
    if ($sorted.Count % 2) {return $sorted[$i]}
    return ($sorted[$i-1]+$sorted[$i])/2
}
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    $version=& ./tools/Version.ps1
    $repo=$PWD.Path
    foreach ($file in 'build/engine.exe','build/test-intelligence.exe','build/test-quality.exe',
            'release/baizhi.lex','build/x86_64-decode.o','build/x86_64-session.o',
            'build/i686-decode.o','build/i686-session.o') {
        if (!(Test-Path -LiteralPath $file)) {throw 'Run .\Build.ps1 -Test first.'}
    }
    if (!$ToolBin) {$ToolBin=(Resolve-Path .tools/llvm-mingw-20261202-ucrt-x86_64/bin).Path}
    $compiler=Join-Path $ToolBin 'clang++.exe'
    $revision=Invoke-Checked git @('rev-parse','v0.8.3^{commit}')
    if ($revision -ne 'fe5baf273c32df4cba995ace6f130d596000dd24') {throw 'Expected the published v0.8.3 tag.'}
    $id=[guid]::NewGuid().ToString('N')
    $output=(New-Item -ItemType Directory -Path "build/compare-$id").FullName
    $baseline=(New-Item -ItemType Directory -Path "$output/baseline").FullName
    $profile=(New-Item -ItemType Directory -Path "$output/baizhi-compat-$id").FullName
    $source=@('engine','include','tools','tests/engine.cpp','tests/intelligence.cpp',
              'data/lexicon.tsv','data/trends.tsv','data/conversation.tsv','data/dialogues.tsv')
    Invoke-Checked git (@('archive','--format=tar',"--output=$output/source.tar",$revision,'--')+$source)
    Invoke-Checked tar @('-xf',"$output/source.tar",'-C',$baseline)
    $flags=@('-std=c++20','-O2','-ffunction-sections','-fdata-sections','-DNOMINMAX',
        '-DUNICODE','-D_UNICODE','-D_WIN32_WINNT=0x0A00','-DWINVER=0x0A00','-Iengine','-Iinclude')
    $link=@('-static','-s','-Wl,--gc-sections','-Wl,--no-insert-timestamp')
    $objects=@('build/x86_64-decode.o','build/x86_64-session.o')
    Push-Location -LiteralPath $baseline
    try {
        New-Item -ItemType Directory -Path 'build','include/baizhi' | Out-Null
        & ./tools/Train.ps1 -ToolBin $ToolBin
        foreach ($tool in 'compile','trends') {
            Invoke-Checked $compiler ($flags+$link+@("tools/$tool.cpp",'-o',"build/$tool.exe"))
        }
        Invoke-Checked ./build/compile.exe @('data/lexicon.tsv','engine/predictions.tsv','build/base.lex')
        Invoke-Checked ./build/trends.exe @('data/trends.tsv','build/base.lex','build/trends.inc')
        "#include <qing/session.hpp>`nnamespace baizhi=qing;" | Set-Content -LiteralPath include/baizhi/session.hpp -Encoding ascii
        foreach ($unit in 'decode','session') {
            Invoke-Checked $compiler ($flags+@('-c',"engine/$unit.cpp",'-o',"build/x86_64-$unit.o"))
        }
        foreach ($suite in 'quality','engine','intelligence','compatibility') {
            $test=if ($suite -in 'quality','compatibility') {"$repo/tests/$suite.cpp"} else {"tests/$suite.cpp"}
            Invoke-Checked $compiler ($flags+$link+$objects+@('-municode',$test,'-lpsapi','-o',"build/$suite.exe"))
        }
    } finally {Pop-Location}
    Invoke-Checked $compiler ($flags+$link+$objects+@('-municode','tests/compatibility.cpp','-o',"$output/compatibility.exe"))
    $old="$baseline/build"
    $new=(Resolve-Path build).Path
    $dict=(Resolve-Path release/baizhi.lex).Path
    Invoke-Checked "$old/compatibility.exe" @("$old/base.lex",$profile,'--seed')
    $original=@(Get-ChildItem -LiteralPath $profile -File -Recurse | Get-FileHash)
    Invoke-Checked "$output/compatibility.exe" @($dict,$profile,'--verify')
    foreach ($entry in $original) {
        if ((Get-FileHash -LiteralPath $entry.Path).Hash -ne $entry.Hash) {throw 'Original profile changed during migration.'}
    }
    Write-Output "PASS $($original.Count) original profile files unchanged"
    # Run identical seeded inputs against both release architectures. The
    # digest covers all pages after each key, including confirmed choices.
    $first=$null
    foreach ($arch in 'x86_64','i686') {
        $cc=Join-Path $ToolBin "$arch-w64-mingw32-clang++.exe"
        $probe="$output/replay-$arch.exe"
        Invoke-Checked $cc ($flags+$link+@("build/$arch-decode.o","build/$arch-session.o",
            '-municode','tests/replay.cpp','-o',$probe))
        $rows=@(Invoke-Checked $probe @($dict))
        if (!$rows.Count -or ($first -and ($first -ne ($rows -join '/')))) {throw "Replay mismatch on $arch"}
        $first=$rows -join '/'
        Write-Output ("{0} replay (samples / keys / candidates / digests) {1}" -f $arch,$rows[-1])
        $unfiltered=@(Invoke-Checked $probe @($dict,'--without-filter'))
        if ($first -ne ($unfiltered -join '/')) {throw "Spelling filter changed replay on $arch"}
        Write-Output "PASS $arch identical replay without the spelling filter"
    }
    Invoke-Checked node @('tests/corpus.js','--split')
    foreach ($set in 'tests/quality','tests/validation','tests/segments','build/segment-validation') {
        Write-Output "$set.tsv (0.8.3 then $version)"
        Invoke-Checked "$old/quality.exe" @("$old/base.lex","$set.tsv")
        Invoke-Checked "$new/test-quality.exe" @($dict,"$set.tsv")
    }
    $samples=foreach ($i in 1..$Runs) {
        $order=if ($i % 2) {0,1} else {1,0}
        foreach ($index in $order) {
            if (!$index) {Measure-Input '0.8.3' "$old/engine.exe" "$old/base.lex" "$old/intelligence.exe" $i}
            else {Measure-Input $version "$new/engine.exe" $dict "$new/test-intelligence.exe" $i}
        }
    }
    $samples | Export-Csv -LiteralPath "$output/timings.csv" -Encoding utf8
    Write-Output "$Runs alternating runs. Median of each per-run percentile (microseconds)"
    $samples | Group-Object Version,Test | ForEach-Object {
        [pscustomobject]@{Version=$_.Group[0].Version;Test=$_.Group[0].Test;
            p50=Get-Median $_.Group.p50;p95=Get-Median $_.Group.p95;p99=Get-Median $_.Group.p99}
    } | Format-Table -AutoSize
    Write-Output "Raw timing samples and disposable test profiles in $output"
} finally {Pop-Location}
