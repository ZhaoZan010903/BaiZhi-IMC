#requires -Version 7.0
# Windows x64. Install the pinned host and Android tools inside the checkout.
# No SDK manager, system PATH edits, registry changes or administrator rights.
[CmdletBinding()]
param()
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'

function Install-BaiZhiArchive([string]$Name,[string]$Url,[string]$Sha256,
                               [string]$Directory,[string]$Probe) {
    if (Test-Path -LiteralPath "$Directory/$Probe" -PathType Leaf) {
        Write-Output "Found $Directory"
        return
    }
    $zip=if ($Name -eq 'llvm') {'.tools/llvm.zip'} else {".tools/android/$Name.zip"}
    if (!(Test-Path -LiteralPath $zip) -or (Get-FileHash -LiteralPath $zip).Hash -ne $Sha256) {
        Write-Output "Downloading $Name"
        & curl.exe -q -fsSL --proto '=https' --proto-redir '=https' --retry 3 --max-time 1800 $Url -o $zip
        if ($LASTEXITCODE) {throw "Failed to download $Name from $Url"}
    }
    if ((Get-FileHash -LiteralPath $zip).Hash -ne $Sha256) {throw "SHA-256 mismatch in $zip"}
    Write-Output "Extracting $Name"
    New-Item -ItemType Directory -Path $Directory -Force | Out-Null
    & tar.exe -xf $zip --strip-components 1 -C $Directory
    if ($LASTEXITCODE -or !(Test-Path -LiteralPath "$Directory/$Probe" -PathType Leaf)) {
        throw "Failed to extract $Name to $Directory"
    }
}

if (!$IsWindows) {throw 'This build requires Windows x64.'}
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    New-Item -ItemType Directory -Path '.tools/android' -Force | Out-Null
    $llvm='llvm-mingw-20261202-ucrt-x86_64'
    Install-BaiZhiArchive llvm "https://github.com/mstorsjo/llvm-mingw/releases/download/20261202/$llvm.zip" `
        '89853ceeae5863c9e69b13576d0da910b586aff5b250a3a4c2951cd71b497158' ".tools/$llvm" 'bin/clang++.exe'
    $jdk='https://github.com/adoptium/temurin17-binaries/releases/download/jdk-17.0.21.1%2B2/OpenJDK17U-jdk_x64_windows_hotspot_17.0.21.1_2.zip'
    Install-BaiZhiArchive jdk $jdk `
        'eafba0944f777abdc74d5aad16049c9b5a1275b6ce99e2939ba9f7f3e6f08c87' '.tools/android/jdk' 'bin/javac.exe'

    # Pinned SHA-256 values for the SDK packages listed in repository2-3.xml.
    $repo='https://dl.google.com/android/repository'
    Install-BaiZhiArchive ndk "$repo/android-ndk-r29-windows.zip" `
        '4f83a1a87ea0d33ae2b43812ce27b768be949bc78acf90b955134d19e3068f1c' '.tools/android/ndk' 'toolchains/llvm/prebuilt/windows-x86_64/bin/clang++.exe'
    Install-BaiZhiArchive platform "$repo/platform-36_r02.zip" `
        '37607369a28c5b640b3a7998868d45898ebcb777565a0e85f9acf36f29631d2e' '.tools/android/platform' 'android.jar'
    Install-BaiZhiArchive tools "$repo/build-tools_r36_windows.zip" `
        'aa1095cb14d83e483818a748a2c06faaeb8e601561b06a356a119a1b2ca280d3' '.tools/android/tools' 'aapt2.exe'
    Install-BaiZhiArchive adb "$repo/platform-tools_r37.0.4-win.zip" `
        '03970b47fa3fa4115287c1ed1a47226bbee4d7af467abf42b31ddcdbac02722a' '.tools/android/adb' 'adb.exe'
} finally {Pop-Location}
