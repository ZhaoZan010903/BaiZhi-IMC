# Both targets use the same host tools and quantized tensors. There is no
# network, Python installation or training step in an IME client process.
param([Parameter(Mandatory=$true)][string]$ToolBin)
$ErrorActionPreference='Stop'
function Build-BaiZhiModel([string]$Name,[string]$Source,[string[]]$Inputs,[string[]]$Headers) {
    $cpp=$Source.EndsWith('.cpp')
    $compiler=Join-Path $ToolBin $(if ($cpp) {'clang++.exe'} else {'clang.exe'})
    $language=if ($cpp) {'-std=c++20'} else {'-std=c11'}
    $output=if ($Name -eq 'sequence') {'build/sequence.bin'} else {"build/$Name.inc"}
    $stamp="build/$Name.sha256"
    $exe="build/train-$Name.exe"
    $hashes=(@($Inputs + $Headers + @($Source,'tools/Train.ps1') | ForEach-Object {
        (Get-FileHash -LiteralPath $_).Hash
    }) -join '')
    if ((Test-Path -LiteralPath $stamp) -and (Test-Path -LiteralPath $output) -and
        (Get-Content -LiteralPath $stamp -Raw).Trim() -eq ($hashes+(Get-FileHash -LiteralPath $output).Hash)) {return}
    & $compiler $language -O2 -Wall -Wextra -static -DNOMINMAX -Iengine $Source -o $exe
    if ($LASTEXITCODE) {throw "Could not compile $Source"}
    & "./$exe" @Inputs "$output.new"
    if ($LASTEXITCODE) {throw "$Name training failed"}
    Move-Item -LiteralPath "$output.new" -Destination $output -Force
    ($hashes+(Get-FileHash -LiteralPath $output).Hash) | Set-Content -LiteralPath $stamp -Encoding ascii
}
Build-BaiZhiModel 'language' 'tools/train.c' @('data/dialogues.tsv','engine/predictions.tsv',
    'data/conversation.tsv','data/lexicon.tsv') @('engine/neural.h')
Build-BaiZhiModel 'terms' 'tools/terms.cpp' @('data/terms.tsv','data/lexicon.tsv') @(
    'tools/readings.hpp','tools/corpus.hpp','engine/format.hpp')
Build-BaiZhiModel 'topics' 'tools/topics.cpp' @('data/topics.tsv','data/dialogues.tsv',
    'data/lexicon.tsv') @('engine/topic_features.hpp','engine/phonetic.hpp','engine/format.hpp','tools/readings.hpp','tools/corpus.hpp')
Build-BaiZhiModel 'sequence' 'tools/sequence.cpp' @('data/phrasing.tsv','data/topics.tsv','data/conversation.tsv',
    'data/dialogues.tsv','engine/predictions.tsv','data/lexicon.tsv','data/composition.tsv','data/spoken.tsv',
    'data/writing/mandarin.bzw','data/writing/forecast.bzf','data/writing/relations.bzd','data/writing/conditional.bzs',
    'data/writing/expanded.bzw','data/writing/reader.bzn','data/writing/listener.bzl','data/writing/continuations.bzc',
    'data/writing/lexlinks.bzk') @(
    'engine/phoneme_table.hpp','engine/listener_table.hpp','engine/continuation_table.hpp',
    'engine/lexlinks_table.hpp','tools/lexlinks_io.hpp',
    'engine/sparse_table.hpp','tools/sparse_io.hpp',
    'engine/sequence.hpp','engine/phrase_network.h','engine/distribution_table.hpp','tools/distribution_io.hpp',
    'engine/forecast_table.hpp','tools/forecast_io.hpp','engine/format.hpp','tools/corpus.hpp')
