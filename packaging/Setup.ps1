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
$programs = [Environment]::GetFolderPath('ProgramFiles')
$target = Join-Path $programs 'BaiZhi-IMC'
$x86 = Join-Path $target 'x86'
$stamp = Join-Path $target '.baizhi-imc-files'
$product = '白纸输入法'
$version = '0.9.1'
$uninstallRoot = 'Software\Microsoft\Windows\CurrentVersion\Uninstall'
$uninstallKey = "$uninstallRoot\BaiZhi-IMC"
$hostExe = Join-Path $system 'WindowsPowerShell\v1.0\powershell.exe'
$clsid = '{9DA19392-EF8A-4C09-AABB-F9A3EBCF55DA}'
$tipProfileId = '{4D5A329F-0B9B-4DA7-8BAF-F587C32EA36A}'
$serverName = 'BaiZhi-IMC.dll'
$scripts = @('Setup.ps1','Uninstall.cmd')
$licenses = @('LICENSE.llvm.txt','LICENSE.rime-ice.txt','LICENSE.unicode.txt')
$wubi = @('wubi.lex','x86\wubi.lex','LICENSE.wubi.txt','LICENSE.txt')
$files = @($serverName,"x86\$serverName",'baizhi.lex','x86\baizhi.lex','BaiZhi-IMC-Dict.exe',
    'BaiZhi-IMC-Profile.exe') + $licenses + $wubi + @('BaiZhi-IMC-Settings.exe') + $scripts

# Read-only identities for releases before the move to BaiZhi-IMC. File order
# matters. Post-0.6 records pin the entire manifest, including the two scripts.
$priorTarget = Join-Path $programs 'QingIME'
$priorKey = "$uninstallRoot\QingIME"
$priorFiles = @('QingIME03.dll','x86\QingIME03.dll','qing.lex','x86\qing.lex','QingDict.exe',
    'QingProfile.exe') + $licenses + $wubi + @('BaiZhiSettings.exe') + $scripts
$priorLexicon = '735A2EB350FB9640B28E31E8C23E4C0F7279C0F1AEBDD189D324DFB44E367194'
$priorImages = @{
    '8EB8B283B49CEB52D73DAB008C683C3AECAD2E3DBD760C60CF15E282FB2EE387'='070'
    'D19295C4E021C6EAF373AED86D4182319D0B5E76669EA3D67AE4174EE41FEA01'='071'
    '837BE99CC8582C11D327E116AAFD1129F88F724A6C632583AA9E36A527B070E3'='072'
    '8B3BA500F31906049801C53BFA3C15FC31E80E9862D6D41A1A7FA4EE05600AF9'='080'
    'C265B7CA98AD0071E9D1CD54165AADCB2CBC931E7D142EB633E5B1E15EFF096A'='081'
    '260681B74AD06F85879D590D4364DAC33BEAEEABA78B05F38A79D29E559EED44'='082'
    '6E0090E06A5C7D93E39A58396571ACE2FD0783CED09E8F13F5FEA49E0ADF975E'='083'
}
$oldDlls = @('10C7FE003AF388FA804577291C5FC069D69F95190A6ABFD12BB7DB2936635A15',
             '5FC5A88A2CE8D88AECB0AF622D94B756A1DA7D2550B262BD41044833F6816E7F')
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
        if ($name -in 'x86\baizhi.lex','x86\wubi.lex') { continue }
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
                if ($target -ne $priorTarget -and
                    $server.GetValue('') -eq (Join-Path $priorTarget $priorFiles[[int]($Bits -eq 32)])) { return 'Prior' }
                return 'Conflict'
            } finally { $server.Dispose() }
        } finally { $key.Dispose() }
    } finally { $base.Dispose() }
}

# Keep both GUIDs and the existing keyboard order. Snapshot all values before
# the first write so a partial 32/64-bit transition can be rolled back in place.
function Get-ServiceLabels([switch] $Migrate) {
    $com = "Software\Classes\CLSID\$clsid"
    $tip = "Software\Microsoft\CTF\TIP\$clsid\LanguageProfile\0x00000804\$tipProfileId"
    foreach ($view in 'Registry32','Registry64') {
        $base = [Microsoft.Win32.RegistryKey]::OpenBaseKey('LocalMachine', $view)
        try {
            $fields = @(@{Path=$com; Field=''},@{Path=$tip; Field='Description'})
            if ($Migrate) {
                $fields += @{Path="$com\InprocServer32"; Field=''}
                $fields += @{Path=$tip; Field='IconFile'}
            }
            foreach ($field in $fields) {
                $key = $base.OpenSubKey($field.Path)
                if (!$key) { throw 'Missing TSF registration' }
                try {
                    $text = $key.GetValue($field.Field,$null,[Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)
                    $next = $product
                    if ($field.Field -eq 'IconFile' -or $field.Path -eq "$com\InprocServer32") {
                        # Some Windows versions share the icon between both views.
                        if ($field.Field -eq 'IconFile' -and !$text) { continue }
                        if ($text -eq (Join-Path $priorTarget $priorFiles[0])) { $next = Get-DllPath 64 }
                        elseif ($text -eq (Join-Path $priorTarget $priorFiles[1])) { $next = Get-DllPath 32 }
                        elseif ($field.Field -eq 'IconFile') { continue } # User-selected icon.
                        else { throw 'Unrecognized COM server' }
                    } elseif ($text -notin @('清简拼音',$product)) { throw 'Unrecognized TSF registration' }
                    @{ View=$view; Path=$field.Path; Field=$field.Field; Text=$text; Next=$next
                       Kind=$key.GetValueKind($field.Field) }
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
                $text = if ($Restore) { $entry.Text } else { $entry.Next }
                $old = $key.GetValue($entry.Field,$null,[Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)
                if ($old -eq $text) { continue }
                if ($old -notin @($entry.Next,$entry.Text)) { throw 'TSF registration changed' }
                $key.SetValue($entry.Field,$text,$entry.Kind)
                if ($key.GetValue($entry.Field) -ne $text) { throw 'TSF update failed' }
            } finally { $key.Dispose() }
        } finally { $base.Dispose() }
    }
}

function Get-UninstallerState([switch] $Legacy) {
    if ($Legacy) { $uninstallKey = $priorKey; $target = $priorTarget }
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
        if ($file -notin 'x86\baizhi.lex','x86\wubi.lex') {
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

function Remove-Uninstaller([switch] $Legacy) {
    if ($Legacy) { $uninstallKey = $priorKey; $target = $priorTarget }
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

function Invoke-Registration([int] $Bits, [bool] $Remove, [switch] $TrayOnly, [switch] $UIOnly,
                             [switch] $FirstGeneration) {
    $exe = if ($Bits -eq 32) {
        Join-Path ([IO.Path]::GetDirectoryName($system)) 'SysWOW64\regsvr32.exe'
    } else { Join-Path $system 'regsvr32.exe' }
    $dll = Get-DllPath $Bits
    # /n runs only DllInstall, preserving the user's existing keyboard profile.
    $options = if ($UIOnly -and $Remove) { '/u /n /i:ui /s ' }
               elseif ($UIOnly) { '/n /i:ui /s ' }
               elseif ($TrayOnly -and $Remove) { '/u /n /i:tray /s ' }
               elseif ($TrayOnly) { '/n /i:tray /s ' }
               elseif ($Remove) { '/u /s ' }
               else { '/s ' }
    $process = Start-Process -FilePath $exe -ArgumentList ($options + '"' + $dll + '"') -WorkingDirectory $system -WindowStyle Hidden -Wait -PassThru
    if ($process.ExitCode -ne 0) { throw "regsvr32 ($Bits) exit $($process.ExitCode)" }
    $state = Get-ComState $Bits
    $expected = if ($Remove -and !$TrayOnly -and !$UIOnly) { 'Absent' } else { 'Owned' }
    if ($state -ne $expected -or (!$Remove -and !$FirstGeneration -and !(Test-UICategory $Bits))) {
        throw "Unexpected COM state ($Bits)"
    }
}

function Remove-Registration {
    $ok = $true
    foreach ($bits in 64,32) {
        try {
            $state = Get-ComState $bits
            if ($state -in 'Conflict','Prior') { $ok = $false; continue }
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
    if ($Name -in 'x86\baizhi.lex','x86\wubi.lex') {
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
    foreach ($name in $files + @((Split-Path -Leaf $stamp))) {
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

# 0.1-0.2 used their own class and profile. Only for those versions does
# migration require invoking the original verified server to remove the old ID.
function Invoke-FirstGeneration([bool] $Restore) {
    $target = $priorTarget
    $x86 = Join-Path $target 'x86'
    $clsid = '{B6347F88-3C77-4E61-B56D-15A3BC14B311}'
    $tipProfileId = '{AF69CA18-9991-4B62-B511-72AA0EC88E2E}'
    $serverName = 'QingIME.dll'
    if ($Restore) {
        Invoke-Registration 32 $false -FirstGeneration
        Invoke-Registration 64 $false -FirstGeneration
    } elseif (!(Remove-Registration)) { throw 'Prior profile still registered' }
}

function Get-PriorImage([switch] $Cleanup) {
    $target = $priorTarget
    $x86 = Join-Path $target 'x86'
    $stamp = Join-Path $target '.qingime-files'
    if (!(Test-Path -LiteralPath $target)) { return $null }
    if (!(Test-PlainPath $target $true)) { throw 'Unexpected old directory' }
    if (!(Test-Path -LiteralPath $stamp -PathType Leaf)) { return $null }
    if (!(Test-PlainPath $stamp $false)) { throw 'Unexpected old manifest' }
    $files = $priorFiles
    $id = $priorImages[(Get-FileDigest $stamp)]
    if (!$id) {
        # Before 0.7 only the executable and dictionary hashes were recorded
        # separately. Never authorize a later cleanup from a partial image.
        if ($Cleanup) { return $null }
        $record = [IO.File]::ReadAllLines($stamp)
        if ($record.Count -lt 7 -or $record[3] -ne $priorLexicon -or $record[4] -ne $priorLexicon) {
            throw 'Unknown old dictionary'
        }
        foreach ($entry in @{'010'=$oldDlls; '020'=$secondDlls; '030'=$initial03; '031'=$patch031;
                              '040'=$patch040; '050'=$patch050; '060'=$patch060}.GetEnumerator()) {
            if ($record[1] -eq $entry.Value[0] -and $record[2] -eq $entry.Value[1]) { $id=$entry.Key; break }
        }
        if (!$id) { throw 'Unknown old image' }
        if ($id -in '010','020') {
            $clsid = '{B6347F88-3C77-4E61-B56D-15A3BC14B311}'
            $tipProfileId = '{AF69CA18-9991-4B62-B511-72AA0EC88E2E}'
            $serverName = 'QingIME.dll'
            $files = @('QingIME.dll','x86\QingIME.dll') + $priorFiles[2..3] + $scripts
            foreach ($bits in 32,64) {
                if ((Get-ComState $bits) -ne 'Owned') { throw 'First generation conflict' }
            }
        } elseif ($id -eq '030') {
            $files = $priorFiles[0..3] + $scripts
        } elseif ($id -eq '060') {
            if ($record[5] -ne $editor060 -or $record[6] -ne $profile060) { throw 'Unknown tools' }
            $files = $priorFiles[0..8] + $scripts
        } else {
            if ($record[5] -ne $priorEditor) { throw 'Unknown editor' }
            $files = $priorFiles[0..4] + $scripts
        }
    }
    if (!(Test-Installation -Complete:(!$Cleanup))) { throw 'Damaged previous installation' }
    return @{ Id=$id; Files=$files; Stamp=$stamp }
}

function Remove-PriorFiles($Image) {
    if (!$Image) { return }
    # Never follow a changed path or remove unrelated files. A mapped old DLL
    # can stay locked until logout. Leave its manifest for a verified retry.
    $target = $priorTarget
    $x86 = Join-Path $target 'x86'
    $stamp = $Image.Stamp
    $files = $Image.Files
    if ($Image.Id -in '010','020') { $clsid = '{B6347F88-3C77-4E61-B56D-15A3BC14B311}' }
    if ((Test-Installation) -and (Get-UninstallerState -Legacy) -eq 'Absent') { Remove-KnownFiles }
}

function Test-PackageHashes {
    if (!(Test-Installation -Complete)) { return $false }
    if ($PSScriptRoot -eq $target) { return $true }
    $record = [IO.File]::ReadAllLines($stamp)
    for ($i = 0; $i -lt $files.Count; ++$i) {
        $name = $files[$i]
        $source = if ($name -in 'x86\baizhi.lex','x86\wubi.lex') { Split-Path -Leaf $name } else { $name }
        if ((Get-FileDigest (Join-Path $PSScriptRoot $source)) -ne $record[$i+1]) { return $false }
    }
    return $true
}

function Test-CurrentPayload {
    if (!(Test-Path -LiteralPath $stamp -PathType Leaf) -or !(Test-PackageHashes)) { return $false }
    foreach ($bits in 32,64) { if ((Get-ComState $bits) -ne 'Owned') { return $false } }
    return $true
}

function Install-BaiZhi {
    if (!(Test-Package)) { return 3 }
    $state = Get-UninstallerState
    if ($state -eq 'Conflict') { return 6 }
    if (Test-CurrentPayload) {
        foreach ($bits in 32,64) {
            if (!(Test-UICategory $bits)) { Invoke-Registration $bits $false -UIOnly }
        }
        Register-Uninstaller
        try { Remove-PriorFiles (Get-PriorImage -Cleanup) } catch {}
        return 0
    }
    if ((Test-Path -LiteralPath $target) -or $state -ne 'Absent') { return 6 }
    try {
        $previousState = Get-UninstallerState -Legacy
        # A locked old library may outlive both a successful migration and a
        # later uninstall. Only a pinned manifest with no registered owners
        # can be treated as residue. Validate every remaining file as usual.
        $residue = $null
        if ($previousState -eq 'Absent' -and (Get-ComState 32) -eq 'Absent' -and (Get-ComState 64) -eq 'Absent') {
            $residue = Get-PriorImage -Cleanup
        }
        $prior = if (!$residue) { Get-PriorImage }
        $first = $prior -and $prior.Id -in '010','020'
        $migrate = $prior -and !$first
        $needTray = $migrate -and $prior.Id -in '030','031'
        if ($previousState -eq 'Conflict' -or (!$prior -and $previousState -ne 'Absent')) { return 6 }
        $expected = if ($migrate) { 'Prior' } else { 'Absent' }
        foreach ($bits in 32,64) { if ((Get-ComState $bits) -ne $expected) { return 6 } }
        if ($migrate) { $labels = @(Get-ServiceLabels -Migrate) }
    } catch { return 6 }

    # Install into a new directory first. No copy can replace the old DLLs,
    # and the old uninstall entry is removed only after the final commit.
    New-Item -ItemType Directory -Path $target | Out-Null
    $changing = $removed = $registered = $false
    $attempted = @()
    try {
        New-Item -ItemType Directory -Path $x86 | Out-Null
        $hashes = @($clsid)
        foreach ($name in $files) {
            Copy-PayloadFile $name
            $hashes += Get-FileDigest (Join-Path $target $name)
        }
        [IO.File]::WriteAllLines($stamp,[string[]]$hashes)
        if (!(Test-PackageHashes)) { throw 'Package verification failed' }
        $changing = $true
        if ($migrate) { Set-ServiceLabels $labels }
        foreach ($bits in 32,64) {
            if ($migrate -and !$needTray -and (Test-UICategory $bits)) { continue }
            $attempted = @($bits) + $attempted
            Invoke-Registration $bits $false -TrayOnly:$needTray -UIOnly:($migrate -and !$needTray)
        }
        foreach ($bits in 32,64) { if ((Get-ComState $bits) -ne 'Owned') { throw 'Bad server path' } }
        if ($first) {
            $removed = $true
            Invoke-FirstGeneration $false
        }
        Register-Uninstaller
        $registered = $true
        if ($previousState -eq 'Owned') { Remove-Uninstaller -Legacy }
    } catch {
        $ok = !$_.Exception.Data.Contains('UninstallRollbackFailed')
        if ($registered) { try { Remove-Uninstaller } catch { $ok = $false } }
        if ($changing -and $migrate) {
            foreach ($bits in $attempted) {
                try { Invoke-Registration $bits $true -TrayOnly:$needTray -UIOnly:(!$needTray) }
                catch { $ok = $false }
            }
            try { Set-ServiceLabels $labels -Restore } catch { $ok = $false }
        } elseif ($changing) {
            if ($removed) { try { Invoke-FirstGeneration $true } catch { $ok = $false } }
            if (!(Remove-Registration)) { $ok = $false }
        }
        if (!$ok) { if ($prior) { return 12 }; return 8 }
        try { Remove-KnownFiles } catch { return 9 }
        if ($prior) { return 11 }
        return 7
    }
    try { Remove-PriorFiles $prior; Remove-PriorFiles $residue } catch {}
    return 0
}

function Uninstall-BaiZhi {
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
        if ((Get-ComState $bits) -in 'Conflict','Prior') { return 6 }
    }
    try { Remove-PriorFiles (Get-PriorImage -Cleanup) } catch {}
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
            $profileTool = Join-Path $target 'BaiZhi-IMC-Profile.exe'
            $result = Start-Process -FilePath $profileTool -ArgumentList '--enable' -WorkingDirectory $target -WindowStyle Hidden -Wait -PassThru
            if ($result.ExitCode -ne 0 -and !(Test-UserKeyboard)) { return 14 }
        }
    } catch { return 14 }
    try { Remove-LegacyKeyboard } catch { return 15 }
    return 0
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
        if ($Action -eq 'Install') { exit (Install-BaiZhi) }
        exit (Uninstall-BaiZhi)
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
        if ($Action -eq 'Install') { $rc = Install-BaiZhi }
        else { $rc = Uninstall-BaiZhi }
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
