#requires -Version 5.1
# Check a Windows staging directory, setup EXE, preview ZIP, APK or Android
# assets directory against this source revision. Never run the installer.
# Example: .\tools\Check-DistributionNotices.ps1 -Path $setup,$preview,$apk
[CmdletBinding()]
param([Parameter(Mandatory,Position=0)][string[]]$Path)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$corpora=[ordered]@{
    'LICENSE.txt'='LICENSE'
    'NOTICE.tatoeba.txt'='data/NOTICE.tatoeba.txt'
    'NOTICE-corpora.txt'='data/corpora/NOTICE.txt'
    'NOTICE-extension.txt'='data/corpora/extension-NOTICE.txt'
    'NOTICE-chat.txt'='data/corpora/chat-NOTICE.txt'
    'NOTICE-commerce.txt'='data/corpora/commerce-NOTICE.txt'
    'NOTICE-instruct.txt'='data/corpora/instruct-NOTICE.txt'
}
$parts=foreach($source in $corpora.Values) {
    $text=[IO.File]::ReadAllText((Join-Path $root $source))
    if([string]::IsNullOrWhiteSpace($text)) {throw "Missing notice text in $source"}
    $text
}
$windows=[Text.Encoding]::UTF8.GetBytes(($parts -join "`n`n-----`n"))
$corpora['NOTICE.md']='NOTICE.md'
$corpora['NOTICE-android.md']='android/NOTICE.md'

function Read-BaiZhiSetupNotice([string]$File,[int]$Length) {
    # Resource 201 is an ordered stream of 40-byte headers and LZMS blocks.
    # Derive the license slot from the same file table as the Windows packer.
    $header=[IO.File]::ReadAllText((Join-Path $root 'packaging/gui/bundle.hpp'))
    $names=@([regex]::Matches($header,'\{\s*L"([^"]+)"\s*,\s*(?:true|false)') |
             ForEach-Object { $_.Groups[1].Value })
    $entry=[Array]::IndexOf($names,'LICENSE.txt')
    if($entry -lt 0) {throw 'Windows packer is missing LICENSE.txt'}
    if(-not ('BaiZhi.NoticeResource' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Runtime.InteropServices;
namespace BaiZhi {
public static class NoticeResource {
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode)] static extern IntPtr LoadLibraryEx(string path, IntPtr file, uint flags);
    [DllImport("kernel32.dll")] static extern bool FreeLibrary(IntPtr m);
    [DllImport("kernel32.dll")] static extern IntPtr FindResourceW(IntPtr m, IntPtr name, IntPtr type);
    [DllImport("kernel32.dll")] static extern int SizeofResource(IntPtr m, IntPtr r);
    [DllImport("kernel32.dll")] static extern IntPtr LoadResource(IntPtr m, IntPtr r);
    [DllImport("kernel32.dll")] static extern IntPtr LockResource(IntPtr data);
    [DllImport("cabinet.dll")] static extern bool CreateDecompressor(uint method, IntPtr allocator, out IntPtr codec);
    [DllImport("cabinet.dll")] static extern bool Decompress(IntPtr codec, IntPtr source, UIntPtr size, [Out] byte[] dest, UIntPtr capacity, out UIntPtr written);
    [DllImport("cabinet.dll")] static extern bool CloseDecompressor(IntPtr codec);
    public static byte[] Read(string path, int entry, int count, int expected) {
        // LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE
        IntPtr m=LoadLibraryEx(path,IntPtr.Zero,0x22);
        if(m==IntPtr.Zero) throw new InvalidDataException("Not a Windows resource image");
        try {
            IntPtr r=FindResourceW(m,(IntPtr)201,(IntPtr)10);
            if(r==IntPtr.Zero) throw new InvalidDataException("Missing setup bundle");
            int length=SizeofResource(m,r), at=0;
            IntPtr data=LockResource(LoadResource(m,r));
            if(data==IntPtr.Zero) throw new InvalidDataException("Unreadable bundle");
            byte[] result=new byte[expected];
            for(int i=0;i<count;i++) {
                if(length-at<40) throw new InvalidDataException("Missing bundle header");
                int plain=Marshal.ReadInt32(data,at), packed=Marshal.ReadInt32(data,at+4);
                at+=40;
                if(plain<=0 || packed<=0 || packed>length-at) throw new InvalidDataException("Invalid bundle length");
                if(i==entry) {
                    IntPtr codec;
                    if(plain!=expected || !CreateDecompressor(5,IntPtr.Zero,out codec))
                        throw new InvalidDataException("Wrong license size or missing LZMS support");
                    try {
                        UIntPtr n;
                        if(!Decompress(codec,IntPtr.Add(data,at),(UIntPtr)packed,result,(UIntPtr)plain,out n) ||
                           n.ToUInt64()!=(ulong)expected) throw new InvalidDataException("Corrupt notice");
                        using(var hash=System.Security.Cryptography.SHA256.Create()) {
                            var digest=hash.ComputeHash(result);
                            for(int j=0;j<32;j++) if(digest[j]!=Marshal.ReadByte(data,at-32+j))
                                throw new InvalidDataException("License checksum mismatch");
                        }
                    } finally { CloseDecompressor(codec); }
                }
                at+=packed;
            }
            if(at!=length) throw new InvalidDataException("Unexpected setup contents");
            return result;
        } finally { FreeLibrary(m); }
    }
}
}
'@
    }
    return ,([BaiZhi.NoticeResource]::Read($File,$entry,$names.Count,$Length))
}

Add-Type -AssemblyName System.IO.Compression.FileSystem
foreach($file in $Path) {
    $item=Get-Item -LiteralPath $file
    $archive=$null
    try {
        if($item.PSIsContainer) {
            $android=Test-Path -LiteralPath (Join-Path $item.FullName 'NOTICE-android.md')
        } elseif($item.Extension -in '.apk','.zip') {
            $android=$item.Extension -eq '.apk'
            $archive=[IO.Compression.ZipFile]::OpenRead($item.FullName)
        } elseif($item.Extension -eq '.exe') {
            $android=$false
        } else {throw "Unsupported distribution $file"}
        $names=if($android){$corpora.Keys}else{'LICENSE.txt'}
        foreach($name in $names) {
            if($android) {$expected=[IO.File]::ReadAllBytes((Join-Path $root $corpora[$name]))}
            else {$expected=$windows}
            if($archive) {
                $key=if($android){"assets/$name"}else{$name}
                $entries=@($archive.Entries | Where-Object { $_.FullName -ceq $key })
                if($entries.Count -ne 1 -or $entries[0].Length -ne $expected.Length) {
                    throw "Missing, duplicate or truncated $key in $file"
                }
                $reader=[IO.BinaryReader]::new($entries[0].Open())
                try {$actual=$reader.ReadBytes($expected.Length)} finally {$reader.Dispose()}
            } elseif($item.PSIsContainer) {
                $actual=[IO.File]::ReadAllBytes((Join-Path $item.FullName $name))
            } else {$actual=Read-BaiZhiSetupNotice $item.FullName $expected.Length}
            if([Convert]::ToBase64String($expected) -cne [Convert]::ToBase64String($actual)) {
                throw "Stale or modified $name in $file"
            }
        }
        Write-Output "PASS corpus notices in $file"
    } finally {if($archive){$archive.Dispose()}}
}
