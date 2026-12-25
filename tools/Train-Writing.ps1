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
    [switch]$Verify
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
    $extra="$Prepared/extension/train.txt"
    if(!$WithoutExtension -and !(Test-Path -LiteralPath $extra -PathType Leaf)) {
        throw 'Prepare the additional texts with tools/corpora/extension.py or run a comparison using -WithoutExtension.'
    }
    foreach($file in $Profile,"$Prepared/dictionaries/words.tsv","$Prepared/dictionaries/han.tsv",
                     "$Prepared/raw/jieba-dict.txt",
                     "$Prepared/dialogs/train.tsv","$Prepared/dialogs/meetings-train.tsv",
                     'data/writing/replies.tsv','data/writing/scenes.tsv','data/writing/contexts.tsv'){
        if(!(Test-Path -LiteralPath $file -PathType Leaf)){throw "Missing training input $file. See data/corpora/README.md."}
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
    foreach($program in 'phrase-train','writing','forecast','sense-train','distribution-train','sparse-train'){
        $exe=Join-Path $OutputDirectory "$program.exe"
        Invoke-BaiZhiTrainingTool $cc ($options+@("tools/$program.cpp",'-o',$exe))
    }
    Invoke-BaiZhiTrainingTool "$OutputDirectory/phrase-train.exe" @($Prepared,$Profile,"$Epochs",$net)
    Invoke-BaiZhiTrainingTool "$OutputDirectory/writing.exe" @($Prepared,$Profile,$net,"$Epochs","$writing.new")
    Invoke-BaiZhiTrainingTool "$OutputDirectory/forecast.exe" @($Prepared,$Profile,"$turns.new",
        "$Prepared/dialogs/train.tsv","$Prepared/dialogs/meetings-train.tsv",'data/writing/scenes.tsv')
    Invoke-BaiZhiTrainingTool "$OutputDirectory/sense-train.exe" @($Prepared,$Profile,'data/writing/contexts.tsv',"$senses.new")
    Invoke-BaiZhiTrainingTool "$OutputDirectory/distribution-train.exe" @($Prepared,$Profile,"$relations.new")
    $sparseArgs=@($Prepared,$Profile,'data/lexicon.tsv',"$conditional.new")
    $rows=@(Get-Content -LiteralPath $Profile -Encoding utf8)
    if(!$WithoutExtension) {
        $sparseArgs+=$extra
        $rows+="extension`t11`t65"
    }
    $rows | Set-Content -LiteralPath $expandedProfile -Encoding utf8NoBOM
    Invoke-BaiZhiTrainingTool "$OutputDirectory/sparse-train.exe" $sparseArgs
    Invoke-BaiZhiTrainingTool "$OutputDirectory/phrase-train.exe" @($Prepared,$expandedProfile,"$ExpandedEpochs",$expandedNet)
    Invoke-BaiZhiTrainingTool "$OutputDirectory/writing.exe" @($Prepared,$expandedProfile,$expandedNet,"$ExpandedEpochs","$expanded.new")
    $files=@($writing,$turns,$senses,$relations,$conditional,$expanded)
    $manifest=foreach($file in $files){
        $name=Split-Path -Leaf $file
        $hash=(Get-FileHash -LiteralPath "$file.new" -Algorithm SHA256).Hash
        if($Verify -and $hash -ne (Get-FileHash -LiteralPath "data/writing/$name" -Algorithm SHA256).Hash){
            throw "Retrained $name differs from the packaged weights."
        }
        "$hash  $name"
    }
    foreach($file in $files){Move-Item -LiteralPath "$file.new" -Destination $file -Force}
    $manifest|Set-Content -LiteralPath "$OutputDirectory/SHA256SUMS.txt" -Encoding ascii
    $manifest
    if($Verify){Write-Output 'PASS all six retrained files are byte-identical to the packaged weights'}
} finally {Pop-Location}
