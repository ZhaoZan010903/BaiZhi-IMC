#requires -Version 5.1
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('Install', 'Uninstall')] [string] $Action,
    [switch] $Worker,
    [switch] $UserOnly,
    [switch] $FromSettings
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$system = [Environment]::SystemDirectory
$target = Join-Path ([Environment]::GetFolderPath('ProgramFiles')) 'QingIME'
$x86 = Join-Path $target 'x86'
$stamp = Join-Path $target '.qingime-files'
$product = '白纸输入法'
$version = '0.8.3'
$uninstallKey = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\QingIME'
$hostExe = Join-Path $system 'WindowsPowerShell\v1.0\powershell.exe'
$clsid = '{9DA19392-EF8A-4C09-AABB-F9A3EBCF55DA}'
$tipProfileId = '{4D5A329F-0B9B-4DA7-8BAF-F587C32EA36A}'
# Only these names are ever installed or removed. The marker holds hashes, never paths.
$extras = @('QingProfile.exe', 'LICENSE.llvm.txt', 'LICENSE.rime-ice.txt', 'LICENSE.unicode.txt')
$added070 = @('wubi.lex', 'x86\wubi.lex', 'LICENSE.wubi.txt', 'LICENSE.txt', 'BaiZhiSettings.exe')
$payload = @('QingIME03.dll', 'x86\QingIME03.dll', 'qing.lex', 'x86\qing.lex', 'QingDict.exe') + $extras + $added070
$scripts = @('Setup.ps1', 'Uninstall.cmd')
$files = $payload + $scripts
$oldDlls = @('10C7FE003AF388FA804577291C5FC069D69F95190A6ABFD12BB7DB2936635A15',
             '5FC5A88A2CE8D88AECB0AF622D94B756A1DA7D2550B262BD41044833F6816E7F')
$serverName = 'QingIME03.dll'
$secondDlls = @('E896D0C7C0453624AA95A153ED38AB9EBCD3962C86D4ED5BD86B28C6EA4DEBCC',
                'AE264943572BF909A05DC6D1ACD66D14D930CA7A2DF86575302021C98E35CE8A')
$initial03 = @('5685CAEE6EB7897E6590B67F550DF8BCFD2AD341F778045A99F74FBC39C73F02',
               '436F8F9577F65BFE38C1390299DF9B7DAC845E566FDCD76EDFFA6AD9D0581008')
$patch031 = @('6C351021B3475940F8A92B0A8E748DFA1DC356BDC64B8E97C9459EDF39920433',
              'E0B2279DCE8FC5B9E868FA41E78C94F4514C61DA902C5489695AB1D7B7F54E20')
$patch040 = @('0BA10B7DDD5B94A8D4009E34B13BF380D3114982C40CE0A975A5E16E1D5B74BC',
              '8D3DF24A07DC24D95B87169E63E9AB53F4E401BD51F9588266C3C87ED5A1B986')
$patch050 = @('48309585B66B9544E62C139836489A6428D8DD4EC702CC8065EAB89078A963BA',
              '4EBEF87C39B7E05D206B85695207A966F12FA6F91C6A2D4E0F5E889732381EDF')
$patch060 = @('8A976537AB934CACAE70D00B5B7FA57B7657012F7C47093DC8F8BE1DD2138626',
              'D37B95B3268BA6E757A6D67590A347942B548ACD08DB329C089682486547A801')
$editor060 = '059980E57E55A44F857406561286E073CA18BACFC299728C3213C06DD8582A7B'
$profile060 = 'E2C746A118A322A604269C1D8501DD907C43DA659D712C87576ED4DC2680BC4A'
# SHA-256 of the official 0.7.0 ownership record (CLSID + 16 file hashes).
# Old executables can remain mapped, so pin their hashes for later cleanup.
$stamp070 = '8EB8B283B49CEB52D73DAB008C683C3AECAD2E3DBD760C60CF15E282FB2EE387'
$patch070 = @('E98CA662D7412E8F34A47552EE19434545A8340F2FA0E4B4D90E2E16448A992F',
              '0F9A2685427D778183E6A6F752F154782A18965EF091CAE0CEC3A1BE7C819E06')
$editor070 = 'D3AFAF16D3232A08DC46942306F8D099CE6744B540469797CB912793D7C7588E'
$settings070 = '78C70C7E1507930E1FDAACD4915F1CB790F8BFB385513AD8A9B8FBAC66A5DEA7'
$stamp082 = '260681B74AD06F85879D590D4364DAC33BEAEEABA78B05F38A79D29E559EED44'
$patch082 = @('E43CF1CF859127A130A791D89F93C341C4D856AF401C759FF92245AD5795F6A2',
              '808978F48DC35EE5C60F1DCE9A6F757029D770A7AC7F93177C762A1F22F3AB9F')
$editor082 = '5685AECFE0B8CC41EEB643CA488CBA657119F0E3BE9F099D51F0216D9E342F51'
$settings082 = 'DBC2FCF63E4878C41F464B9CFA7357CE520E9ECC229AAC8BE8E49B8A4E113471'
$stamp081 = 'C265B7CA98AD0071E9D1CD54165AADCB2CBC931E7D142EB633E5B1E15EFF096A'
$patch081 = @('ECDB59B6B9D65C4F4653C05F9D295D226F48ADDBCFFEFA32CE4CEFAC558D8D72',
              '391290D91A1E1F0360746BA4660F232B00ED4C8B0FFFAB28D4DA3BFD06BF84A2')
$editor081 = 'CD8AE3789761BA9C66850DE7E844FFA8F05AB19E68D3C78AAFB744B2F3F1B684'
$settings081 = '3DCCFCF7EC5AD373F75960629B1DD2B4E7C275C08F8A719E1EA613A20F2042A5'
$stamp080 = '8B3BA500F31906049801C53BFA3C15FC31E80E9862D6D41A1A7FA4EE05600AF9'
$patch080 = @('F8AC54482EC32E33A116CDFE8254B8E745DBAE921147A3A5EC0DCDBF98F997FF',
              '2B25868A887B604C8E274723A527921EA2E8107F5E1494CB6F8F15FEEDB63E45')
$editor080 = 'F23B1F3D9689DEAA74EBCCEDFCCA6441FC8A3B22346FB2A349CD64D997E8D55C'
$settings080 = '3EA6AAB58A681AE1AF2EC6F3B19E0E8EADECFB886B52C3A8E88146D133F48079'
$stamp072 = '837BE99CC8582C11D327E116AAFD1129F88F724A6C632583AA9E36A527B070E3'
$patch072 = @('113B64231D183BC99100098DE673EA47A27A0CF118E95E0A4522394383FBC530',
              'D80CA8AE4C567CD7D5D35DB815C8AEDF91BD7EB7E1405D0C740B49A7CDBA1EE7')
$editor072 = '0C36652ED5A2381A748F60D72F98B775C9E270A81AA38AA09D25FB0843C577D0'
$settings072 = 'A239A3D266C78E3A0D01E51CEFF3914882CAD6D0DCA9D8D529182C539811C4A9'
# 0.7.1, reconstructed from the verified release bundle (1c53a4e9...b662cc14).
$stamp071 = 'D19295C4E021C6EAF373AED86D4182319D0B5E76669EA3D67AE4174EE41FEA01'
$patch071 = @('3147F6A1747AE8424170C71CDBF84AC1D0559A4DA12558B5C8A33B03A3483AC7',
              '9CB22F6FB02E3B0278641040FCCF6171BCF300772CE3C97C362B41966D3586C6')
$editor071 = '505EAF730023CF9B1BD90ACD2C5B724BA2684BD3611864E785BE774FF5D22515'
$settings071 = 'EF3408544BF43A0341BB549EA43467E64BD5A4363BCF081043279DCF9F7AC496'
$priorEditor = '6DCE2BE42D02C1BB46D54CA74DA3FDA47258C946DCBD592C32199531A534CDC5'
$codes = @{
    15 = '未能清理旧键盘条目。请在 Windows 语言设置中检查已安装的键盘。'
    14 = '白纸输入法已安装，但当前用户的键盘未启用。请重新运行安装程序修复。'
    13 = '未找到完整的白纸输入法安装或注册记录。'
    12 = '更新失败，部分旧文件或注册信息未能恢复。已保留备份，请勿手动删除。'
    11 = '更新失败，已恢复旧版本。请关闭输入法和个人词库窗口后重试。'
    1 = '操作未完成。请检查文件权限及安装包是否完整。'
    2 = '此安装包需要 x64 Windows 和 64 位 Windows PowerShell。'
    3 = '安装包缺少文件或包含链接。请使用完整解压的本地安装包。'
    4 = '没有取得管理员权限。'
    5 = '安装目录已存在。更新前请先用原版 Uninstall.cmd 卸载。'
    6 = '发现已有注册信息或不属于本安装程序的文件，已停止以保护现有配置。'
    7 = '安装失败，已撤销此次安装。请检查磁盘空间和两个架构的 DLL。'
    8 = '注册信息未能完全撤销。请关闭正在使用输入法的程序后重新运行 Uninstall.cmd。'
    9 = '已取消注册，但部分文件仍在使用。请注销并重新登录，再运行 Uninstall.cmd 清理。'
    10 = '安装记录丢失、文件已修改或路径不安全，未继续卸载。'
}

function Test-Administrator {
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    return ([Security.Principal.WindowsPrincipal]::new($identity)).IsInRole(
        [Security.Principal.WindowsBuiltInRole]::Administrator)
}

function Test-PlainPath([string] $Path, [bool] $Directory) {
    $item = Get-Item -LiteralPath $Path -Force
    return ($item.PSIsContainer -eq $Directory) -and
        (($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -eq 0)
}

function Test-Package {
    foreach ($name in $files) {
        if ($name -in 'x86\qing.lex','x86\wubi.lex') { continue }
        $path = Join-Path $PSScriptRoot $name
        if (!(Test-Path -LiteralPath $path -PathType Leaf) -or
            !(Test-PlainPath $path $false) -or ([IO.FileInfo]::new($path)).Length -eq 0) {
            return $false
        }
    }
    return Test-PlainPath (Join-Path $PSScriptRoot 'x86') $true
}

function Get-DllPath([int] $Bits) {
    if ($Bits -eq 32) { return Join-Path $x86 $serverName }
    return Join-Path $target $serverName
}

# module.cpp writes HKLM\Software\Classes\CLSID in the view of the calling process.
function Get-ComState([int] $Bits) {
    $view = if ($Bits -eq 32) { 'Registry32' } else { 'Registry64' }
    $base = [Microsoft.Win32.RegistryKey]::OpenBaseKey('LocalMachine', $view)
    try {
        $key = $base.OpenSubKey("Software\Classes\CLSID\$clsid")
        if (!$key) {
            # Windows may retain empty TIP parent keys after a clean uninstall.
            $tip = $base.OpenSubKey("Software\Microsoft\CTF\TIP\$clsid\LanguageProfile\0x00000804\$tipProfileId")
            if ($tip) { $tip.Dispose(); return 'Orphan' }
            return 'Absent'
        }
        try {
            $server = $key.OpenSubKey('InprocServer32')
            if (!$server) { return 'Conflict' }
            try {
                if ($server.GetValue('') -eq (Get-DllPath $Bits)) { return 'Owned' }
                return 'Conflict'
            } finally { $server.Dispose() }
        } finally { $key.Dispose() }
    } finally { $base.Dispose() }
}

# For an existing profile, only change its name. Unregistering and recreating
# the same GUID can drop its position in the user's keyboard list.
function Get-ServiceLabels {
    foreach ($view in 'Registry32','Registry64') {
        $base = [Microsoft.Win32.RegistryKey]::OpenBaseKey('LocalMachine', $view)
        try {
            foreach ($field in '','Description') {
                $path = if ($field) {
                    "Software\Microsoft\CTF\TIP\$clsid\LanguageProfile\0x00000804\$tipProfileId"
                } else { "Software\Classes\CLSID\$clsid" }
                $key = $base.OpenSubKey($path)
                if (!$key) { throw 'Missing TSF registration' }
                try {
                    $text = $key.GetValue($field)
                    if ($text -notin @('清简拼音',$product)) { throw 'Unrecognized TSF registration' }
                    @{ View = $view; Path = $path; Field = $field; Text = $text }
                } finally { $key.Dispose() }
            }
        } finally { $base.Dispose() }
    }
}

function Set-ServiceLabels([object[]] $Labels, [switch] $Restore) {
    foreach ($entry in $Labels) {
        $base = [Microsoft.Win32.RegistryKey]::OpenBaseKey('LocalMachine', $entry.View)
        try {
            $key = $base.OpenSubKey($entry.Path, $true)
            if (!$key) { throw 'Missing TSF registration' }
            try {
                $text = if ($Restore) { $entry.Text } else { $product }
                $old = $key.GetValue($entry.Field)
                if ($old -eq $text) { continue }
                if ($old -notin @($product,$entry.Text)) { throw 'TSF registration changed' }
                $key.SetValue($entry.Field, $text, [Microsoft.Win32.RegistryValueKind]::String)
                if ($key.GetValue($entry.Field) -ne $text) { throw 'TSF name not updated' }
            } finally { $key.Dispose() }
        } finally { $base.Dispose() }
    }
}

function Get-UninstallerState {
    $key = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($uninstallKey)
    if (!$key) { return 'Absent' }
    try {
        if ($key.GetValue('ServiceCLSID') -eq $clsid -and $key.GetValue('InstallLocation') -eq $target -and
            $key.SubKeyCount -eq 0) { return 'Owned' }
        return 'Conflict'
    } finally { $key.Dispose() }
}

function Register-Uninstaller {
    $state = Get-UninstallerState
    if ($state -eq 'Conflict') { throw 'Unrelated uninstall entry' }
    $command = '"' + $hostExe + '" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy RemoteSigned -WindowStyle Hidden -File "' +
        (Join-Path $target 'Setup.ps1') + '" -Action Uninstall -FromSettings'
    $bytes = 0L
    foreach ($file in $files) {
        if ($file -notin 'x86\qing.lex','x86\wubi.lex') {
            $bytes += ([IO.FileInfo]::new((Join-Path $target $file))).Length
        }
    }
    $base = [Microsoft.Win32.Registry]::LocalMachine
    $key = $base.CreateSubKey($uninstallKey)
    $previous = @{}
    try {
        $values = [ordered]@{
            ServiceCLSID=$clsid; InstallLocation=$target; DisplayIcon=('"' + (Get-DllPath 64) + '",0')
            UninstallString=$command; EstimatedSize=[int][Math]::Ceiling($bytes / 1KB)
            NoModify=1; NoRepair=1; DisplayName=$product; DisplayVersion=$version
        }
        foreach ($field in $values.Keys) {
            $value = $key.GetValue($field,$null,[Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)
            if ($null -ne $value -and $value -eq $values[$field]) { continue }
            $previous[$field] = if ($null -ne $value) { @{ Value=$value; Kind=$key.GetValueKind($field) } }
            $key.SetValue($field,$values[$field])
        }
    } catch {
        # Preserve an existing entry if updating any one of its values fails.
        try {
            if ($state -eq 'Absent') { $base.DeleteSubKey($uninstallKey,$false) }
            else {
                foreach ($field in $previous.Keys) {
                    $saved = $previous[$field]
                    if ($null -eq $saved) { $key.DeleteValue($field,$false) }
                    else { $key.SetValue($field,$saved.Value,$saved.Kind) }
                }
            }
        } catch {
            $_.Exception.Data['UninstallRollbackFailed'] = $true
            throw
        }
        throw
    } finally { $key.Dispose() }
}

function Remove-Uninstaller {
    $state = Get-UninstallerState
    if ($state -eq 'Conflict') { throw 'Unrelated uninstall entry' }
    if ($state -eq 'Owned') {
        [Microsoft.Win32.Registry]::LocalMachine.DeleteSubKey($uninstallKey,$false)
    }
}

function Test-UICategory([int] $Bits) {
    $view = if ($Bits -eq 32) { 'Registry32' } else { 'Registry64' }
    $base = [Microsoft.Win32.RegistryKey]::OpenBaseKey('LocalMachine', $view)
    try {
        $key = $base.OpenSubKey("Software\Microsoft\CTF\TIP\$clsid\Category\Item\$clsid\{49D2F9CF-1F5E-11D7-A6D3-00065B84435C}")
        if (!$key) { return $false }
        $key.Dispose()
        return $true
    } finally { $base.Dispose() }
}

function Invoke-Registration([int] $Bits, [bool] $Remove, [switch] $TrayOnly, [switch] $UIOnly) {
    $exe = if ($Bits -eq 32) {
        Join-Path ([IO.Path]::GetDirectoryName($system)) 'SysWOW64\regsvr32.exe'
    } else { Join-Path $system 'regsvr32.exe' }
    $dll = Get-DllPath $Bits
    # /n runs only DllInstall, preserving the user's existing keyboard profile.
    $options = if ($UIOnly -and $Remove) { '/u /n /i:ui /s ' }
               elseif ($UIOnly) { '/n /i:ui /s ' }
               elseif ($TrayOnly) { '/u /n /i:tray /s ' }
               elseif ($Remove) { '/u /s ' }
               else { '/s ' }
    $process = Start-Process -FilePath $exe -ArgumentList ($options + '"' + $dll + '"') -WorkingDirectory $system -WindowStyle Hidden -Wait -PassThru
    if ($process.ExitCode -ne 0) { throw "regsvr32 ($Bits) exit $($process.ExitCode)" }
    $state = Get-ComState $Bits
    $expected = if ($Remove -and !$TrayOnly -and !$UIOnly) { 'Absent' } else { 'Owned' }
    if ($state -ne $expected -or (!$Remove -and !(Test-UICategory $Bits))) {
        throw "Unexpected COM state ($Bits)"
    }
}

function Remove-Registration {
    $ok = $true
    foreach ($bits in 64,32) {
        try {
            $state = Get-ComState $bits
            if ($state -eq 'Conflict') { $ok = $false; continue }
            if ($state -ne 'Absent') { Invoke-Registration $bits $true }
        } catch { $ok = $false }
    }
    return $ok
}

function Get-FileDigest([string] $Path) {
    return (Get-FileHash -Algorithm SHA256 -LiteralPath $Path).Hash
}

function Copy-PayloadFile([string] $Name) {
    $dst = Join-Path $target $Name
    if ($Name -in 'x86\qing.lex','x86\wubi.lex') {
        $src = Join-Path $target (Split-Path -Leaf $Name)
        try { New-Item -ItemType HardLink -Path $dst -Target $src | Out-Null }
        catch { [IO.File]::Copy($src,$dst) }
    } else {
        [IO.File]::Copy((Join-Path $PSScriptRoot $Name),$dst)
    }
}

function Test-Installation([switch] $Complete) {
    if (!(Test-PlainPath $target $true) -or !(Test-PlainPath $stamp $false)) { return $false }
    if ((Test-Path -LiteralPath $x86) -and !(Test-PlainPath $x86 $true)) { return $false }
    $record = [IO.File]::ReadAllLines($stamp)
    if ($record.Count -ne ($files.Count + 1) -or $record[0] -ne $clsid) { return $false }
    for ($i = 0; $i -lt $files.Count; $i++) {
        $path = Join-Path $target $files[$i]
        # A previous cleanup may have removed some files before hitting a lock.
        if (!(Test-Path -LiteralPath $path)) {
            if ($Complete) { return $false }
            continue
        }
        if (!(Test-PlainPath $path $false) -or (Get-FileDigest $path) -ne $record[$i+1]) {
            return $false
        }
    }
    return $true
}

function Remove-KnownFiles {
    # Leave the uninstaller and ownership record available if a DLL or mapping is busy.
    foreach ($name in $files + @('.qingime-files')) {
        $path = Join-Path $target $name
        if (Test-Path -LiteralPath $path) {
            if (!(Test-PlainPath $path $false)) { throw 'Unexpected file type' }
            [IO.File]::Delete($path)
        }
    }
    foreach ($dir in $x86,$target) {
        if ([IO.Directory]::Exists($dir) -and (Test-PlainPath $dir $true) -and
            [IO.Directory]::GetFileSystemEntries($dir).Length -eq 0) {
            [IO.Directory]::Delete($dir, $false)
        }
    }
}

# New file name AND class: already active applications can still have the
# original DLL mapped, even when the Program Files name has been replaced.
function Invoke-Legacy([string] $Operation) {
    $clsid = '{B6347F88-3C77-4E61-B56D-15A3BC14B311}'
    $tipProfileId = '{AF69CA18-9991-4B62-B511-72AA0EC88E2E}'
    $serverName = 'QingIME.dll'
    $files = @('QingIME.dll','x86\QingIME.dll','qing.lex','x86\qing.lex','Setup.ps1','Uninstall.cmd')
    if ($Operation -eq 'Check') {
        if (!(Test-Installation)) {return $false}
        foreach ($bits in 32,64) { if ((Get-ComState $bits) -ne 'Owned') {return $false} }
        foreach ($file in $files) {
            if (!(Test-Path -LiteralPath (Join-Path $target $file) -PathType Leaf)) {return $false}
        }
        $old = [IO.File]::ReadAllLines($stamp)
        return (($old[1] -eq $oldDlls[0] -and $old[2] -eq $oldDlls[1]) -or
            ($old[1] -eq $secondDlls[0] -and $old[2] -eq $secondDlls[1])) -and
            ($old[3] -eq (Get-FileDigest (Join-Path $PSScriptRoot 'qing.lex'))) -and ($old[3] -eq $old[4])
    }
    if ($Operation -eq 'Remove') {
        if (!(Remove-Registration)) { throw 'Prior profile still registered' }
    } elseif ($Operation -eq 'Restore') {
        Invoke-Registration 32 $false
        Invoke-Registration 64 $false
    }
}

function Remove-OldImages {
    foreach ($i in 0,1) {
        # A process can still map 0.3.0's .prev when 0.3.1 is upgraded.
        foreach ($suffix in '.prev','.031.prev','.040.prev','.050.prev','.060.prev','.070.prev','.071.prev','.072.prev','.080.prev','.081.prev','.082.prev') {
            $previous = Join-Path $target ($payload[$i] + $suffix)
            $known = if ($suffix -eq '.prev') { $initial03[$i] }
                     elseif ($suffix -eq '.031.prev') { $patch031[$i] }
                     elseif ($suffix -eq '.040.prev') { $patch040[$i] }
                     elseif ($suffix -eq '.050.prev') { $patch050[$i] }
                     elseif ($suffix -eq '.060.prev') { $patch060[$i] }
                     elseif ($suffix -eq '.070.prev') { $patch070[$i] }
                     elseif ($suffix -eq '.071.prev') { $patch071[$i] }
                     elseif ($suffix -eq '.072.prev') { $patch072[$i] }
                     elseif ($suffix -eq '.080.prev') { $patch080[$i] }
                     elseif ($suffix -eq '.081.prev') { $patch081[$i] }
                     else { $patch082[$i] }
            try {
                if ((Test-Path -LiteralPath $previous) -and (Test-PlainPath $previous $false) -and
                    (Get-FileDigest $previous) -eq $known) { [IO.File]::Delete($previous) }
            } catch { } # Leave the old image in place while it is loaded.
        }
        $name = if ($i -eq 0) { 'QingIME.dll' } else { 'x86\QingIME.dll' }
        foreach ($suffix in '','.v01') {
            $path = Join-Path $target ($name + $suffix)
            if ((Test-Path -LiteralPath $path) -and (Test-PlainPath $path $false) -and
                (Get-FileDigest $path) -in @($oldDlls[$i],$secondDlls[$i])) {
                try { [IO.File]::Delete($path) } catch { } # Still mapped by a running application.
            }
        }
    }
    $tools = @{
        'QingDict.exe.prev'=$priorEditor
        'QingDict.exe.060.prev'=$editor060; 'QingProfile.exe.060.prev'=$profile060
        'QingDict.exe.070.prev'=$editor070; 'QingProfile.exe.070.prev'=$profile060
        'BaiZhiSettings.exe.070.prev'=$settings070
        'QingDict.exe.071.prev'=$editor071; 'QingProfile.exe.071.prev'=$profile060
        'BaiZhiSettings.exe.071.prev'=$settings071
        'QingDict.exe.072.prev'=$editor072; 'QingProfile.exe.072.prev'=$profile060
        'BaiZhiSettings.exe.072.prev'=$settings072
        'QingDict.exe.080.prev'=$editor080; 'QingProfile.exe.080.prev'=$profile060
        'BaiZhiSettings.exe.080.prev'=$settings080
        'QingDict.exe.081.prev'=$editor081; 'QingProfile.exe.081.prev'=$profile060
        'BaiZhiSettings.exe.081.prev'=$settings081
        'QingDict.exe.082.prev'=$editor082; 'QingProfile.exe.082.prev'=$profile060
        'BaiZhiSettings.exe.082.prev'=$settings082
    }
    foreach ($file in $tools.Keys) {
        $previous = Join-Path $target $file
        if ((Test-Path -LiteralPath $previous) -and (Test-PlainPath $previous $false) -and
            (Get-FileDigest $previous) -eq $tools[$file]) {
            try { [IO.File]::Delete($previous) } catch { } # The old tool is still open.
        }
    }
}

function Test-ExistingService([string[]] $KnownDlls, [bool] $WithDict, [switch] $WithProfile) {
    # 0.3.0 had no QingDict.exe and a shorter manifest.
    $files = $payload[0..3] + $scripts
    if ($WithDict) { $files = $payload[0..4] + $scripts }
    if ($WithProfile) { $files = $payload[0..8] + $scripts }
    $old = [IO.File]::ReadAllLines($stamp)
    if ($old.Count -ne ($files.Count + 1) -or $old[1] -ne $KnownDlls[0] -or $old[2] -ne $KnownDlls[1]) {
        return $false
    }
    if (!(Test-Installation)) { return $false }
    foreach ($bits in 32,64) { if ((Get-ComState $bits) -ne 'Owned') {return $false} }
    foreach ($name in $files) {
        if (!(Test-Path -LiteralPath (Join-Path $target $name) -PathType Leaf)) { return $false }
    }
    if ($WithProfile) {
        if ($old[5] -ne $editor060 -or $old[6] -ne $profile060) { return $false }
    } elseif ($WithDict -and $old[5] -ne $priorEditor) { return $false }
    return ($old[3] -eq (Get-FileDigest (Join-Path $PSScriptRoot 'qing.lex'))) -and ($old[3] -eq $old[4])
}

function Get-KnownRelease {
    $digest = Get-FileDigest $stamp
    if ($digest -notin $stamp070,$stamp071,$stamp072,$stamp080,$stamp081,$stamp082 -or !(Test-Installation -Complete)) { return $false }
    foreach ($bits in 32,64) { if ((Get-ComState $bits) -ne 'Owned') { return $false } }
    # Both dictionaries are unchanged in 0.8.3. Keep their live mappings and
    # x86 hard links in place. The refreshed phrase table lives in the DLLs.
    $record = [IO.File]::ReadAllLines($stamp)
    foreach ($lex in 'qing.lex','wubi.lex') {
        $source = Get-FileDigest (Join-Path $PSScriptRoot $lex)
        $index = [array]::IndexOf($files,$lex)
        if ($index -lt 0 -or $source -ne $record[$index+1] -or $source -ne $record[$index+2]) { return $false }
    }
    if ($digest -eq $stamp082) { return '082' }
    if ($digest -eq $stamp081) { return '081' }
    if ($digest -eq $stamp080) { return '080' }
    if ($digest -eq $stamp072) { return '072' }
    if ($digest -eq $stamp071) { return '071' }
    return '070'
}

function Update-QingIME {
    if (!(Test-Package)) { return 3 }
    if (!(Test-PlainPath $target $true) -or !(Test-Path -LiteralPath $stamp -PathType Leaf) -or
        !(Test-PlainPath $stamp $false)) { return 6 }
    $priorVersion = Get-KnownRelease
    $from060 = !$priorVersion -and (Test-ExistingService $patch060 $true -WithProfile)
    $withProfile = $from060 -or $priorVersion
    if (!$withProfile -and (Get-UninstallerState) -ne 'Absent') { return 6 }
    $from050 = !$withProfile -and (Test-ExistingService $patch050 $true)
    $from040 = !$withProfile -and !$from050 -and (Test-ExistingService $patch040 $true)
    $hasTray = $from040 -or $from050 -or $withProfile
    $from031 = !$hasTray -and (Test-ExistingService $patch031 $true)
    $patch = $hasTray -or $from031 -or (Test-ExistingService $initial03 $false)
    $add = $added070
    $replace = $scripts + @('.qingime-files')
    if ($priorVersion) {
        $add = @()
        $replace = @($added070 | Where-Object { $_ -notlike '*.lex' }) + $replace
    }
    if ($withProfile) { $replace = $extras + $replace }
    else { $add = $extras + $add }
    if ($from031 -or $hasTray) { $replace = @('QingDict.exe') + $replace }
    else { $add += 'QingDict.exe' }
    $labels = @()
    if ($patch) {
        $labels = @(Get-ServiceLabels)
        $replace = $payload[0..1] + $replace
    } else {
        if (!(Invoke-Legacy 'Check')) { return 6 }
        foreach ($bits in 32,64) { if ((Get-ComState $bits) -ne 'Absent') {return 6} }
        $add = $payload[0..1] + $add
    }
    $changed = @()
    $created = @()
    $attempted = @()
    $unregistering = $false
    $renaming = $false
    try {
        foreach ($file in $add) {
            $dest = Join-Path $target $file
            Copy-PayloadFile $file
            $created += $dest
        }
        $hashes = @($clsid)
        foreach ($file in $files) {
            if ($file -in $replace) { $path = Join-Path $PSScriptRoot $file }
            else { $path = Join-Path $target $file }
            $hashes += Get-FileDigest $path
        }
        foreach ($file in $replace) {
            $dest = Join-Path $target $file
            if ($file -ne '.qingime-files' -and
                (Get-FileDigest $dest) -eq (Get-FileDigest (Join-Path $PSScriptRoot $file))) { continue }
            $backup = if ($priorVersion) { "$dest.$priorVersion.prev" }
                      elseif ($from060) { "$dest.060.prev" }
                      elseif ($from050 -and $file -like '*.dll') { "$dest.050.prev" }
                      elseif ($from040 -and $file -like '*.dll') { "$dest.040.prev" }
                      elseif ($from031 -and $file -like '*.dll') { "$dest.031.prev" }
                      else { "$dest.prev" }
            if ((Test-Path -LiteralPath $backup) -or (Test-Path -LiteralPath "$dest.next")) {throw 'Conflict'}
            if ($file -ne '.qingime-files') { [IO.File]::Copy((Join-Path $PSScriptRoot $file),"$dest.next") }
            else { [IO.File]::WriteAllLines("$dest.next",[string[]]$hashes) }
            $created += "$dest.next"
            [IO.File]::Replace("$dest.next",$dest,$backup)
            $changed = @(@{ Path = $dest; Backup = $backup }) + $changed
        }
        if (!(Test-Installation -Complete)) { throw 'Package verification failed' }
        # 0.4 and later already have the same DLL paths, classes and tray category.
        $renaming = $patch
        foreach ($bits in 32,64) {
            # Skip pre-existing capabilities so rollback can never remove them.
            if ($hasTray -and (Test-UICategory $bits)) { continue }
            $attempted = @($bits) + $attempted
            Invoke-Registration $bits $false -UIOnly:$hasTray
        }
        if ($patch) { Set-ServiceLabels $labels }
        else {
            $unregistering = $true
            Invoke-Legacy 'Remove'
        }
        Register-Uninstaller
    } catch {
        $restored = !$_.Exception.Data.Contains('UninstallRollbackFailed')
        if ($patch) {
            # Undo even a partial registration before replacing the new DLLs.
            foreach ($bits in $attempted) {
                try { Invoke-Registration $bits $true -TrayOnly:(!$hasTray) -UIOnly:$hasTray } catch { $restored = $false }
            }
            if ($renaming) {
                try { Set-ServiceLabels $labels -Restore } catch { $restored = $false }
            }
        } else {
            if ($unregistering) {
                try { Invoke-Legacy 'Restore' } catch { $restored = $false }
            }
            if ($attempted.Count -and !(Remove-Registration)) { $restored = $false }
        }
        foreach ($item in $changed) {
            try { [IO.File]::Replace($item.Backup,$item.Path,($item.Path + '.next')) }
            catch { $restored = $false }
        }
        if (!$restored) { return 12 }
        foreach ($file in $created) {
            if ((Test-Path -LiteralPath $file) -and (Test-PlainPath $file $false)) {
                try { [IO.File]::Delete($file) } catch {}
            }
        }
        return 11
    }
    foreach ($item in $changed) {
        if ($item.Path -notlike '*.dll' -and $item.Path -notlike '*.exe') {
            try { [IO.File]::Delete($item.Backup) } catch { }
        }
    }
    try { Remove-OldImages } catch { }
    return 0
}

function Install-QingIME {
    if (!(Test-Package)) { return 3 }
    $state = Get-UninstallerState
    if ($state -eq 'Conflict') { return 6 }
    if (Test-CurrentPayload) {
        foreach ($bits in 32,64) {
            if (!(Test-UICategory $bits)) { Invoke-Registration $bits $false -UIOnly }
        }
        Register-Uninstaller
        return 0
    }
    if (Test-Path -LiteralPath $target) { return (Update-QingIME) }
    if ($state -eq 'Owned') { return 6 }
    foreach ($bits in 32,64) {
        if ((Get-ComState $bits) -ne 'Absent') { return 6 }
    }
    New-Item -ItemType Directory -Path $target | Out-Null
    $registering = $false
    try {
        New-Item -ItemType Directory -Path $x86 | Out-Null
        $hashes = @($clsid)
        foreach ($name in $files) {
            $dst = Join-Path $target $name
            Copy-PayloadFile $name
            $hashes += Get-FileDigest $dst
        }
        [IO.File]::WriteAllLines($stamp, [string[]] $hashes)
        if (!(Test-Installation -Complete)) { throw 'Package verification failed' }
        $registering = $true
        Invoke-Registration 32 $false
        Invoke-Registration 64 $false
        Register-Uninstaller
        return 0
    } catch {
        if ($registering -and !(Remove-Registration)) { return 8 }
        try { Remove-KnownFiles } catch { return 9 }
        return 7
    }
}

function Uninstall-QingIME {
    if ((Get-UninstallerState) -eq 'Conflict') { return 6 }
    if (!(Test-Path -LiteralPath $target)) {
        foreach ($bits in 32,64) {
            if ((Get-ComState $bits) -ne 'Absent') { return 6 }
        }
        Remove-Uninstaller
        return 0
    }
    try { if (!(Test-Installation)) { return 10 } } catch { return 10 }
    foreach ($bits in 32,64) {
        if ((Get-ComState $bits) -eq 'Conflict') { return 6 }
    }
    try { Remove-OldImages } catch { return 9 }
    if (!(Remove-Registration)) { return 8 }
    try { Remove-KnownFiles } catch { return 9 }
    Remove-Uninstaller
    return 0
}

# Run in the original desktop user's session. InstallLayoutOrTip can report
# success while Windows still lists the old, now unregistered keyboard.
function Remove-LegacyKeyboard([switch] $Uninstall) {
    $old = '0804:{B6347F88-3C77-4E61-B56D-15A3BC14B311}{AF69CA18-9991-4B62-B511-72AA0EC88E2E}'
    $new = "0804:$clsid$tipProfileId"
    $languages = Get-WinUserLanguageList
    $remove = if ($Uninstall) { $new } else { $old }
    $changed = $false
    foreach ($language in $languages) {
        if ($remove -notin $language.InputMethodTips) { continue }
        if (!$Uninstall -and $new -notin $language.InputMethodTips) { throw 'New keyboard is missing' }
        foreach ($tip in @($language.InputMethodTips)) {
            if ($tip -eq $remove) {
                if (!$language.InputMethodTips.Remove($tip)) { throw 'Keyboard could not be removed' }
                $changed = $true
            }
        }
    }
    if (!$changed) { return }
    Set-WinUserLanguageList -LanguageList $languages -Force | Out-Null
    $found = $false
    foreach ($language in (Get-WinUserLanguageList)) {
        if ($remove -in $language.InputMethodTips) { throw 'Keyboard update was not applied' }
        if ($new -in $language.InputMethodTips) { $found = $true }
    }
    if (!$Uninstall -and !$found) { throw 'New keyboard is missing' }
}

function Test-UserKeyboard {
    $id = "0804:$clsid$tipProfileId"
    foreach ($language in (Get-WinUserLanguageList)) {
        if ($id -in $language.InputMethodTips) { return $true }
    }
    return $false
}

function Invoke-UserSetup {
    if ($Action -eq 'Uninstall') {
        foreach ($bits in 32,64) { if ((Get-ComState $bits) -ne 'Absent') { return 13 } }
        try { Remove-LegacyKeyboard -Uninstall } catch { return 15 }
        return 0
    }
    # This phase deliberately uses the machine copy, even if the original
    # archive was unpacked by UAC under another user's credentials.
    try {
        if (!(Test-CurrentPayload) -or (Get-UninstallerState) -ne 'Owned') { return 13 }
        foreach ($label in (Get-ServiceLabels)) { if ($label.Text -ne $product) { return 13 } }
    } catch { return 13 }
    try {
        # An upgrade keeps the original service and profile IDs. Avoid
        # re-adding an existing keyboard or changing its order in Win+Space.
        if (!(Test-UserKeyboard)) {
            $profileTool = Join-Path $target 'QingProfile.exe'
            $result = Start-Process -FilePath $profileTool -ArgumentList '--enable' -WorkingDirectory $target -WindowStyle Hidden -Wait -PassThru
            if ($result.ExitCode -ne 0 -and !(Test-UserKeyboard)) { return 14 }
        }
    } catch { return 14 }
    try { Remove-LegacyKeyboard } catch { return 15 }
    return 0
}

# Re-running the same package can repair the Win+Space list without touching
# files or re-registering the DLLs that applications may already be using.
function Test-CurrentPayload {
    if (!(Test-Path -LiteralPath $stamp -PathType Leaf) -or !(Test-Installation -Complete)) { return $false }
    foreach ($bits in 32,64) { if ((Get-ComState $bits) -ne 'Owned') { return $false } }
    # The installed script has already verified all bytes against its manifest.
    if ($PSScriptRoot -eq $target) { return $true }
    $record = [IO.File]::ReadAllLines($stamp)
    for ($i = 0; $i -lt $files.Count; ++$i) {
        $name = $files[$i]
        $source = if ($name -in 'x86\qing.lex','x86\wubi.lex') { Split-Path -Leaf $name } else { $name }
        if ((Get-FileDigest (Join-Path $PSScriptRoot $source)) -ne $record[$i+1]) { return $false }
    }
    return $true
}

if (($Worker -and $UserOnly) -or ($FromSettings -and ($Worker -or $UserOnly -or $Action -ne 'Uninstall'))) {
    exit 1
}
if (![Environment]::Is64BitProcess -or $env:PROCESSOR_ARCHITECTURE -ne 'AMD64') {
    if (!$Worker) { Write-Host $codes[2] }
    exit 2
}

if ($UserOnly) {
    try { exit (Invoke-UserSetup) } catch { exit 13 }
}

if ($Worker) {
    if (!(Test-Administrator)) { exit 4 }
    try {
        if ($Action -eq 'Install') { exit (Install-QingIME) }
        exit (Uninstall-QingIME)
    } catch { exit 1 }
}

$repair = $false
if ($Action -eq 'Install') {
    if (!(Test-Package)) { Write-Host $codes[3]; exit 3 }
    try { $repair = (Test-CurrentPayload) -and (Test-UICategory 32) -and (Test-UICategory 64) -and (Get-UninstallerState) -eq 'Owned' } catch { $repair = $false }
    if ($repair) {
        Write-Host '白纸输入法已安装。将修复当前用户的键盘列表并移除旧版条目。'
    } else {
        Write-Host "即将在 $target 安装或更新白纸输入法 $version 并注册 32 位和 64 位输入服务。"
        Write-Host '此操作需要管理员权限，保留其他输入法和默认输入设置。'
    }
} elseif (!$FromSettings) {
    Write-Host "即将注销白纸输入法并清理 $target 中由本安装程序创建的文件。"
    Write-Host '此操作需要管理员权限，保留个人词频。请先切换到其他输入法并关闭正在使用白纸输入法的程序。'
}
if (!$FromSettings -and (Read-Host '确认继续请输入 Y，直接回车取消') -ne 'Y') {
    Write-Host '已取消。'
    exit 0
}

if ($repair) {
    $rc = 0
} elseif (Test-Administrator) {
    try {
        if ($Action -eq 'Install') { $rc = Install-QingIME }
        else { $rc = Uninstall-QingIME }
    } catch { $rc = 1 }
} else {
    try {
        $arguments = '-NoLogo -NoProfile -NonInteractive -ExecutionPolicy RemoteSigned -File "' + $PSCommandPath + '" -Action ' + $Action + ' -Worker'
        $process = Start-Process -FilePath $hostExe -ArgumentList $arguments -WorkingDirectory $system -Verb RunAs -Wait -PassThru -WindowStyle Hidden
        $rc = $process.ExitCode
    } catch { $rc = 4 }
}

if ($rc -eq 0) {
    try { $rc = Invoke-UserSetup } catch { $rc = 13 }
}
if ($FromSettings) {
    if ($rc -ne 0 -and $rc -ne 4) {
        Add-Type -AssemblyName System.Windows.Forms
        $reason = if ($codes.ContainsKey($rc)) { $codes[$rc] } else { "卸载未完成，错误码 $rc。" }
        [void][Windows.Forms.MessageBox]::Show($reason,$product,'OK','Warning')
    }
    exit $rc
}
if ($rc -ne 0) {
    if ($codes.ContainsKey($rc)) { Write-Host $codes[$rc] }
    else { Write-Host "操作未完成，错误码 $rc。" }
    exit $rc
}
if ($Action -eq 'Install') {
    Write-Host '白纸输入法已安装。按 Win + 空格切换输入法。'
    Write-Host '已打开的程序可能仍使用旧版，重新打开该程序后即可使用新版。'
    Write-Host '若未出现，请在 Windows 设置的中文（简体，中国）语言选项中添加“白纸输入法”键盘，必要时注销再登录。'
    Write-Host ('可从 Windows 设置的“已安装的应用”卸载，或运行 ' + $target + '\Uninstall.cmd。')
} else {
    Write-Host '白纸输入法已卸载，个人词库和词频已保留。'
}
exit 0
