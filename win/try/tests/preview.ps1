# Run from QingIME with .\win\try\tests\preview.ps1 after building release\qing.lex.
param([string]$Compiler)
$ErrorActionPreference = "Stop"
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "../../..")).Path
if (-not $Compiler) {
    $Compiler = Get-ChildItem -Path "$root\.tools\llvm-mingw-*\bin\clang++.exe" -File -ErrorAction SilentlyContinue |
        Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
    if (-not $Compiler) { $Compiler = (Get-Command clang++.exe).Source }
}
$out = Join-Path $root "build\try-check"
New-Item -ItemType Directory -Force -Path $out | Out-Null
& $Compiler -std=c++20 -DUNICODE -D_UNICODE -DNOMINMAX -O2 -Wall -Wextra -static `
    "-I$root\include" "-I$root\win\ui" "$PSScriptRoot\preview.cpp" `
    "$root\engine\decode.cpp" "$root\engine\session.cpp" "$root\win\ui\status_bar.cpp" -o "$out\preview.exe" `
    -luser32 -lgdi32 -ladvapi32 -limm32 -lcomctl32 -lshcore -ldwmapi -lgdiplus -lmsimg32
if ($LASTEXITCODE) { throw "Trial preview build failed." }
Push-Location -LiteralPath $out
try {
    & .\preview.exe
    if ($LASTEXITCODE) { throw "Trial preview check failed." }
    Write-Output "Previews saved in $out"
} finally {
    Pop-Location
}
