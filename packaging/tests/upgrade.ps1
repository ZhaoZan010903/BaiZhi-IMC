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
    'Remove-OldImages','Test-ExistingService','Get-KnownRelease','Update-QingIME',
    'Test-CurrentPayload','Install-QingIME')
foreach ($statement in $setup.EndBlock.Statements) {
    if ($statement -is [Management.Automation.Language.AssignmentStatementAst]) {
        if ($statement.Left.Extent.Text -in '$target','$x86','$stamp') { continue }
    } elseif ($statement -is [Management.Automation.Language.FunctionDefinitionAst]) {
        if ($statement.Name -notin $functions) { continue }
    } else { continue }
    . ([scriptblock]::Create($statement.Extent.Text.Replace('$PSScriptRoot','$PackageRoot')))
}
function Get-ComState([int]$Bits) { if ($Bits -eq $blocked) { return 'Conflict' }; return 'Owned' }
function Test-UICategory([int]$Bits) { return [bool]$mock.UI[$Bits] }
function Invoke-Registration([int]$Bits,[bool]$Remove,[switch]$TrayOnly,[switch]$UIOnly) {
    if (!$UIOnly -or $TrayOnly) { throw 'A profile would be recreated' }
    $mock.UI[$Bits] = !$Remove
    if (!$Remove -and $mock.BlockUI -eq $Bits) { throw 'Simulated partial category registration' }
}
function Get-UninstallerState { return 'Owned' }
function Get-ServiceLabels { return @{ Text=$product } }
function Set-ServiceLabels([object[]]$Labels,[switch]$Restore) { $mock.Restored = [bool]$Restore }
function Register-Uninstaller {
    if ($mock.Fail) { throw 'Simulated failure after all files have changed' }
    $mock.Version = $version
}
function Assert-Upgrade([bool]$Ok,[string]$What) {
    if (!$Ok) { throw "Upgrade test failed: $What" }
}

Assert-Upgrade (Test-Package) 'missing staged files'
$root = (Resolve-Path -LiteralPath (Join-Path $repo 'build')).Path
$target = Join-Path $root ('test-upgrade-' + [guid]::NewGuid().ToString('N'))
$x86 = Join-Path $target 'x86'
$stamp = Join-Path $target '.qingime-files'
$mock = @{ Fail=$false; Restored=$false; Version='0.7.0'; UI=@{}; BlockUI=0 }
$blocked = 0
New-Item -ItemType Directory -Path $target,$x86 | Out-Null
try {
    if ($PreviousInstall) {
        foreach ($name in $files + @('.qingime-files')) {
            [IO.File]::Copy((Join-Path $PreviousInstall $name),(Join-Path $target $name))
        }
    } else {
        # Make a tiny old image for each executable and a real marker for the
        # fixture. Only this test scope trusts the generated marker.
        $hashes = @($clsid)
        foreach ($name in $files) {
            $path = Join-Path $target $name
            if ($name -like '*.lex') {
                [IO.File]::Copy((Join-Path $PackageRoot (Split-Path -Leaf $name)),$path)
            } else { [IO.File]::WriteAllText($path,"old $name") }
            $hashes += Get-FileDigest $path
        }
        [IO.File]::WriteAllLines($stamp,[string[]]$hashes)
        $stamp070 = Get-FileDigest $stamp
        $patch070 = $hashes[1..2]
        $editor070 = $hashes[5]
        $profile060 = $hashes[6]
        $settings070 = $hashes[14]
    }
    $prior = Get-KnownRelease
    Assert-Upgrade ($prior -in '070','071','072','080','081','082') 'prior release and lexicons'
    $editor = Join-Path $target 'QingDict.exe'
    $saved = [IO.File]::ReadAllBytes($editor)
    [IO.File]::WriteAllText($editor,'changed')
    Assert-Upgrade ((Install-QingIME) -eq 6) 'modified file was accepted'
    $original = [IO.File]::ReadAllLines($stamp)
    $modified = $original.Clone()
    $modified[5] = Get-FileDigest $editor
    [IO.File]::WriteAllLines($stamp,$modified)
    Assert-Upgrade ((Install-QingIME) -eq 6) 'unrecognized ownership record was accepted'
    [IO.File]::WriteAllLines($stamp,$original)
    [IO.File]::WriteAllBytes($editor,$saved)
    $blocked = 32
    Assert-Upgrade ((Install-QingIME) -eq 6) 'conflicting COM registration'
    $blocked = 0
    $marker = Join-Path $target "BaiZhiSettings.exe.$prior.prev"
    [IO.File]::WriteAllText($marker,'unrelated')
    Assert-Upgrade ((Install-QingIME) -eq 11 -and (Get-KnownRelease)) 'partial file rollback'
    Assert-Upgrade ([IO.File]::ReadAllText($marker) -eq 'unrelated') 'backup conflict'
    [IO.File]::Delete($marker)
    $mock.BlockUI = 64
    Assert-Upgrade ((Install-QingIME) -eq 11 -and (Get-KnownRelease)) 'partial UI registration'
    Assert-Upgrade ($mock.UI.Count -eq 2 -and !$mock.UI[32] -and !$mock.UI[64]) 'partial UI rollback'
    $mock.BlockUI = 0
    $mock.UI[32] = $true
    $mock.Fail = $true
    Assert-Upgrade ((Install-QingIME) -eq 11 -and $mock.Restored -and (Get-KnownRelease)) 'full rollback'
    Assert-Upgrade ($mock.UI[32] -and !$mock.UI[64]) 'pre-existing UI registration changed on rollback'
    $mock.UI[32] = $false
    $mock.Fail = $false
    $lock = [IO.File]::OpenRead((Join-Path $target 'qing.lex'))
    try { Assert-Upgrade ((Install-QingIME) -eq 0) 'upgrade while dictionary is mapped' }
    finally { $lock.Dispose() }
    Assert-Upgrade ($mock.Version -eq '0.8.3' -and (Test-CurrentPayload)) 'all installed hashes'
    Assert-Upgrade ($mock.UI[32] -and $mock.UI[64]) 'missing UI registration'
    $mock.UI[64] = $false
    Assert-Upgrade ((Install-QingIME) -eq 0 -and (Test-CurrentPayload) -and $mock.UI[64]) 'same-version repair'
    $debris = @(Get-ChildItem -LiteralPath $target -File -Force -Recurse |
        Where-Object { $_.Name -match '\.(prev|next)$' })
    Assert-Upgrade (!$debris.Count) 'leftover staging or backup files'
    Write-Output "PASS isolated $prior upgrade, ownership checks, UI categories, rollback, cleanup and repair"
} finally {
    $resolved = (Resolve-Path -LiteralPath $target).Path
    if ((Split-Path -Parent $resolved) -ne $root -or (Split-Path -Leaf $resolved) -notmatch '^test-upgrade-[0-9a-f]{32}$') {
        throw 'Unexpected test fixture path'
    }
    Remove-Item -LiteralPath $resolved -Recurse -Force
}
