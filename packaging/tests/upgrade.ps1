#requires -Version 5.1
# Default: simulate an older image beside a real new release. To check the
# recorded release hashes as well, pass -PreviousInstall <copy of installed tree>.
# Only the private fixture is updated. No application or system tool runs.
param([string]$PreviousInstall, [string]$PackageRoot)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if (!$PackageRoot) { $PackageRoot = Join-Path $repo 'release' }
$PackageRoot = (Resolve-Path -LiteralPath $PackageRoot).Path

# Import only declarations and the file transaction. Do not load the entry
# point, registry helpers, elevation, keyboard management or uninstaller.
$source = Join-Path $repo 'packaging\Setup.ps1'
if ((Get-FileHash -LiteralPath $source).Hash -ne (Get-FileHash -LiteralPath (Join-Path $PackageRoot 'Setup.ps1')).Hash) {
    throw 'Staged Setup.ps1 does not match this source tree'
}
$tokens = $errors = $null
$setup = [Management.Automation.Language.Parser]::ParseFile($source, [ref]$tokens, [ref]$errors)
if ($errors.Count) { throw $errors[0] }
$functions = @('Test-PlainPath','Test-Package','Get-FileDigest','Test-Installation',
    'Get-PriorImage','Copy-PayloadFile','Remove-PriorFiles','Remove-KnownFiles','Test-PackageHashes',
    'Test-CurrentPayload','Install-BaiZhi','Uninstall-BaiZhi','Remove-Registration')
$root = (Resolve-Path -LiteralPath (Join-Path $repo 'build')).Path
$programs = Join-Path $root ('test-upgrade-' + [guid]::NewGuid().ToString('N'))
foreach ($statement in $setup.EndBlock.Statements) {
    if ($statement -is [Management.Automation.Language.AssignmentStatementAst]) {
        if ($statement.Left.Extent.Text -eq '$programs') { continue }
    } elseif ($statement -is [Management.Automation.Language.FunctionDefinitionAst]) {
        if ($statement.Name -notin $functions) { continue }
    } else { continue }
    . ([scriptblock]::Create($statement.Extent.Text.Replace('$PSScriptRoot','$PackageRoot')))
}
function Get-ComState([int]$Bits) {
    if ($Bits -eq $mock.Blocked) { return 'Conflict' }
    return $mock.COM[$Bits]
}
function Test-UICategory([int]$Bits) { return [bool]$mock.UI[$Bits] }
function Invoke-Registration([int]$Bits,[bool]$Remove,[switch]$TrayOnly,[switch]$UIOnly) {
    if (!$UIOnly -or $TrayOnly) {
        if ($mock.Migrating) { throw 'A profile would be recreated' }
        $mock.COM[$Bits] = if ($Remove) { 'Absent' } else { 'Owned' }
    }
    $mock.UI[$Bits] = !$Remove
    if (!$Remove -and $mock.BlockUI -eq $Bits) { throw 'Simulated partial category registration' }
}
function Get-UninstallerState([switch]$Legacy) {
    if ($Legacy) { return $mock.Previous }
    return $mock.Installed
}
function Remove-Uninstaller([switch]$Legacy) {
    if ($Legacy) {
        if ($mock.KeepPrevious) { throw 'Previous entry locked' }
        $mock.Previous = 'Absent'
    } else { $mock.Installed = 'Absent' }
}
function Get-ServiceLabels([switch]$Migrate) {
    if (!$Migrate) { throw 'Missing migration data' }
    return @{ Text=$product }
}
function Set-ServiceLabels([object[]]$Labels,[switch]$Restore) {
    $mock.Restored = [bool]$Restore
    foreach ($bits in 32,64) {
        $mock.COM[$bits] = if ($Restore) { 'Prior' } else { 'Owned' }
        if (!$Restore -and $mock.Partial) { throw 'First registry view updated' }
    }
}
function Register-Uninstaller {
    if ($mock.Fail) { throw 'Simulated failure after all files have changed' }
    $mock.Installed = 'Owned'
    $mock.Version = $version
}
function Assert-Upgrade([bool]$Ok,[string]$What) {
    if (!$Ok) { throw "Upgrade test failed: $What" }
}
function Assert-Restored([string]$What) {
    Assert-Upgrade ((Install-BaiZhi) -eq 11 -and $mock.Restored -and (Get-PriorImage) -and
        $mock.COM[32] -eq 'Prior' -and $mock.COM[64] -eq 'Prior' -and $mock.Previous -eq 'Owned' -and
        $mock.Installed -eq 'Absent' -and !(Test-Path -LiteralPath $target)) $What
    $mock.Restored=$false
}
Assert-Upgrade (Test-Package) 'missing staged files'
$mock = @{ Fail=$false; Restored=$false; Version='0.8.3'; UI=@{}; BlockUI=0; Blocked=0
           COM=@{32='Prior';64='Prior'}; Previous='Owned'; Installed='Absent'; Migrating=$true
           Partial=$false; KeepPrevious=$false }
$oldStamp = Join-Path $priorTarget '.qingime-files'
New-Item -ItemType Directory -Path (Join-Path $priorTarget 'x86') | Out-Null
try {
    if ($PreviousInstall) {
        $PreviousInstall=(Resolve-Path -LiteralPath $PreviousInstall).Path
        foreach ($name in $priorFiles + @('.qingime-files')) {
            [IO.File]::Copy((Join-Path $PreviousInstall $name),(Join-Path $priorTarget $name))
        }
    } else {
        $hashes = @($clsid)
        foreach ($name in $priorFiles) {
            $path = Join-Path $priorTarget $name
            [IO.File]::WriteAllText($path,"old $name")
            $hashes += Get-FileDigest $path
        }
        [IO.File]::WriteAllLines($oldStamp,[string[]]$hashes)
        $priorImages[(Get-FileDigest $oldStamp)]='083'
    }
    $prior = (Get-PriorImage).Id
    Assert-Upgrade ($prior -in '070','071','072','080','081','082','083') 'prior release and lexicons'
    $editor = Join-Path $priorTarget 'QingDict.exe'
    $saved = [IO.File]::ReadAllBytes($editor)
    [IO.File]::WriteAllText($editor,'changed')
    Assert-Upgrade ((Install-BaiZhi) -eq 6) 'modified file was accepted'
    $original = [IO.File]::ReadAllLines($oldStamp)
    $modified = $original.Clone()
    $modified[5] = Get-FileDigest $editor
    [IO.File]::WriteAllLines($oldStamp,$modified)
    Assert-Upgrade ((Install-BaiZhi) -eq 6) 'unrecognized ownership record was accepted'
    [IO.File]::WriteAllLines($oldStamp,$original)
    [IO.File]::WriteAllBytes($editor,$saved)
    $mock.Blocked = 32
    Assert-Upgrade ((Install-BaiZhi) -eq 6) 'conflicting COM registration'
    $mock.Blocked = 0
    New-Item -ItemType Directory -Path $target | Out-Null
    Assert-Upgrade ((Install-BaiZhi) -eq 6) 'unrecognized target directory'
    [IO.Directory]::Delete($target,$false)
    $mock.Partial=$true
    Assert-Restored 'partial COM update'
    $mock.Partial=$false
    $mock.BlockUI = 64
    Assert-Restored 'partial UI registration'
    Assert-Upgrade ($mock.UI.Count -eq 2 -and !$mock.UI[32] -and !$mock.UI[64]) 'partial UI rollback'
    $mock.BlockUI = 0
    $mock.UI[32] = $true
    $mock.Fail = $true
    Assert-Restored 'new uninstaller rollback'
    Assert-Upgrade ($mock.UI[32] -and !$mock.UI[64]) 'pre-existing UI registration changed on rollback'
    $mock.UI[32] = $false
    $mock.Fail = $false
    $mock.KeepPrevious=$true
    Assert-Restored 'old uninstaller rollback'
    $mock.KeepPrevious=$false
    $marker = Join-Path $priorTarget 'unrelated'
    [IO.File]::WriteAllText($marker,'preserve')
    $lock = [IO.File]::OpenRead((Join-Path $priorTarget 'qing.lex'))
    try { Assert-Upgrade ((Install-BaiZhi) -eq 0) 'upgrade while dictionary is mapped' }
    finally { $lock.Dispose() }
    Assert-Upgrade ($mock.Version -eq (& (Join-Path $repo 'tools\Version.ps1')) -and (Test-CurrentPayload)) 'all installed hashes'
    Assert-Upgrade ($mock.Previous -eq 'Absent' -and $mock.Installed -eq 'Owned') 'uninstall entries'
    Assert-Upgrade ($mock.UI[32] -and $mock.UI[64]) 'missing UI registration'
    $mock.UI[64] = $false
    Assert-Upgrade ((Install-BaiZhi) -eq 0 -and (Test-CurrentPayload) -and $mock.UI[64]) 'same-version repair'
    Assert-Upgrade ([IO.File]::ReadAllText($marker) -eq 'preserve') 'unrelated file deleted'
    Assert-Upgrade (!(Test-Path -LiteralPath $oldStamp)) 'old files retained after unlocking'
    $mock.Migrating=$false
    Assert-Upgrade ((Uninstall-BaiZhi) -eq 0 -and !(Test-Path -LiteralPath $target)) 'uninstall'
    # Simulate the final locked file surviving an uninstall as well as
    # the original migration. No registered owner remains in either view.
    [IO.File]::WriteAllLines($oldStamp,$original)
    [IO.File]::WriteAllText($editor,'unexpected')
    Assert-Upgrade ((Install-BaiZhi) -eq 6 -and !(Test-Path -LiteralPath $target)) 'tampered residue'
    [IO.File]::WriteAllBytes($editor,$saved)
    $mock.BlockUI=64
    Assert-Upgrade ((Install-BaiZhi) -eq 7 -and !(Test-Path -LiteralPath $target)) 'rollback fresh install'
    $mock.BlockUI=0
    Assert-Upgrade ((Install-BaiZhi) -eq 0 -and (Test-CurrentPayload)) 'fresh install'
    Assert-Upgrade (!(Test-Path -LiteralPath $oldStamp) -and !(Test-Path -LiteralPath $editor)) 'verified residue cleanup'
    Assert-Upgrade ([IO.File]::ReadAllText($marker) -eq 'preserve') 'unrelated residue deleted'
    Assert-Upgrade ((Uninstall-BaiZhi) -eq 0 -and !(Test-Path -LiteralPath $target)) 'repeat uninstall'
    Write-Output "PASS isolated $prior migration, ownership, rollback, locking, repair, uninstall and fresh install"
} finally {
    $resolved = (Resolve-Path -LiteralPath $programs).Path
    if ((Split-Path -Parent $resolved) -ne $root -or (Split-Path -Leaf $resolved) -notmatch '^test-upgrade-[0-9a-f]{32}$') {
        throw 'Unexpected test fixture path'
    }
    Remove-Item -LiteralPath $resolved -Recurse -Force
}
