# Read the same release number as the UI. Fail early on packaging drift.
$header=Join-Path $PSScriptRoot '..\include\baizhi\version.h'
$release=(Select-String -LiteralPath $header -Pattern '^#define BAIZHI_VERSION "(\d+\.\d+\.\d+)"$').Matches[0].Groups[1].Value
$numeric=(Select-String -LiteralPath $header -Pattern '^#define BAIZHI_FILE_VERSION ([\d,]+)$').Matches[0].Groups[1].Value
if ($numeric.Replace(',','.') -ne "$release.0") { throw 'Inconsistent file version in version.h' }
foreach ($name in 'win\try.manifest','packaging\gui\setup.manifest') {
    [xml]$document=Get-Content -Raw -Encoding utf8 -LiteralPath (Join-Path $PSScriptRoot "..\$name")
    if ($document.assembly.assemblyIdentity.version -ne "$release.0") { throw "$name has the wrong version" }
}
return $release
