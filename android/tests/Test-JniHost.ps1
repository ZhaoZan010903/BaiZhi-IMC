#requires -Version 7.0
# Run the real Bridge.java -> JNI -> UTF-16 engine path without an Android
# runtime. The test inputs, Windows mappings and Java file adapters are local.
[CmdletBinding()]
param(
    [string]$Lexicon,
    [string]$CompareLexicon,
    [string]$Assets='build/android/assets-v2',
    [string]$ToolBin='.tools/llvm-mingw-20261202-ucrt-x86_64/bin',
    [string]$ScratchParent='build/android',
    [switch]$Keep
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'

function Invoke-BaiZhiHostTool([string]$Program,[string[]]$Arguments) {
    & $Program @Arguments
    if($LASTEXITCODE) {throw "$Program exited with $LASTEXITCODE"}
}

function Get-BaiZhiTestSlice([string]$Source,[string]$Start,[string]$End) {
    $a=$Source.IndexOf($Start,[StringComparison]::Ordinal)
    $b=$Source.IndexOf($End,[StringComparison]::Ordinal)
    if($a -lt 0 -or $b -le $a){throw "Review instrumentation wrapper at $Start"}
    return $Source.Substring($a,$b-$a)
}

Push-Location -LiteralPath (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$work=$null
$process=[Diagnostics.Process]::GetCurrentProcess()
$priority=$process.PriorityClass
try {
    $process.PriorityClass='BelowNormal'
    $cc=Join-Path $ToolBin 'x86_64-w64-mingw32-clang++.exe'
    $jdk='.tools/android/jdk'
    $hostFiles='android/tests/host'
    $app='android/app/src/main/java/im/baizhi'
    if(!$Lexicon){$Lexicon=Join-Path $Assets 'baizhi.lex'}
    $models=@($Lexicon)
    if($CompareLexicon){$models+=$CompareLexicon}
    foreach($inputFile in $models+@($cc,"$jdk/bin/java.exe","$jdk/bin/javac.exe","$jdk/include/jni.h",
            "$Assets/wubi.lex","$Assets/t9.lex",'build/terms.inc','build/language.inc','build/topics.inc','build/trends.inc')) {
        if(!(Test-Path -LiteralPath $inputFile -PathType Leaf)) {throw "Missing $inputFile. Prepare the Android build assets first."}
    }
    $build=[IO.Path]::GetFullPath('build',$PWD.Path)+'\'
    $parent=[IO.Path]::GetFullPath($ScratchParent,$PWD.Path)
    if(!$parent.StartsWith($build,[StringComparison]::OrdinalIgnoreCase)) {throw 'Use a directory below build for scratch files.'}
    $name='jni-host-'+[guid]::NewGuid().ToString('N')
    $work=(New-Item -Path (Join-Path $parent $name) -ItemType Directory).FullName
    $port=Join-Path $work 'port'
    # Change the input and output roots only, leaving every conversion intact.
    $gen=Get-Content -Raw -LiteralPath 'android/port/generate.js' -Encoding utf8
    $source="const root = path.resolve(__dirname, '../..');"
    $dest="const out = path.join(root, 'build/android/port');"
    if(!$gen.Contains($source) -or !$gen.Contains($dest)) {throw 'Review port generator roots.'}
    $gen.Replace($source,"const root = $(ConvertTo-Json $PWD.Path -Compress);").Replace(
        $dest,"const out = path.join(__dirname, 'port');") | Set-Content -LiteralPath "$work/generate.js" -Encoding utf8
    Invoke-BaiZhiHostTool 'node.exe' @("$work/generate.js")

    $flags=@('-std=c++20','-O1','-DUNICODE','-D_UNICODE','-DNOMINMAX','-DBAIZHI_UTF16','-DBZ_PORTABLE',
        '-D_WIN32_WINNT=0x0A00','-ffunction-sections','-fdata-sections','-I.',"-I$hostFiles",
        "-I$port/engine","-I$port/include",'-Iandroid/port',"-I$jdk/include","-I$jdk/include/win32")
    $objects=@()
    foreach($src in @("$port/engine/decode.cpp","$port/engine/session.cpp",'android/native/bridge.cpp')) {
        $obj=Join-Path $work ((Split-Path -LeafBase $src)+'.o')
        Invoke-BaiZhiHostTool $cc ($flags+@('-c',$src,'-o',$obj))
        $objects+=$obj
    }
    Invoke-BaiZhiHostTool $cc ($objects+@('-shared','-static','-s','-Wl,--gc-sections','-Wl,--threads=1','-o',"$work/baizhi.dll"))

    # Replace only the device Instrumentation wrapper in a temporary file.
    # Keep the same calls, expected values and all BridgeTest method bodies.
    $probe=Get-Content -LiteralPath 'android/tests/jni/BridgeTest.java' -Raw -Encoding utf8
    $fields=Get-BaiZhiTestSlice $probe '    private static final int BACK' '    @Override public void onCreate'
    $cases=Get-BaiZhiTestSlice $probe '            try (Bridge bridge = new Bridge(context, NO_LEARN))' '            report.putString("stream"'
    $tail=$probe.IndexOf('    private void check(', [StringComparison]::Ordinal)
    if($tail -lt 0){throw 'Review BridgeTest assertions.'}
    @"
package im.baizhi;
import android.content.Context;
import java.io.IOException;
import java.util.Arrays;
import static im.baizhi.Bridge.*;
final class BridgeTest {
$fields
    int run(Context fixture) throws IOException {
        context=fixture;
        try {
$cases
            return checks;
        } catch(AssertionError e) {
            throw new AssertionError("BridgeTest phase="+phase+" checks="+checks,e);
        }
    }
$($probe.Substring($tail))
"@ | Set-Content -LiteralPath "$work/BridgeTest.java" -Encoding utf8
    $adapters=@(Get-ChildItem -LiteralPath $hostFiles -Filter '*.java' -File | Select-Object -ExpandProperty FullName)
    Invoke-BaiZhiHostTool "$jdk/bin/javac.exe" (@('-J-Xmx128m','-J-XX:ActiveProcessorCount=1','--release','8',
        '-encoding','UTF-8','-d',"$work/classes","$app/Bridge.java","$work/BridgeTest.java",
        "$app/EditorPause.java",'android/tests/EditorPauseTest.java',"$app/CodeParser.java",'android/tests/CodeTest.java')+$adapters)
    # One native build, separate JVMs and freshly copied assets per dictionary.
    $failures=@()
    for($i=0;$i -lt $models.Count;++$i) {
        $isolated=(New-Item -Path "$work/run-$i" -ItemType Directory).FullName
        $model=(Resolve-Path -LiteralPath $models[$i]).Path
        Write-Output "Testing host JNI with $model"
        try {
            Invoke-BaiZhiHostTool "$jdk/bin/java.exe" @('-Xmx96m','-XX:ActiveProcessorCount=1','-Xcheck:jni',
                '-Dfile.encoding=UTF-8','-Dstdout.encoding=UTF-8','-Dstderr.encoding=UTF-8',
                '-Dsun.stdout.encoding=UTF-8','-Dsun.stderr.encoding=UTF-8',
                "-Djava.library.path=$work",'-cp',"$work/classes",'im.baizhi.HostTest',$isolated,
                $model,(Resolve-Path -LiteralPath $Assets).Path)
        } catch {
            Write-Warning $_.Exception.Message
            $failures+=$model
        }
    }
    if($failures.Count){throw "Host JNI checks failed for $($failures -join ', ')"}
} finally {
    $process.PriorityClass=$priority
    if($work) {
        if($Keep){Write-Output "Kept isolated host test files in $work"}
        elseif([IO.Path]::GetFullPath($work) -eq (Join-Path $parent $name) -and
              $work.StartsWith($build,[StringComparison]::OrdinalIgnoreCase)) {
            Remove-Item -LiteralPath $work -Recurse -Force
        }
    }
    Pop-Location
}
