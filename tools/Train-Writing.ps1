#requires -Version 7.0
# Offline host retraining. Never called by the keyboard or by a normal build.
[CmdletBinding()]
param(
    [string]$Prepared='build/agent-corpus',
    [string]$OutputDirectory='build/writing',
    [string]$Profile,
    [ValidateRange(1,50)][int]$Epochs=7,
    [ValidateRange(1,50)][int]$ExpandedEpochs=9,
    [switch]$WithoutExtension,
    [string]$ToolBin='.tools/llvm-mingw-20261202-ucrt-x86_64/bin',
    [switch]$Verify,
    [switch]$LegacyTopics,
    [switch]$TopicsOnly
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
function Invoke-BaiZhiTrainingTool([string]$Program,[string[]]$Arguments) {
    & $Program @Arguments
    if($LASTEXITCODE){throw "$Program failed with exit code $LASTEXITCODE"}
}
Push-Location -LiteralPath (Join-Path $PSScriptRoot '..')
try {
    if(!$Profile) {
        $Profile=if(Test-Path -LiteralPath "$Prepared/sources.tsv"){"$Prepared/sources.tsv"}else{'data/writing/sources.tsv'}
    }
    if(!$PSBoundParameters.ContainsKey('OutputDirectory')) {
        if($LegacyTopics){$OutputDirectory+='-legacy'}
        if($TopicsOnly){$OutputDirectory+='-topics'}
    }
    $baseDialogs=@("$Prepared/dialogs/train.tsv","$Prepared/dialogs/meetings-train.tsv",'data/writing/scenes.tsv')
    $chat="$Prepared/chat/dialogs.tsv"
    $commerce="$Prepared/commerce/dialogs.tsv"
    $extra="$Prepared/extension/train.txt"
    $required=@($Profile,"$Prepared/raw/jieba-dict.txt",'data/writing/replies.tsv')+$baseDialogs
    if(!$LegacyTopics) {
        foreach($file in $chat,$commerce,"$Prepared/chat/train.txt") {
            if(!(Test-Path -LiteralPath $file -PathType Leaf)){
                throw "Missing topic input $file. Prepare chat.py and commerce.py as described in data/corpora/updates.md, or use -LegacyTopics to reproduce the previous graphs."
            }
        }
    }
    if(!$TopicsOnly) {
        $required+=@("$Prepared/dictionaries/words.tsv","$Prepared/dictionaries/han.tsv",'data/writing/contexts.tsv')
        if(!$WithoutExtension -and !(Test-Path -LiteralPath $extra -PathType Leaf)) {
            throw 'Prepare the additional texts with tools/corpora/extension.py or run a comparison using -WithoutExtension.'
        }
    }
    foreach($file in $required){
        if(!(Test-Path -LiteralPath $file -PathType Leaf)){throw "Missing training input $file. See data/corpora/README.md."}
    }
    $profileRows=@(Get-Content -LiteralPath $Profile -Encoding utf8)
    if(!$LegacyTopics -and ($profileRows -match '^(chat|commerce)\t')){
        throw 'Use the base source profile. Adding chat or commerce to it would count dialogue turns twice.'
    }
    New-Item -ItemType Directory -Path $OutputDirectory -Force|Out-Null
    $cc=Join-Path $ToolBin 'clang++.exe'
    $options=@('-std=c++20','-O2','-ffp-contract=off','-Wall','-Wextra','-static','-DNOMINMAX','-Iengine')
    $net=Join-Path $OutputDirectory 'context.bin'
    $writing=Join-Path $OutputDirectory 'mandarin.bzw'
    $turns=Join-Path $OutputDirectory 'forecast.bzf'
    $senses=Join-Path $OutputDirectory 'senses.inc'
    $relations=Join-Path $OutputDirectory 'relations.bzd'
    $conditional=Join-Path $OutputDirectory 'conditional.bzs'
    $expanded=Join-Path $OutputDirectory 'expanded.bzw'
    $expandedNet=Join-Path $OutputDirectory 'expanded.bin'
    $expandedProfile=Join-Path $OutputDirectory 'expanded.tsv'
    if($Verify -and ((Resolve-Path -LiteralPath $OutputDirectory).Path -eq (Resolve-Path 'data/writing').Path)){
        throw 'Choose a separate output directory for verification.'
    }
    $programs=@('forecast','distribution-train')
    if(!$LegacyTopics){$programs+='forecast-update'}
    if(!$TopicsOnly){$programs+=@('phrase-train','writing','sense-train','sparse-train')}
    foreach($program in $programs){
        $exe=Join-Path $OutputDirectory "$program.exe"
        Invoke-BaiZhiTrainingTool $cc ($options+@("tools/$program.cpp",'-o',$exe))
    }

    # Keep the original estimator and dialogue order. Each update is fitted
    # from the same base corpus plus the specified, disjoint conversations.
    $distributionProfile=$Profile
    if($LegacyTopics) {
        Invoke-BaiZhiTrainingTool "$OutputDirectory/forecast.exe" (@($Prepared,$Profile,"$turns.new")+$baseDialogs)
    } else {
        $stages=Join-Path $OutputDirectory 'topic-stages'
        New-Item -ItemType Directory -Path $stages -Force|Out-Null
        $forecast=Join-Path $OutputDirectory 'forecast.exe'
        $update=Join-Path $OutputDirectory 'forecast-update.exe'
        Invoke-BaiZhiTrainingTool $forecast (@($Prepared,$Profile,"$stages/base.bzf")+$baseDialogs)
        Invoke-BaiZhiTrainingTool $forecast (@($Prepared,$Profile,"$stages/chat-raw.bzf")+$baseDialogs+@($chat))
        Invoke-BaiZhiTrainingTool $update @("$stages/base.bzf","$stages/chat-raw.bzf","$stages/chat.bzf")
        Invoke-BaiZhiTrainingTool $forecast (@($Prepared,$Profile,"$stages/commerce-raw.bzf")+$baseDialogs+@($chat,$commerce))
        Invoke-BaiZhiTrainingTool $update @("$stages/chat.bzf","$stages/commerce-raw.bzf","$turns.new")
        # The distribution model reads individual utterances once. Keep the
        # product-specific dialogue source out of the general word graph.
        $distributionProfile=Join-Path $stages 'distribution.tsv'
        ($profileRows+@("chat`t11`t65")) | Set-Content -LiteralPath $distributionProfile -Encoding utf8NoBOM
    }
    Invoke-BaiZhiTrainingTool "$OutputDirectory/distribution-train.exe" @($Prepared,$distributionProfile,"$relations.new")

    if($TopicsOnly) {
        $files=@($turns,$relations)
    } else {
        Invoke-BaiZhiTrainingTool "$OutputDirectory/phrase-train.exe" @($Prepared,$Profile,"$Epochs",$net)
        Invoke-BaiZhiTrainingTool "$OutputDirectory/writing.exe" @($Prepared,$Profile,$net,"$Epochs","$writing.new")
        Invoke-BaiZhiTrainingTool "$OutputDirectory/sense-train.exe" @($Prepared,$Profile,'data/writing/contexts.tsv',"$senses.new")
        $sparseArgs=@($Prepared,$Profile,'data/lexicon.tsv',"$conditional.new")
        $rows=$profileRows
        if(!$WithoutExtension) {
            $sparseArgs+=$extra
            $rows+="extension`t11`t65"
        }
        $rows | Set-Content -LiteralPath $expandedProfile -Encoding utf8NoBOM
        Invoke-BaiZhiTrainingTool "$OutputDirectory/sparse-train.exe" $sparseArgs
        Invoke-BaiZhiTrainingTool "$OutputDirectory/phrase-train.exe" @($Prepared,$expandedProfile,"$ExpandedEpochs",$expandedNet)
        Invoke-BaiZhiTrainingTool "$OutputDirectory/writing.exe" @($Prepared,$expandedProfile,$expandedNet,"$ExpandedEpochs","$expanded.new")
        $files=@($writing,$turns,$senses,$relations,$conditional,$expanded)
    }
    # Legacy files are no longer packaged. Verify their original release
    # digests without requiring a second copy of the binaries in the tree.
    $legacyHashes=@{
        'forecast.bzf'='319193EDD9ED5A42A56BB50FF07CF4C5D17F9AE19F7DDB5A90883361D6D36D3A'
        'relations.bzd'='47E5062DB6996D55E090E59802B396C17A7A00246C296A3BCA929092031823D0'
    }
    $manifest=foreach($file in $files){
        $name=Split-Path -Leaf $file
        $hash=(Get-FileHash -LiteralPath "$file.new" -Algorithm SHA256).Hash
        if($Verify) {
            $expected=if($LegacyTopics -and $legacyHashes.ContainsKey($name)) {
                $legacyHashes[$name]
            } else {
                (Get-FileHash -LiteralPath "data/writing/$name" -Algorithm SHA256).Hash
            }
            if($hash -ne $expected){throw "Retrained $name differs from the reference weights."}
        }
        "$hash  $name"
    }
    foreach($file in $files){Move-Item -LiteralPath "$file.new" -Destination $file -Force}
    $manifestName=if($TopicsOnly){'TOPICS-SHA256SUMS.txt'}else{'SHA256SUMS.txt'}
    $manifest|Set-Content -LiteralPath "$OutputDirectory/$manifestName" -Encoding ascii
    $manifest
    if($Verify){Write-Output "PASS all $($files.Count) retrained files match the selected SHA-256 digests"}
} finally {Pop-Location}
