#requires -Version 7.0
# Build an isolated, self-instrumenting test APK. Without -Serial this script
# never invokes adb. Supplying -Serial installs it once and removes it afterwards.
[CmdletBinding()]
param(
    [ValidateNotNullOrEmpty()][string]$Serial,
    [ValidateRange(1,65535)][int]$ServerPort=5074
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'

function Invoke-BaiZhiTestTool([string]$Program,[string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE) {throw "$Program exited with $LASTEXITCODE"}
}

Push-Location -LiteralPath (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
try {
    $build='build/android'
    $tools='.tools/android'
    $sdk="./$tools/tools"
    $jdk="./$tools/jdk/bin"
    $platform="$tools/platform/android.jar"
    $out=Join-Path $PWD.Path "$build/jni-test"
    $apk="$out/BaiZhi-JniTest.apk"
    $abis=@('arm64-v8a','armeabi-v7a','x86_64','x86')
    $required=@("$build/assets-v2/baizhi.lex","$build/assets-v2/wubi.lex","$build/assets-v2/t9.lex")
    foreach ($abi in $abis) { $required+="$build/lib/$abi/libbaizhi.so" }
    foreach ($source in $required) {
        if (!(Test-Path -LiteralPath $source -PathType Leaf)) {
            throw "Missing $source. Run android/Build.ps1 -NativeOnly first."
        }
    }

    New-Item -ItemType Directory -Path "$out/classes" -Force | Out-Null
    Invoke-BaiZhiTestTool "$jdk/javac.exe" @('--release','8','-encoding','UTF-8','-cp',$platform,
        '-d',"$out/classes",'android/app/src/main/java/im/baizhi/Bridge.java','android/tests/jni/BridgeTest.java',
        'android/app/src/main/java/im/baizhi/CodeParser.java','android/tests/CodeTest.java')
    $classes=@(Get-ChildItem -LiteralPath "$out/classes/im/baizhi" -Filter '*.class' -File |
        Where-Object { $_.Name -match '^(Bridge|CodeTest|CodeParser)' } |
        Select-Object -ExpandProperty FullName)
    Invoke-BaiZhiTestTool "$jdk/java.exe" (@('-cp',"$sdk/lib/d8.jar",'com.android.tools.r8.D8',
        '--min-api','26','--lib',$platform,'--output',$out) + $classes)
    Invoke-BaiZhiTestTool "$sdk/aapt2.exe" @('link','-I',$platform,'--manifest',
        'android/tests/jni/AndroidManifest.xml','-A',"$build/assets-v2",'-o',"$out/unsigned.apk")
    $zip=[IO.Compression.ZipFile]::Open("$out/unsigned.apk",'Update')
    try {
        [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip,"$out/classes.dex",'classes.dex') | Out-Null
        foreach ($abi in $abis) {
            $path="lib/$abi/libbaizhi.so"
            $source=Join-Path $PWD.Path "$build/$path"
            [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip,$source,$path) | Out-Null
        }
    } finally {$zip.Dispose()}
    Invoke-BaiZhiTestTool "$sdk/zipalign.exe" @('-P','16','-f','4',"$out/unsigned.apk","$out/aligned.apk")

    # The key is independent of any release or debug signing identity.
    $key=Join-Path $out ("temp-" + [guid]::NewGuid().ToString('N') + ".p12")
    $password=[guid]::NewGuid().ToString('N')
    try {
        Invoke-BaiZhiTestTool "$jdk/keytool.exe" @('-genkeypair','-keystore',$key,'-storetype','PKCS12',
            '-storepass',$password,'-keypass',$password,'-alias','jnitest','-keyalg','RSA','-keysize','2048',
            '-dname','CN=BaiZhi temporary JNI test','-validity','30','-noprompt')
        Invoke-BaiZhiTestTool "$jdk/java.exe" @('-jar',"$sdk/lib/apksigner.jar",'sign','--ks',$key,
            '--ks-pass',"pass:$password",'--v4-signing-enabled','false','--out',$apk,"$out/aligned.apk")
    } finally {
        if (Test-Path -LiteralPath $key -PathType Leaf) {Remove-Item -LiteralPath $key}
    }
    Invoke-BaiZhiTestTool "$jdk/java.exe" @('-jar',"$sdk/lib/apksigner.jar",'verify',$apk)
    Write-Output "Signed test APK: $apk"
    if (!$Serial) {return}

    # Explicitly target a single device. No shell commands run against the IME
    # package. Refuse to replace or uninstall a pre-existing test application.
    $adb="./$tools/adb/adb.exe"
    $target=@('-P',"$ServerPort",'-s',$Serial)
    $package='im.baizhi.jnitest'
    $existing=Invoke-BaiZhiTestTool $adb ($target + @('shell','pm','list','packages',$package))
    if (@($existing) -contains "package:$package") {throw "Test package already present on $Serial"}
    $installed=Invoke-BaiZhiTestTool $adb ($target + @('install','-t',$apk))
    if (($installed -join [Environment]::NewLine) -notmatch '(?m)^Success\s*$') {
        throw "Unable to install test APK: $installed"
    }
    try {
        $report=Invoke-BaiZhiTestTool $adb ($target + @('shell','am','instrument','-w','-r',
            "$package/im.baizhi.BridgeTest"))
        $report | Write-Output
        $text=$report -join [Environment]::NewLine
        if ($text -notmatch 'BAIZHI_JNI_PASS checks=\d+' -or $text -notmatch 'INSTRUMENTATION_CODE:\s*-1') {
            throw "JNI instrumentation failed on $Serial"
        }
    } finally {
        Invoke-BaiZhiTestTool $adb ($target + @('uninstall',$package))
    }
} finally {Pop-Location}
