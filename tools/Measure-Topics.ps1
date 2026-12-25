#requires -Version 7.0
# Compare two pairs of context tables with a single decoder and fixed keys.
# Keep all test copies, replay data and temporary profiles under build/.
[CmdletBinding(DefaultParameterSetName='Topics')]
param(
    [string]$Prepared='build/agent-corpus',
    [string]$OriginalDirectory='build/writing-legacy-topics',
    [string]$UpdatedDirectory='data/writing',
    [string]$Dictionary='build/baizhi.lex',
    [string]$ToolBin='.tools/llvm-mingw-20261202-ucrt-x86_64/bin',
    [Parameter(ParameterSetName='Topics')][switch]$WithHomophones,
    [Parameter(ParameterSetName='Instruct')][switch]$InstructAblation
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
function Invoke-BaiZhiTopicProbe([string]$Program,[string[]]$Arguments,[string]$Log) {
    & $Program @Arguments > $Log
    if($LASTEXITCODE){throw "$Program failed, see $Log"}
}
function Measure-BaiZhiTopicKeys([string]$Name,[string]$Labels,[string]$Folder) {
    $pairs=@{}
    foreach($arm in 'control','updated') {
        $log="$Folder/$Name-$arm.log"
        $options=@("$Folder/$arm.lex",$Labels)
        if($InstructAblation){$options+='--replay'}
        Invoke-BaiZhiTopicProbe "$Folder/rank.exe" $options $log
        $total=0
        $pairs[$arm]=[System.Collections.Generic.List[bool]]::new()
        foreach($line in Get-Content -LiteralPath $log -Encoding utf8) {
            if($InstructAblation -and $line -match '^[^\t]+\t[^\t]+\t[^\t]+\t(\d+)(?:\t|$)') {
                $pairs[$arm].Add($Matches[1] -eq '1')
            }
            if($line -match '^(\S+) n=(\d+) top1=(\d+) top3=(\d+) top5=(\d+)(?: partial=\d+)?$'){
                $total+=[int]$Matches[2]
                "$Name`t$arm`t$($Matches[1])`t$($Matches[2])`t$($Matches[3])`t$($Matches[4])`t$($Matches[5])" |
                    Add-Content -LiteralPath "$Folder/ranks.tsv" -Encoding utf8NoBOM
                "$Name $arm $line"
            }
        }
        if(!$total -or $total -ne @(Get-Content -LiteralPath $Labels -Encoding utf8).Count){
            throw "Unexpected number of evaluated targets in $log"
        }
        if($InstructAblation -and $pairs[$arm].Count -ne $total){throw "Missing ranks in $log"}
    }
    if($InstructAblation) {
        $gain=0
        $loss=0
        for($i=0;$i -lt $pairs.control.Count;++$i){
            if($pairs.control[$i] -eq $pairs.updated[$i]){continue}
            if($pairs.updated[$i]){$gain++}else{$loss++}
        }
        "$Name changed first choices gain=$gain loss=$loss" |
            Tee-Object -FilePath "$Folder/changes.log" -Append
    }
}
$oldTemp=$env:TEMP
$oldTmp=$env:TMP
$copies=@()
Push-Location -LiteralPath (Join-Path $PSScriptRoot '..')
try {
    $sets=[ordered]@{
        'dialogs'=@("$Prepared/dialogs/heldout.tsv",260)
        'meetings'=@("$Prepared/dialogs/meetings-heldout.tsv",260)
        'chat'=@("$Prepared/chat/heldout.tsv",520)
        'commerce'=@("$Prepared/commerce/heldout.tsv",420)
    }
    $models=[ordered]@{control=$OriginalDirectory;updated=$UpdatedDirectory}
    $inputs=@($Dictionary)
    if($WithHomophones -or $InstructAblation){$inputs+='data/lexicon.tsv'}
    if($InstructAblation) {
        $sets.Clear()
        $inputs+=@("$Prepared/instruct/heldout.txt","$Prepared/chat/heldout.tsv")
    }
    foreach($folder in $models.Values){$inputs+=@("$folder/forecast.bzf","$folder/relations.bzd")}
    foreach($pair in $sets.Values){$inputs+=$pair[0]}
    foreach($file in $inputs){
        if(!(Test-Path -LiteralPath $file -PathType Leaf)){
            throw "Missing $file. Prepare the dictionary, held-out sets and original tables as described in data/corpora/updates.md."
        }
    }
    if($InstructAblation -and
       (Get-FileHash -LiteralPath "$OriginalDirectory/forecast.bzf").Hash -ne
       (Get-FileHash -LiteralPath "$UpdatedDirectory/forecast.bzf").Hash) {
        throw 'Use the same forecast.bzf in both directories for the GX distribution trial.'
    }
    $out='build/topic-eval-'+[guid]::NewGuid().ToString('N')
    $temp=New-Item -ItemType Directory -Path $out
    $env:TEMP=$temp.FullName
    $env:TMP=$temp.FullName
    "Topic comparison in $out"
    $inputs | ForEach-Object {"$((Get-FileHash -LiteralPath $_ -Algorithm SHA256).Hash)  $_"} |
        Set-Content -LiteralPath "$out/inputs.sha256" -Encoding utf8NoBOM
    "trial`tmodel`tgroup`tn`ttop1`ttop3`ttop5" | Set-Content -LiteralPath "$out/ranks.tsv" -Encoding utf8NoBOM
    $cc=Join-Path $ToolBin 'clang++.exe'
    $flags=@('-std=c++20','-O2','-ffunction-sections','-fdata-sections','-DNOMINMAX','-DUNICODE','-D_UNICODE',
             '-D_WIN32_WINNT=0x0A00','-DWINVER=0x0A00','-Wall','-Wextra','-Iengine','-Iinclude')
    $link=@('-static','-s','-Wl,--gc-sections','-Wl,--no-insert-timestamp')
    foreach($module in 'decode','session'){
        & $cc @flags -c "engine/$module.cpp" -o "$out/$module.o"
        if($LASTEXITCODE){throw "Cannot build $module"}
    }
    & $cc @flags -municode "$out/decode.o" "$out/session.o" tests/quality.cpp -o "$out/rank.exe" @link
    if($LASTEXITCODE){throw 'Cannot build Session probe'}
    & $cc @flags tests/topic-lexicon.cpp -o "$out/assemble.exe" @link
    if($LASTEXITCODE){throw 'Cannot build dictionary helper'}
    if(!$InstructAblation) {
        & $cc @flags -municode "$out/decode.o" tests/topic-drift.cpp -o "$out/replay.exe" @link
        if($LASTEXITCODE){throw 'Cannot build reply probe'}
        & $cc @flags tools/forecast-eval.cpp -o "$out/export.exe" @link
        if($LASTEXITCODE){throw 'Cannot build next-turn probe'}
    }
    Get-ChildItem -LiteralPath $out -Filter '*.exe' -File | Sort-Object Name |
        ForEach-Object {"$((Get-FileHash -LiteralPath $_.FullName).Hash)  $($_.Name)"} |
        Set-Content -LiteralPath "$out/programs.sha256" -Encoding utf8NoBOM

    foreach($arm in $models.Keys) {
        $dir=$models[$arm]
        $copy="$out/$arm.lex"
        & "$out/assemble.exe" $Dictionary $copy "$dir/forecast.bzf" "$dir/relations.bzd"
        if($LASTEXITCODE){throw "Cannot create $arm dictionary"}
        $copies+=$copy
    }
    foreach($name in $sets.Keys) {
        $path,$limit=$sets[$name]
        $labels="$out/initials-$name.tsv"
        # Once per source. Re-selecting targets with a second vocabulary
        # would make even the number of repeated labels model-dependent.
        Invoke-BaiZhiTopicProbe "$out/export.exe" @("$OriginalDirectory/forecast.bzf",$path,'test',"$limit",$labels) "$out/export-$name.log"
        # Also measure last-turn-only versus complete history on the new
        # graph. A zero label limit leaves the fixed control sample intact.
        Invoke-BaiZhiTopicProbe "$out/export.exe" @("$UpdatedDirectory/forecast.bzf",$path,'test','0',"$out/unused.tsv") "$out/history-$name.log"
        foreach($arm in $models.Keys) {
            $log="$out/replies-$name-$arm.log"
            Invoke-BaiZhiTopicProbe "$out/replay.exe" @("$out/$arm.lex",'test',$path) $log
            $totals=Get-Content -LiteralPath $log -Tail 1 -Encoding utf8
            if($totals -notmatch '^test n=[1-9]'){throw "No test turns for $name"}
            "$name $arm $totals"
        }
        Measure-BaiZhiTopicKeys "initials-$name" $labels $out
    }
    if($InstructAblation) {
        & node tests/topic-instruct.js $Prepared $out
        if($LASTEXITCODE){throw 'Cannot prepare GX and conversational homophone probes'}
        foreach($name in 'senses-gx-test-empty','senses-gx-test-draft','senses-chat-broad-draft') {
            Measure-BaiZhiTopicKeys $name "$out/$name.tsv" $out
        }
    }
    if($WithHomophones) {
        & node tests/semantic-corpus.js $Prepared $out --chat-test
        if($LASTEXITCODE){throw 'Cannot prepare homophone probes'}
        foreach($source in 'heldout','meetings-heldout','chat-test') {
            foreach($mode in 'full','draft','document') {
                $name="senses-$source-$mode"
                Measure-BaiZhiTopicKeys $name "$out/$name.tsv" $out
            }
        }
    }
    "Fixed labels, scores and manifests are in $out"
} finally {
    # Only remove the two new, disposable dictionary copies made above.
    foreach($copy in $copies){Remove-Item -LiteralPath $copy -ErrorAction Continue}
    $env:TEMP=$oldTemp
    $env:TMP=$oldTmp
    Pop-Location
}
