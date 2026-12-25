#requires -Version 5.1
# Detect missing, stale or accidental smoke-test assets before publishing.
# The trusted manifest is part of this source tree, not a code signature.
[CmdletBinding()]
param([string]$Directory=(Join-Path $PSScriptRoot '../data/writing'))
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$allow=@('mandarin.bzw','forecast.bzf','senses.inc','relations.bzd','conditional.bzs',
         'expanded.bzw','boundaries.inc','reader.bzn','listener.bzl','continuations.bzc','lexlinks.bzk')
$checked=@{}
foreach ($line in Get-Content -LiteralPath (Join-Path $Directory 'SHA256SUMS.txt') -Encoding ascii) {
    if ($line -cnotmatch '^([0-9a-fA-F]{64})  ([a-z]+\.[a-z]+)$') {throw 'Malformed model manifest'}
    $expected=$Matches[1]
    $name=$Matches[2]
    if ($name -cnotin $allow -or $checked.ContainsKey($name)) {throw "Unexpected or duplicate model $name"}
    $file=Join-Path $Directory $name
    $item=Get-Item -LiteralPath $file
    if ($item.PSIsContainer -or $item.Length -le 0 -or
        (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash -ne $expected) {throw "Model digest mismatch for $name"}
    if ($name -in 'reader.bzn','listener.bzl') {
        $reader=$name -eq 'reader.bzn'
        $size=if($reader){6985764}else{7828064}
        $magic=if($reader){0x31525a42}else{0x314c5a42}
        $meta=if($reader){24}else{20}
        $buffer=New-Object byte[] 32
        $inputFile=[IO.File]::OpenRead($item.FullName)
        try {
            if ($inputFile.Length -ne $size -or $inputFile.Read($buffer,0,32) -ne 32 -or
                [BitConverter]::ToUInt32($buffer,0) -ne $magic -or [BitConverter]::ToUInt32($buffer,4) -ne 1 -or
                [BitConverter]::ToUInt32($buffer,$meta) -lt 1 -or
                [BitConverter]::ToUInt32($buffer,($meta+4)) -le 1000000) {throw "Incomplete model $name"}
        } finally {$inputFile.Dispose()}
    }
    $checked[$name]=$item.Length
}
if ($checked.Count -ne $allow.Count) {throw 'Incomplete model manifest'}
Write-Output "PASS $($checked.Count) model digests and both exported headers"
