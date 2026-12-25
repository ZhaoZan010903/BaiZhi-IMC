#requires -Version 7.0
# Build the native Android IME without Gradle or a machine-wide Android SDK.
[CmdletBinding()]
param([switch]$FetchTools,[switch]$Test,[switch]$NativeOnly,[switch]$Preview)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest

function Invoke-BaiZhiTool([string]$Program,[string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE) {throw "$Program exited with $LASTEXITCODE"}
}

function Test-BaiZhiCurrent([string]$Output,[string[]]$Sources) {
    if (!(Test-Path -LiteralPath $Output -PathType Leaf)) {return $false}
    $item=Get-Item -LiteralPath $Output
    if (!$item.Length) {return $false}
    foreach ($source in $Sources) {
        if ((Get-Item -LiteralPath $source).LastWriteTimeUtc -gt $item.LastWriteTimeUtc) {return $false}
    }
    return $true
}

function Build-BaiZhiIndex([string]$Source,[string[]]$Inputs,[string]$Output) {
    $name=[IO.Path]::GetFileNameWithoutExtension($Source)
    $exe="$out/host/$name.exe"
    if (!(Test-BaiZhiCurrent $exe ($headers + $Source))) {
        Invoke-BaiZhiTool $hostCompiler ($hostFlags + @($Source,'-o',$exe))
    }
    if (!(Test-BaiZhiCurrent $Output ($Inputs + $exe))) {
        Write-Output "Building $Output"
        # A failed generator must never replace a working dictionary.
        Invoke-BaiZhiTool "./$exe" ($Inputs + "$Output.new")
        Move-Item -LiteralPath "$Output.new" -Destination $Output -Force
    }
}

function Build-BaiZhiNative {
    $flags=@('-std=c++20','-fPIC','-O2','-ffunction-sections','-fdata-sections',
             '-fvisibility=hidden','-fvisibility-inlines-hidden','-static-libstdc++',
             '-shared','-Wl,--gc-sections','-Wl,--no-undefined','-Wl,-z,max-page-size=16384','-s',
             "-I$out/port/engine","-I$out/port/include",'-Iandroid/port',
             "$out/port/engine/decode.cpp","$out/port/engine/session.cpp",'android/native/bridge.cpp')
    $deps=@(Get-ChildItem -LiteralPath "$out/port/engine","$out/port/include/baizhi","$out/port/build",'android/port' -File |
        Where-Object Extension -In '.hpp','.h','.cpp','.inc' | Select-Object -ExpandProperty FullName)
    $deps+=@('android/native/bridge.cpp','android/Build.ps1',"$out/port/data/writing/senses.inc",
             "$out/port/data/writing/boundaries.inc",$ndkCompiler)
    $jobs=@{}
    foreach ($abi in $targets.Keys) {
        $dir="$out/lib/$abi"
        New-Item -ItemType Directory -Path $dir -Force | Out-Null
        if (Test-BaiZhiCurrent "$dir/libbaizhi.so" $deps) {continue}
        Write-Output "Compiling $abi"
        $options=@("--target=$($targets[$abi])$minSdk") + $flags + @('-o',"$out/$abi.so")
        $jobs[$abi]=Start-Process -FilePath $ndkCompiler -ArgumentList $options -WorkingDirectory $PWD.Path -WindowStyle Hidden -PassThru -RedirectStandardError "$out/$abi.log"
    }
    foreach ($job in $jobs.Values) {$job.WaitForExit()}
    foreach ($abi in $jobs.Keys) {
        Get-Content -LiteralPath "$out/$abi.log" -Encoding utf8
        if ($jobs[$abi].ExitCode) {throw "NDK compilation failed for $abi"}
        Move-Item -LiteralPath "$out/$abi.so" -Destination "$out/lib/$abi/libbaizhi.so" -Force
    }
}

function Test-BaiZhiComponents {
    $tests=@('android/tests/t9.cpp','engine/decode.cpp','engine/session.cpp')
    $check="$out/host/check-t9.exe"
    if (!(Test-BaiZhiCurrent $check ($headers + $tests + 'build/trends.inc' + 'build/language.inc' + 'build/topics.inc'))) {
        Invoke-BaiZhiTool $hostCompiler ($hostFlags + $tests + @('-municode','-luser32','-ladvapi32','-o',$check))
    }
    Invoke-BaiZhiTool "./$check" @("$assets/t9.lex","$assets/baizhi.lex")
    Invoke-BaiZhiTool "$jdk/javac.exe" @('--release','8','-encoding','UTF-8','-d',"$out/host",
        "$app/java/im/baizhi/InkRecognizer.java",'android/tests/InkTest.java')
    Invoke-BaiZhiTool "$jdk/java.exe" @('-Dfile.encoding=UTF-8','-cp',"$out/host",'im.baizhi.InkTest',"$assets/ink.bin")
    foreach ($type in 'EditorPause','SentencePreview') {
        Invoke-BaiZhiTool "$jdk/javac.exe" @('--release','8','-encoding','UTF-8','-d',"$out/host",
            "$app/java/im/baizhi/$type.java","android/tests/${type}Test.java")
        Invoke-BaiZhiTool "$jdk/java.exe" @('-Dfile.encoding=UTF-8','-cp',"$out/host","im.baizhi.${type}Test")
    }
    Invoke-BaiZhiTool "$jdk/javac.exe" @('--release','8','-encoding','UTF-8','-cp',$platform,'-d',"$out/host",
        "$app/java/im/baizhi/CodeParser.java","$app/java/im/baizhi/KeyViews.java","$app/java/im/baizhi/ClipShelf.java",
        'android/tests/CodeTest.java','android/tests/ClipShelfTest.java')
    foreach ($test in 'CodeTest','ClipShelfTest') {
        Invoke-BaiZhiTool "$jdk/java.exe" @('-Dfile.encoding=UTF-8','-cp',"$out/host","im.baizhi.$test")
    }
}

function Copy-BaiZhiNotices {
    $files=[ordered]@{
        'LICENSE.txt'='LICENSE'
        'LICENSE.llvm.txt'="$llvm/LICENSE.TXT"
        'LICENSE.rime-ice.txt'='data/LICENSE.rime-ice.txt'
        'LICENSE.unicode.txt'='data/emoji/LICENSE.txt'
        'NOTICE.md'='NOTICE.md'
        'NOTICE-android.md'='android/NOTICE.md'
        'NOTICE.tatoeba.txt'='data/NOTICE.tatoeba.txt'
        'NOTICE-corpora.txt'='data/corpora/NOTICE.txt'
        'NOTICE-extension.txt'='data/corpora/extension-NOTICE.txt'
        'NOTICE-chat.txt'='data/corpora/chat-NOTICE.txt'
        'NOTICE-commerce.txt'='data/corpora/commerce-NOTICE.txt'
        'NOTICE-instruct.txt'='data/corpora/instruct-NOTICE.txt'
        'NOTICE-ndk.txt'="$tools/ndk/NOTICE"
    }
    foreach ($file in $files.Keys) {
        Copy-Item -LiteralPath $files[$file] -Destination "$assets/$file" -Force
    }
    $wubi=(Get-Content -LiteralPath 'data/wubi/AUTHORS' -Raw -Encoding utf8) + [char]10 +
          (Get-Content -LiteralPath 'data/wubi/LICENSE.txt' -Raw -Encoding utf8)
    Set-Content -LiteralPath "$assets/LICENSE.wubi.txt" -Value $wubi -Encoding utf8NoBOM -NoNewline
}

function Protect-BaiZhiApk {
    # The password is encrypted with the current Windows account's DPAPI key.
    # Neither the raw password nor the keystore is included in source or APK.
    $dir='.tools/android-signing'
    $store="$dir/baizhi.p12"
    $password="$dir/password.dpapi"
    New-Item -ItemType Directory -Path $dir -Force | Out-Null
    $existing=Test-Path -LiteralPath $store
    if ($existing -ne (Test-Path -LiteralPath $password)) {
        throw "Incomplete signing key in $dir. Restore the original files to preserve update compatibility."
    }
    if ($existing) {
        $secret=Get-Content -LiteralPath $password -Raw -Encoding ascii | ConvertTo-SecureString
    } else {
        $bytes=[byte[]]::new(32)
        [Security.Cryptography.RandomNumberGenerator]::Fill($bytes)
        $secret=ConvertTo-SecureString ([Convert]::ToBase64String($bytes)) -AsPlainText -Force
    }
    $saved=$env:BAIZHI_LOCAL_STORE_PASS
    try {
        $env:BAIZHI_LOCAL_STORE_PASS=ConvertFrom-SecureString $secret -AsPlainText
        if (!$existing) {
            Write-Output "Creating a local signing key in $dir"
            Invoke-BaiZhiTool "$jdk/keytool.exe" @('-genkeypair','-noprompt','-keystore',$store,'-storetype','PKCS12',
                '-storepass:env','BAIZHI_LOCAL_STORE_PASS','-alias','baizhi','-dname','CN=BaiZhi-Android',
                '-keyalg','RSA','-keysize','3072','-validity','10000')
            ConvertFrom-SecureString $secret | Set-Content -LiteralPath $password -Encoding ascii -NoNewline
        }
        Invoke-BaiZhiTool "$jdk/java.exe" @('-jar',"$sdk/lib/apksigner.jar",'sign','--ks',$store,
            '--ks-key-alias','baizhi','--ks-pass','env:BAIZHI_LOCAL_STORE_PASS','--key-pass','env:BAIZHI_LOCAL_STORE_PASS',
            '--v4-signing-enabled','false','--out',"$out/signed.apk","$out/aligned.apk")
    } finally {
        $env:BAIZHI_LOCAL_STORE_PASS=$saved
        $secret.Dispose()
    }
    Invoke-BaiZhiTool "$jdk/java.exe" @('-jar',"$sdk/lib/apksigner.jar",'verify','--verbose',"$out/signed.apk")
    Invoke-BaiZhiTool "$sdk/zipalign.exe" @('-c','-P','16','4',"$out/signed.apk")
}

function Build-BaiZhiApk {
    $classes="$out/classes"
    $dex="$out/dex"
    $raw="$out/raw.apk"
    New-Item -ItemType Directory -Path "$classes/im/baizhi","$out/gen",$dex -Force | Out-Null
    # javac leaves nested classes behind after a source is renamed.
    Get-ChildItem -LiteralPath "$classes/im/baizhi" -File -Filter '*.class' | Remove-Item -Force
    Invoke-BaiZhiTool "$sdk/aapt2.exe" @('compile','--dir',"$app/res",'-o',"$out/res.zip")
    $link=@('link','-o',$raw,'-I',$platform,'--manifest',"$app/AndroidManifest.xml",
        '--java',"$out/gen",'-A',$assets,"$out/res.zip")
    if ($Preview) {
        # The 0.8.2 / 0.9.0 preview2 releases used a different signing key.
        # Keep their apps and data intact. Only the manifest ID changes.
        $overlay="$out/preview-res/values"
        New-Item -ItemType Directory -Force -Path $overlay | Out-Null
        ('<resources><string name="app_name">白纸输入法 · 试用 {0}</string><string name="subtype">中文 · 白纸试用 {0}</string><string name="code_service">白纸试用 {0} · 短信验证码</string></resources>' -f $version) |
            Set-Content -LiteralPath "$overlay/preview.xml" -Encoding utf8NoBOM
        Invoke-BaiZhiTool "$sdk/aapt2.exe" @('compile','--dir',"$out/preview-res",'-o',"$out/preview-res.zip")
        $link+=@('--rename-manifest-package','im.baizhi.preview3','-R',"$out/preview-res.zip")
    }
    Invoke-BaiZhiTool "$sdk/aapt2.exe" $link
    $sources=@(Get-ChildItem -LiteralPath "$app/java/im/baizhi" -File -Filter '*.java' | Select-Object -ExpandProperty FullName)
    Invoke-BaiZhiTool "$jdk/javac.exe" (@('-encoding','UTF-8','-source','8','-target','8','-bootclasspath',
        "$platform;$sdk/core-lambda-stubs.jar",'-d',$classes,"$out/gen/im/baizhi/R.java") + $sources)
    foreach ($type in 'Home','Keyboard','Bridge') {
        if (!(Test-Path -LiteralPath "$classes/im/baizhi/$type.class")) {throw "Missing Android class im.baizhi.$type"}
    }
    Invoke-BaiZhiTool "$jdk/jar.exe" @('cf',"$out/classes.jar",'-C',$classes,'im/baizhi')
    Invoke-BaiZhiTool "$jdk/java.exe" @('-cp',"$sdk/lib/d8.jar",'com.android.tools.r8.D8','--release',
        '--min-api',$minSdk,'--lib',$platform,'--output',$dex,"$out/classes.jar")
    $update=@('uf',$raw,'-C',$dex,'classes.dex')
    foreach ($abi in $targets.Keys) {$update+=@('-C',$out,"lib/$abi/libbaizhi.so")}
    Invoke-BaiZhiTool "$jdk/jar.exe" $update
    Invoke-BaiZhiTool "$sdk/zipalign.exe" @('-f','-P','16','4',$raw,"$out/aligned.apk")
    Protect-BaiZhiApk
    New-Item -ItemType Directory -Path release -Force | Out-Null
    $variant=if ($Preview) {'-Preview'} else {''}
    $apk="release/BaiZhi-IMC-Android-$version$variant.apk"
    Copy-Item -LiteralPath "$out/signed.apk" -Destination $apk -Force
    Write-Output "APK $apk"
    Write-Output "SHA-256 $((Get-FileHash -LiteralPath $apk).Hash)"
}

if (!$IsWindows) {throw 'This build requires Windows x64.'}
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    if ($FetchTools) {& ./android/FetchTools.ps1}
    $llvm='.tools/llvm-mingw-20261202-ucrt-x86_64'
    $hostCompiler="./$llvm/bin/clang++.exe"
    $hostFlags=@('-std=c++20','-O2','-static','-s','-DNOMINMAX','-DUNICODE','-D_UNICODE',
        '-Iengine','-Iinclude','-Iandroid/native')
    $tools='.tools/android'
    $ndkCompiler="./$tools/ndk/toolchains/llvm/prebuilt/windows-x86_64/bin/clang++.exe"
    $sdk="./$tools/tools"
    $jdk="./$tools/jdk/bin"
    $platform="$tools/platform/android.jar"
    foreach ($tool in $hostCompiler,$ndkCompiler,"$jdk/javac.exe","$sdk/aapt2.exe",$platform) {
        if (!(Test-Path -LiteralPath $tool)) {throw "Missing $tool. Run android/Build.ps1 -FetchTools."}
    }
    if (!(Get-Command node.exe -ErrorAction SilentlyContinue)) {throw 'Install Node.js 20 or newer.'}
    $app='android/app/src/main'
    [xml]$manifest=Get-Content -LiteralPath "$app/AndroidManifest.xml" -Raw -Encoding utf8
    $minSdk=$manifest.manifest.'uses-sdk'.minSdkVersion
    $version=([version]$manifest.manifest.versionName.Split('-')[0]).ToString(3)
    if ($version -ne (& ./tools/Version.ps1)) {throw 'Android and desktop version numbers must agree for a shared build.'}
    $targets=[ordered]@{'arm64-v8a'='aarch64-linux-android'; 'armeabi-v7a'='armv7a-linux-androideabi';
                         'x86_64'='x86_64-linux-android'; 'x86'='i686-linux-android'}
    $out='build/android'
    $assets="$out/assets-v2"
    New-Item -ItemType Directory -Path "$out/host",$assets -Force | Out-Null
    $headers=@(Get-ChildItem -LiteralPath engine,include/baizhi,android/native -File |
        Where-Object Extension -In '.hpp','.h','.inc' | Select-Object -ExpandProperty FullName)
    if ($Test -or $Preview) { & ./tools/Check-Models.ps1 }
    & ./tools/Train.ps1 -ToolBin "$llvm/bin"
    $headers+=@($hostCompiler,'build/terms.inc','data/writing/senses.inc','data/writing/boundaries.inc')
    Build-BaiZhiIndex 'tools/compile.cpp' @('data/lexicon.tsv','engine/predictions.tsv','build/sequence.bin') "$assets/baizhi.lex"
    Build-BaiZhiIndex 'tools/wubi.cpp' @('data/wubi/wubi86.txt') "$assets/wubi.lex"
    Build-BaiZhiIndex 'android/native/t9compile.cpp' @('data/lexicon.tsv','data/trends.tsv','data/topics.tsv') "$assets/t9.lex"
    Build-BaiZhiIndex 'tools/trends.cpp' @('data/trends.tsv',"$assets/baizhi.lex") 'build/trends.inc'
    Invoke-BaiZhiTool node.exe @('android/ink/prepare.js')
    Invoke-BaiZhiTool node.exe @('android/port/generate.js')
    Copy-BaiZhiNotices
    Build-BaiZhiNative
    if ($Test) {Test-BaiZhiComponents}
    if ($NativeOnly) {return}
    Build-BaiZhiApk
} finally {Pop-Location}
