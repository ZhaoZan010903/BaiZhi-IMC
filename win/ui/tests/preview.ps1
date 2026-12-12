# Run from the project root with .\win\ui\tests\preview.ps1
param([string]$Compiler)
$ErrorActionPreference = "Stop"
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "../../..")).Path
if (-not $Compiler) {
    $Compiler = Get-ChildItem -Path "$root\.tools\llvm-mingw-*\bin\clang++.exe" -File -ErrorAction SilentlyContinue |
        Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
    if (-not $Compiler) { $Compiler = (Get-Command clang++.exe).Source }
}
$out = Join-Path $root "build\ui-tests"
New-Item -ItemType Directory -Force -Path $out | Out-Null
& $Compiler -std=c++20 -DUNICODE -D_UNICODE -DNOMINMAX -O2 -Wall -Wextra -static "-I$root\include" `
    "$PSScriptRoot\preview.cpp" -o "$out\preview.exe" -luser32 -lgdi32 -ladvapi32 -lgdiplus
if ($LASTEXITCODE) { throw "Candidate window test build failed." }
Push-Location -LiteralPath $out
try {
    & .\preview.exe
    if ($LASTEXITCODE) { throw "Candidate window checks failed." }
    Write-Output "Previews saved in $out"
} finally {
    Pop-Location
}
