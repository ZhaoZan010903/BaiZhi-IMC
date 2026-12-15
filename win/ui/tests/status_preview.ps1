param([string]$Compiler)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../../..')).Path
if (-not $Compiler) {
    $Compiler = Get-ChildItem -Path "$root\.tools\llvm-mingw-*\bin\clang++.exe" -File -ErrorAction SilentlyContinue |
        Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
    if (-not $Compiler) { $Compiler = (Get-Command clang++.exe).Source }
}
$out = Join-Path $root 'build\status-tests'
New-Item -ItemType Directory -Force -Path $out | Out-Null
& $Compiler -std=c++20 -DUNICODE -D_UNICODE -DNOMINMAX -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 `
    -O2 -Wall -Wextra -static "-I$root\include" "$PSScriptRoot\status_preview.cpp" -o "$out\status_preview.exe" `
    -luser32 -lgdi32 -ladvapi32 -lcomctl32 -lshcore -lgdiplus
if ($LASTEXITCODE) { throw 'Status bar preview failed to build.' }
Push-Location -LiteralPath $out
try {
    & .\status_preview.exe
    if ($LASTEXITCODE) { throw 'Status bar verification failed.' }
    Write-Output "Status bar previews saved in $out"
} finally {
    Pop-Location
}
