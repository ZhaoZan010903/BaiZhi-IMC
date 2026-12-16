# Optional maintainer tool. Normal builds use the checked-in count table.
# Requires the 2026-12-12 Tatoeba cmn_sentences_detailed.tsv.bz2 archive.
# No raw sentences are written to the output tree.
[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$Archive,
      [string]$Bzip2="$PSScriptRoot\..\.tools\llvm-mingw-20261202-ucrt-x86_64\busybox\bin\bzip2.exe")
$ErrorActionPreference='Stop'
$hash='AA78AC9FE4686E3A2B366251D5D1D4A84CAA0B05B3A8A96AA4D833893B6171ED'
if((Get-FileHash -LiteralPath $Archive).Hash -ne $hash) {throw 'Unexpected snapshot'}
$utf8=[Text.UTF8Encoding]::new($false,$true)
$old=[Console]::OutputEncoding
try {
    [Console]::OutputEncoding=$utf8
    $lines=& $Bzip2 -dc $Archive
    if($LASTEXITCODE) {throw 'Archive decompression failed'}
} finally {[Console]::OutputEncoding=$old}
$counts=[Collections.Generic.Dictionary[string,int]]::new([StringComparer]::Ordinal)
$authors=[Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
foreach($row in $lines) {
    $fields=$row.Split([char]9)
    if($fields.Count -ne 6 -or $fields[1] -ne 'cmn' -or $fields[3] -notmatch '^[-a-z0-9_.]+$') {throw 'Invalid row'}
    [void]$authors.Add($fields[3])
    $sentence=[Microsoft.VisualBasic.Strings]::StrConv($fields[2],[Microsoft.VisualBasic.VbStrConv]::SimplifiedChinese,2052)
    foreach($match in [regex]::Matches($sentence,'[一-鿿]{2,}')) {
        $s='^'+$match.Value+'$'
        for($i=0;$i -lt $s.Length;$i++) {
            for($k=1;$k -le 3 -and $i+$k -le $s.Length;$k++) {
                $t=$s.Substring($i,$k)
                $counts[$t]=1+$counts[$t]
            }
        }
    }
}
$names=[string[]]$authors
[Array]::Sort($names,[StringComparer]::Ordinal)
$notice=@"
Tatoeba Mandarin sentence contributors (cmn, 2026-12-12)
https://downloads.tatoeba.org/exports/per_language/cmn/cmn_sentences_detailed.tsv.bz2
SHA-256 $hash
CC BY 2.0 FR https://creativecommons.org/licenses/by/2.0/fr/
BaiZhi-IMC converted text to simplified Chinese, counted 1–3 character sequences
and quantized the aggregate statistics for offline ranking. Source contributors
are credited below. They do not endorse this software.

$($names -join ', ')
"@
[IO.File]::WriteAllText("$PSScriptRoot\..\data\NOTICE.tatoeba.txt",$notice.Replace([string][char]13,'')+[char]10,$utf8)
$keys=[string[]]$counts.Keys
[Array]::Sort($keys,[StringComparer]::Ordinal)
$writer=[IO.StreamWriter]::new("$PSScriptRoot\..\data\spoken.tsv",$false,$utf8)
$writer.NewLine=[char]10
try {
    $writer.WriteLine('# Aggregated Mandarin statistics. See NOTICE.tatoeba.txt and tools/Spoken.ps1.')
    foreach($t in $keys) {
        if($t.Length -lt 3 -or $counts[$t] -ge 2) {$writer.WriteLine($t+[char]9+$counts[$t])}
    }
} finally {$writer.Dispose()}
Write-Output "$($lines.Count) sentences, $($names.Count) contributors"
