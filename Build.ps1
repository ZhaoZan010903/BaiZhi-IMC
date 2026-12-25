#requires -Version 5.1
[CmdletBinding()]
param([switch]$FetchCompiler, [switch]$Test, [switch]$Installer, [switch]$Preview, [string]$ToolBin)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
function Invoke-Tool([string]$Program, [string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program exited with $LASTEXITCODE" }
}

Push-Location -LiteralPath $PSScriptRoot
try {
    if ($Preview -and $Installer) { throw 'A local trial cannot be packaged as an installer.' }
    $version = & .\tools\Version.ps1
    $snapshot = @(Select-String -LiteralPath 'data/trends.tsv' -Encoding UTF8 -Pattern '^# snapshot (\d+\.\d+\.\d+) (\d{4}-\d{2}-\d{2})$')
    if ($snapshot.Count -ne 1) { throw 'Expected one # snapshot VERSION YYYY-MM-DD in data/trends.tsv.' }
    $review = $snapshot[0].Matches[0].Groups
    $date = $review[2].Value
    [void][DateTime]::ParseExact($date,'yyyy-MM-dd',[Globalization.CultureInfo]::InvariantCulture)
    if ($Installer) {
        if ($review[1].Value -ne $version) {
            throw "Review data/trends.tsv for $version and update its snapshot header before packaging."
        }
        $installerVersionLine = Select-String -LiteralPath 'packaging/Setup.ps1' -SimpleMatch ("`$version = '$version'")
        if (!$installerVersionLine) { throw 'Installer version mismatch in packaging/Setup.ps1' }
    }
    $dest = if ($Preview) { "build/BaiZhi-$version" } else { 'release' }
    $name = 'llvm-mingw-20261202-ucrt-x86_64'
    if (!$ToolBin) { $ToolBin = Join-Path $PSScriptRoot ".tools\$name\bin" }
    $cc = Join-Path $ToolBin 'clang++.exe'
    if (!(Test-Path -LiteralPath $cc) -and $FetchCompiler) {
        New-Item -ItemType Directory -Force -Path .tools | Out-Null
        $zip = Join-Path $PSScriptRoot '.tools\llvm.zip'
        $expected = '89853ceeae5863c9e69b13576d0da910b586aff5b250a3a4c2951cd71b497158'
        $url = "https://github.com/mstorsjo/llvm-mingw/releases/download/20261202/$name.zip"
        if (!(Test-Path -LiteralPath $zip) -or (Get-FileHash -LiteralPath $zip).Hash -ne $expected) {
            Invoke-Tool 'curl.exe' @('-fLsS','--retry','2','--max-time','600',$url,'-o',$zip)
        }
        if ((Get-FileHash -LiteralPath $zip).Hash -ne $expected) { throw 'LLVM archive checksum mismatch' }
        Invoke-Tool 'tar.exe' @('-xf',$zip,'-C','.tools')
    }
    if (!(Test-Path -LiteralPath $cc)) { throw 'Use .\Build.ps1 -FetchCompiler or supply -ToolBin with llvm-mingw/bin.' }
    $windres = Join-Path $ToolBin 'windres.exe'
    $common = @('-std=c++20','-O2','-ffunction-sections','-fdata-sections',
        '-DNOMINMAX','-DUNICODE','-D_UNICODE','-D_WIN32_WINNT=0x0A00','-DWINVER=0x0A00',
        '-Wall','-Wextra','-Iengine','-Iinclude','-Iwin/ui')
    $link = @('-static','-s','-Wl,--gc-sections','-Wl,--no-insert-timestamp')
    $win = @('-luser32','-lgdi32','-ladvapi32')
    $tsf = $win + @('-lole32','-loleaut32','-luuid','-lcomctl32','-lshcore')
    New-Item -ItemType Directory -Force -Path 'build',$dest | Out-Null
    if ($Test -or $Installer) { & .\tools\Check-Models.ps1 }
    & .\tools\Train.ps1 -ToolBin $ToolBin
    if ($Preview) {
        $common += '-DLOCAL_PREVIEW=1'
        'Isolated offline trial' | Set-Content -LiteralPath "$dest/preview.flag" -Encoding ascii
        Copy-Item -LiteralPath 'docs/preview.md' -Destination "$dest/preview.md" -Force
    } else {
        New-Item -ItemType Directory -Force -Path "$dest/x86" | Out-Null
    }
    Invoke-Tool $cc ($common + $link + @('tools/compile.cpp','-o','build/compile.exe'))
    Invoke-Tool '.\build\compile.exe' @('data/lexicon.tsv','engine/predictions.tsv','build/sequence.bin','build/baizhi.lex')
    Copy-Item -LiteralPath 'build/baizhi.lex' -Destination "$dest/baizhi.lex" -Force
    Invoke-Tool $cc ($common + $link + @('tools/trends.cpp','-o','build/trends.exe'))
    Invoke-Tool '.\build\trends.exe' @('data/trends.tsv','build/baizhi.lex','build/trends.inc')
    ('inline constexpr wchar_t trendsReviewed[] = L"' + $date + '";') |
        Set-Content -LiteralPath 'build/trends-info.hpp' -Encoding ascii
    Write-Output "Offline phrase list reviewed $date for $($review[1].Value)"
    Invoke-Tool $cc ($common + $link + @('tools/wubi.cpp','-o','build/wubi.exe'))
    Invoke-Tool '.\build\wubi.exe' @('data/wubi/wubi86.txt','build/wubi.lex')
    Copy-Item -LiteralPath 'build/wubi.lex' -Destination "$dest/wubi.lex" -Force
    Invoke-Tool $cc ($common + $link + @('tools/icon.cpp','-o','build/icon.exe'))
    Invoke-Tool '.\build\icon.exe' @()
    Invoke-Tool $windres @('--codepage=65001','-I.','win/resources.rc','-o','build/tip.res','-O','res')
    Invoke-Tool $windres @('--codepage=65001','-DTRIAL=1','-I.','win/resources.rc','-o','build/try.res','-O','res')
    Invoke-Tool $windres @('--codepage=65001','-I.','win/dictionary.rc','-o','build/dict.res','-O','res')
    Invoke-Tool $windres @('--codepage=65001','-DSETTINGS=1','-I.','win/resources.rc','-o','build/settings.res','-O','res')
    Invoke-Tool $cc ($common + $link + @('-mwindows','-municode','win/settings.cpp','build/settings.res',
            '-o',"$dest/BaiZhi-IMC-Settings.exe",'-lgdiplus','-lcomdlg32','-lole32','-luuid') + $win)
    Invoke-Tool $cc ($common + $link + @('-mwindows','-municode','win/dictionary.cpp','build/dict.res',
            '-o',"$dest/BaiZhi-IMC-Dict.exe",'-lcomdlg32') + $win)
    if ($Test) {
        $editor = Start-Process -FilePath ".\$dest/BaiZhi-IMC-Dict.exe" -ArgumentList '--smoke' -WindowStyle Hidden -PassThru -Wait
        if ($editor.ExitCode -ne 0) { throw 'Dictionary window smoke test failed' }
        foreach ($mode in '--smoke','--preview') {
            $settings = Start-Process -FilePath ".\$dest/BaiZhi-IMC-Settings.exe" -ArgumentList $mode -WorkingDirectory (Resolve-Path 'build').Path -WindowStyle Hidden -PassThru -Wait
            if ($settings.ExitCode -ne 0) { throw "Settings $mode failed" }
            Write-Output "PASS settings $mode"
        }
    }
    foreach ($arch in 'x86_64','i686') {
        $compiler = Join-Path $ToolBin "$arch-w64-mingw32-clang++.exe"
        $objects = @()
        foreach ($unit in 'engine/decode','engine/session','win/ui/candidate_window','win/ui/status_bar',
                            'win/tsf/module','win/tsf/service','win/tsf/language_bar') {
            $obj = "build/$arch-" + (Split-Path -Leaf $unit) + '.o'
            Invoke-Tool $compiler ($common + @('-c',"$unit.cpp",'-o',$obj))
            $objects += $obj
        }
        $dll = if ($Preview) { "build/$arch-preview.dll" } elseif ($arch -eq 'x86_64') { 'release/BaiZhi-IMC.dll' } else { 'release/x86/BaiZhi-IMC.dll' }
        Invoke-Tool $compiler ($link + $objects + @('-shared','win/tsf/BaiZhi-IMC.def','build/tip.res','-o',$dll) + $tsf)
        if ($arch -eq 'x86_64') {
            Invoke-Tool $cc ($common + $link + $objects[0..3] + @('-mwindows','-municode','win/try/main.cpp','build/try.res',
                '-o',"$dest/BaiZhi-IMC-Try.exe",'-limm32','-lcomctl32','-lshcore','-ldwmapi') + $win)
            if ($Test) {
                Invoke-Tool $cc ($common + $link + $objects[0..1] + @('-municode','tests/engine.cpp','-lpsapi','-o','build/engine.exe'))
                Invoke-Tool '.\build\engine.exe' @("$dest/baizhi.lex")
                Invoke-Tool '.\build\engine.exe' @("$dest/baizhi.lex",'--bench')
                Invoke-Tool $cc ($common + $link + @($objects[0],'-municode','tests/corrections.cpp','-lpsapi','-o','build/corrections.exe'))
                Invoke-Tool '.\build\corrections.exe' @("$dest/baizhi.lex")
                Invoke-Tool $cc ($common + $link + @($objects[0],'-municode','tests/schemes.cpp','-o','build/schemes.exe'))
                Invoke-Tool '.\build\schemes.exe' @("$dest/baizhi.lex")
                foreach ($suite in 'sentences','trends','adaptive','intelligence','symbols','profile','topics','sequence','composition',
                                   'longtext','forecast','names','spell_sentence',
                                   'abbreviations','boundaries','personalized','topic-drift','neural','refresh') {
                    Invoke-Tool $cc ($common + $link + $objects[0..1] + @('-municode',"tests/$suite.cpp",'-o',"build/test-$suite.exe"))
                    Invoke-Tool ".\build\test-$suite.exe" @("$dest/baizhi.lex")
                }
                Invoke-Tool $cc ($common + $link + $objects[0..1] + @('-municode','tests/quality.cpp','-o','build/test-quality.exe'))
                foreach ($rows in 'quality','validation','segments') {
                    Invoke-Tool '.\build\test-quality.exe' @("$dest/baizhi.lex","tests/$rows.tsv",'--verify')
                }
                $app = Start-Process -FilePath ".\$dest/BaiZhi-IMC-Try.exe" -ArgumentList '--smoke' -WindowStyle Hidden -PassThru -Wait
                if ($app.ExitCode -ne 0) { throw "Trial test failed with exit code $($app.ExitCode)" }
                $app = Start-Process -FilePath ".\$dest/BaiZhi-IMC-Try.exe" -ArgumentList '--smoke-preview' -WindowStyle Hidden -PassThru -Wait
                if ($app.ExitCode -ne 0) { throw "Offline preview test failed with exit code $($app.ExitCode)" }
                Write-Output 'PASS offline example buttons and isolated trial input'
                Write-Output 'PASS trial'
                & .\win\ui\tests\preview.ps1 -Compiler $cc
                & .\win\ui\tests\status_preview.ps1 -Compiler $cc
            }
        }
        if ($Test) {
            Invoke-Tool $compiler ($common + $link + @('win/tsf/tests/language_bar.cpp',
                "build/$arch-language_bar.o",'build/tip.res','-o',"build/language-bar-$arch.exe") + $tsf)
            Invoke-Tool ".\build\language-bar-$arch.exe" @()
            Invoke-Tool $compiler ($common + $link + @('-municode','win/tsf/tests/smoke.cpp','-o',"build/smoke-$arch.exe") + $tsf)
            Copy-Item -LiteralPath $dll -Destination "build/$arch.dll" -Force
            Invoke-Tool ".\build\smoke-$arch.exe" @("build/$arch.dll")
            # Create the optional installed-service check. Do not activate a
            # registered profile as part of a normal build or offline test.
            Invoke-Tool $compiler ($common + $link + @('tests/installed.cpp','-Wl,--Xlink=/manifest:embed',
                '-o',"build/installed-$arch.exe") + $tsf)
            Invoke-Tool $compiler ($common + $link + @('tests/isolated-com.cpp','-Wl,--Xlink=/manifest:embed',
                '-o',"build/isolated-com-$arch.exe") + $tsf)
        }
    }
    if (!$Preview) {
        Invoke-Tool $cc ($common + $link + @('-municode','tools/profile.cpp','-lole32','-loleaut32','-luuid','-o','release/BaiZhi-IMC-Profile.exe'))
        foreach ($file in 'Setup.ps1','Install.cmd','Uninstall.cmd') {
            Copy-Item -LiteralPath "packaging/$file" -Destination 'release' -Force
        }
        Copy-Item -LiteralPath 'packaging/README.md' -Destination 'release' -Force
    }
    $license = Join-Path (Split-Path -Parent $ToolBin) 'LICENSE.TXT'
    if (Test-Path -LiteralPath $license) { Copy-Item -LiteralPath $license -Destination "$dest/LICENSE.llvm.txt" -Force }
    Copy-Item -LiteralPath 'data/LICENSE.rime-ice.txt' -Destination $dest -Force
    # Keep the existing installer file manifest for upgrades from 0.9.0.
    $notices=(Get-Content -LiteralPath 'LICENSE' -Raw -Encoding UTF8) + "`n`n-----`n" +
        (Get-Content -LiteralPath 'data/NOTICE.tatoeba.txt' -Raw -Encoding UTF8) + "`n`n-----`n" +
        (Get-Content -LiteralPath 'data/corpora/NOTICE.txt' -Raw -Encoding UTF8) + "`n`n-----`n" +
        (Get-Content -LiteralPath 'data/corpora/extension-NOTICE.txt' -Raw -Encoding UTF8) + "`n`n-----`n" +
        (Get-Content -LiteralPath 'data/corpora/chat-NOTICE.txt' -Raw -Encoding UTF8) + "`n`n-----`n" +
        (Get-Content -LiteralPath 'data/corpora/commerce-NOTICE.txt' -Raw -Encoding UTF8) + "`n`n-----`n" +
        (Get-Content -LiteralPath 'data/corpora/instruct-NOTICE.txt' -Raw -Encoding UTF8)
    [IO.File]::WriteAllText((Join-Path $PWD "$dest/LICENSE.txt"),$notices,[Text.UTF8Encoding]::new($false))
    $notice = (Get-Content -LiteralPath 'data/wubi/AUTHORS' -Raw -Encoding UTF8) + "`n" +
              (Get-Content -LiteralPath 'data/wubi/LICENSE.txt' -Raw -Encoding UTF8)
    [IO.File]::WriteAllText((Join-Path $PWD "$dest/LICENSE.wubi.txt"),$notice,[Text.UTF8Encoding]::new($false))
    Copy-Item -LiteralPath 'data/emoji/LICENSE.txt' -Destination "$dest/LICENSE.unicode.txt" -Force
    if ($Installer) {
        & .\packaging\Build-Installer.ps1 -ToolBin $ToolBin -Test:$Test
    }
    Write-Output "Build finished. Try $dest/BaiZhi-IMC-Try.exe without registration."
} finally {
    Pop-Location
}
