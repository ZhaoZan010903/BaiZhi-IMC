#requires -Version 7.0
# Run from the project root. Rebuild the offline dictionary-word graph only.
# No network or analysis of personal input is involved.
[CmdletBinding()]
param(
    [string]$Prepared='build/agent-corpus',
    [string]$OutputDirectory='build/writing-lexlinks',
    [string]$ToolBin='.tools/llvm-mingw-20261202-ucrt-x86_64/bin',
    [string]$Reference='data/writing/lexlinks.bzk',
    [switch]$Verify
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$sourceRoot=Split-Path -Parent $PSScriptRoot
$profile=Join-Path $sourceRoot 'data/writing/lexlinks.tsv'
$dictionary='data/lexicon.tsv'
$files=@($profile,$dictionary)
foreach($line in Get-Content -LiteralPath $profile -Encoding utf8) {
    if(!$line -or $line.StartsWith('#')){continue}
    $stem=$line.Split([char]9)[0]
    if($stem -notmatch '^[a-z0-9_-]+$'){throw 'Invalid source name'}
    if($stem -in 'chat','commerce','extension'){$files+="$Prepared/$stem/train.txt"}
    else{$files+="$Prepared/train/$stem.txt"}
}
if($Verify -and !(Test-Path -LiteralPath $Reference -PathType Leaf)){throw "Missing reference $Reference"}
foreach($file in $files) {
    if(!(Test-Path -LiteralPath $file -PathType Leaf)){
        throw "Missing public training input $file. Prepare the base, extension, chat and commerce snapshots first."
    }
}
New-Item -ItemType Directory -Path $OutputDirectory -Force|Out-Null
$output=Join-Path $OutputDirectory 'lexlinks.bzk'
if([System.IO.Path]::GetFullPath($output) -eq [System.IO.Path]::GetFullPath($Reference)){
    throw 'Select a separate directory for the newly trained graph.'
}
$files | ForEach-Object {"$((Get-FileHash -LiteralPath $_).Hash)  $_"} |
    Set-Content -LiteralPath "$OutputDirectory/lexlinks-inputs.sha256" -Encoding utf8NoBOM
$cc=Join-Path $ToolBin 'clang++.exe'
$flags=@('-std=c++20','-O2','-ffp-contract=off','-static','-DNOMINMAX','-Wall','-Wextra',
         "-I$sourceRoot/engine",'-Itools','-Iengine','-Wl,--threads=1','-Wl,--no-insert-timestamp')
foreach($tool in 'lexlinks-train','lexlinks-augment') {
    & $cc @flags "$PSScriptRoot/$tool.cpp" -o "$OutputDirectory/$tool.exe" -lpsapi
    if($LASTEXITCODE){throw "Cannot compile $tool"}
}
# Each run owns the small temporary sort shards named after its raw table.
# This keeps interrupted or concurrent invocations from overwriting them.
$raw=Join-Path $OutputDirectory ('raw-'+[guid]::NewGuid().ToString('N')+'.bzk')
& "$OutputDirectory/lexlinks-train.exe" $Prepared $dictionary $profile $raw
if($LASTEXITCODE){throw 'Directed word-count pass failed'}
& "$OutputDirectory/lexlinks-augment.exe" $dictionary '786432' "$output.new" $raw
if($LASTEXITCODE){throw 'Compound-word merge failed'}
$sha=(Get-FileHash -LiteralPath "$output.new").Hash
if($Verify -and $sha -ne (Get-FileHash -LiteralPath $Reference).Hash){throw 'Rebuilt BZK1 graph differs from reference'}
Move-Item -LiteralPath "$output.new" -Destination $output -Force
Move-Item -LiteralPath $raw -Destination "$OutputDirectory/lexlinks-raw.bzk" -Force
"$sha  lexlinks.bzk" | Set-Content -LiteralPath "$OutputDirectory/lexlinks.sha256" -Encoding ascii
if($Verify){"PASS rebuilt BZK1 graph matches $Reference"}
"$sha  $output"
