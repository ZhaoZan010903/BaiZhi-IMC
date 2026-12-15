# A trial may already have a private profile. Package only named distributables.
# Run after .\Build.ps1 -Test -Preview. No installation or profile registration.
[CmdletBinding()]
param()
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    $version=& .\tools\Version.ps1
    $source=(Resolve-Path -LiteralPath "build/BaiZhi-$version").Path
    $files=@('BaiZhi-IMC-Try.exe','BaiZhi-IMC-Dict.exe','BaiZhi-IMC-Settings.exe','preview.flag','preview.md','baizhi.lex','wubi.lex',
        'LICENSE.llvm.txt','LICENSE.rime-ice.txt','LICENSE.txt','LICENSE.unicode.txt','LICENSE.wubi.txt')
    $paths=@($files | ForEach-Object {Join-Path $source $_})
    foreach($path in $paths) {
        $item=Get-Item -LiteralPath $path
        if($item.Length -le 0 -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {throw "Bad input $path"}
        if($item.Extension -eq '.exe' -and
            $item.VersionInfo.ProductVersion -ne $version) {throw "Rebuild $path for $version"}
    }
    New-Item -ItemType Directory -Path release -Force | Out-Null
    $zip="release/BaiZhi-IMC-$version-Preview.zip"
    $id=[guid]::NewGuid().ToString('N')
    $out="build/trial-$id.zip"
    $copy="build/verify-$id"
    Compress-Archive -LiteralPath $paths -DestinationPath $out -CompressionLevel Optimal
    Expand-Archive -LiteralPath $out -DestinationPath $copy
    if (@(Get-ChildItem -LiteralPath $copy -Recurse -Force).Count -ne $files.Count) {throw 'Unexpected contents'}
    foreach($name in $files) {
        if ((Get-FileHash -LiteralPath "$source/$name").Hash -ne (Get-FileHash -LiteralPath "$copy/$name").Hash) {
            throw "Round trip failed for $name"
        }
    }
    foreach($program in 'BaiZhi-IMC-Try','BaiZhi-IMC-Settings','BaiZhi-IMC-Dict') {
        $mode=if ($program -eq 'BaiZhi-IMC-Try') {'--smoke-preview'} else {'--smoke'}
        $proc=Start-Process -FilePath "$copy/$program.exe" -WorkingDirectory (Resolve-Path $copy).Path -ArgumentList $mode -WindowStyle Hidden -PassThru -Wait
        if($proc.ExitCode) {throw "Trial smoke failure $program ($($proc.ExitCode))"}
    }
    Move-Item -LiteralPath $out -Destination $zip -Force
    Write-Output "Verified $($files.Count) files and three programs in $zip"
    Get-FileHash -LiteralPath $zip
} finally { Pop-Location }
