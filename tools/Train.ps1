# Both builds invoke this host tool. The generated tensors are embedded in
# the shared decoder, so a clean build needs no model download or Python.
param([Parameter(Mandatory=$true)][string]$ToolBin)
$ErrorActionPreference='Stop'
$compiler=Join-Path $ToolBin 'clang.exe'
$inputs=@('data/dialogues.tsv','engine/predictions.tsv','data/conversation.tsv','data/lexicon.tsv')
$output='build/language.inc'
$stamp='build/language.sha256'
$hashes=(@($inputs + @('engine/neural.h','tools/train.c','tools/Train.ps1') | ForEach-Object {
    (Get-FileHash -LiteralPath $_).Hash
}) -join '')
if ((Test-Path -LiteralPath $stamp) -and (Test-Path -LiteralPath $output) -and
    (Get-Content -LiteralPath $stamp -Raw).Trim() -eq ($hashes+(Get-FileHash -LiteralPath $output).Hash)) {return}
& $compiler -std=c11 -O2 -Wall -Wextra -static -Iengine tools/train.c -o build/train.exe
if ($LASTEXITCODE) {throw 'Could not compile C11 trainer'}
& .\build\train.exe @inputs "$output.new"
if ($LASTEXITCODE) {throw 'Training failed'}
Move-Item -LiteralPath "$output.new" -Destination $output -Force
($hashes+(Get-FileHash -LiteralPath $output).Hash) | Set-Content -LiteralPath $stamp -Encoding ascii
