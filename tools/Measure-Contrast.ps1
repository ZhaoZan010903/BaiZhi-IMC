#requires -Version 7.0
# Test two real contexts for every key sequence. These are stress tests:
# choosing two different correct answers per spelling is intentionally hard.
[CmdletBinding()]
param(
    [string]$Prepared='build/agent-corpus',
    [string]$Dictionary='build/baizhi.lex',
    [string]$Quality='build/test-quality.exe',
    [string]$OutputDirectory='build/word-contrast',
    [ValidateSet('dev','test')][string]$Split='test',
    [switch]$Ordinary,
    [switch]$SeparateHistory
)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
Push-Location -LiteralPath (Join-Path $PSScriptRoot '..')
try {
    foreach($path in $Dictionary,$Quality) {
        if(!(Test-Path -LiteralPath $path -PathType Leaf)) {throw "Build the dictionary and tests first, missing $path"}
    }
    $arguments=@($Prepared,$OutputDirectory,$Split)
    if($Ordinary){$arguments+='--ordinary'}
    & node tests/word-contrast.js @arguments
    if($LASTEXITCODE){throw 'Cannot select context pairs'}
    $sets=if($Ordinary){'full','letters','one'}else{'full','letters','phrase'}
    $stem=if($Ordinary){"$Split-ordinary"}else{$Split}
    $modes=if($SeparateHistory){'empty','draft','prior','cue'}else{'empty','cue'}
    $report=@()
    foreach($set in $sets) {
        $labels=$null
        $baseline=$null
        foreach($mode in $modes) {
            $inputFile=Join-Path $OutputDirectory "$stem-$set-$mode.tsv"
            $log=Join-Path $OutputDirectory "$stem-$set-$mode.log"
            & $Quality $Dictionary $inputFile --replay > $log
            if($LASTEXITCODE){throw "Replay error in $log"}
            $summary=Get-Content -LiteralPath $log -Tail 1 -Encoding utf8
            if($summary -notmatch ' partial=(\d+)$'){throw 'Rebuild tests/quality.cpp to check actual selections'}
            $partial=[int]$Matches[1]
            $rows=@(Get-Content -LiteralPath $log -Encoding utf8|Where-Object {$_.StartsWith("$set`t")})
            $n=$rows.Count
            if(!$n -or (!$Ordinary -and ($n%2)) -or $n -ne @(Get-Content -LiteralPath $inputFile).Count){throw 'Incomplete pairs'}
            $tag=@()
            $ranks=@()
            $top1=$top3=$top5=$both=$won=$lost=0
            for($i=0;$i -lt $n;$i++) {
                $fields=$rows[$i].Split([char]9)
                $tag+="$($fields[1])`t$($fields[2])"
                $pos=[int]$fields[3]
                $ranks+=$pos
                if($pos -eq 1){$top1++}
                if($pos -in 1..3){$top3++}
                if($pos -in 1..5){$top5++}
                if(!$Ordinary -and ($i%2)) {
                    $prev=$rows[$i-1].Split([char]9)
                    if($prev[1] -cne $fields[1] -or $prev[2] -ceq $fields[2]){throw 'Non-matching pair'}
                    if($ranks[$i-1] -eq 1 -and $pos -eq 1){$both++}
                }
                if($null -ne $baseline) {
                    if($labels[$i] -cne $tag[$i]){throw 'Label changed between conditions'}
                    if($baseline[$i] -ne 1 -and $pos -eq 1){$won++}
                    if($baseline[$i] -eq 1 -and $pos -ne 1){$lost++}
                }
            }
            if($mode -eq 'empty') {
                if($both){throw 'Different predictions for identical empty-context input'}
                $labels=$tag
                $baseline=$ranks
            }
            $report+=[pscustomobject][ordered]@{
                Set=$set;Mode=$mode;N=$n;Top1=$top1;Top3=$top3;Top5=$top5
                Both=$(if(!$Ordinary){$both});Gained=$won;Lost=$lost;Partial=$partial
                SHA256=(Get-FileHash $inputFile).Hash
            }
        }
    }
    $report|Export-Csv -Delimiter ([char]9) -Encoding utf8NoBOM -LiteralPath "$OutputDirectory/$stem-metrics.tsv"
    $report|Format-Table Set,Mode,N,Top1,Top3,Top5,Both,Gained,Lost,Partial
} finally {
    Pop-Location
}
