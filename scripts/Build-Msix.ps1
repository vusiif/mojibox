# PowerShell 7: build the Microsoft Store package (MSIX) from a finished package folder of Package-Windows.ps1.
# It is not signed: the Store signs it. To install it by hand, sign it with a certificate this PC trusts,
# whose subject equals -Publisher. Needs the Windows SDK.
# The three identity values are those of Partner Center (Product identity). Only a test package needs others.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Package,
    [string]$OutputDir,
    [string]$IdentityName = 'IceLolly.Mojibox',
    [string]$Publisher = 'CN=EF4D2003-FD8E-4B7D-A934-DE52B3145B6B',
    [string]$PublisherDisplayName = 'IceLolly'
)
$ErrorActionPreference = 'Stop'
$source = (Resolve-Path -LiteralPath $Package).Path
if (-not (Test-Path -LiteralPath (Join-Path $source 'Mojibox.exe'))) { throw "Not a package folder: $source" }
$name = Split-Path $source -Leaf
if ($name -notmatch '^Mojibox-([0-9]+\.[0-9]+\.[0-9]+)-windows-x64-release-[0-9]{8}-[0-9]{6}$') { throw "Not a release package: $name" }
$version = $Matches[1]
if (-not $OutputDir) { $OutputDir = Join-Path (Split-Path $PSScriptRoot) 'artifacts/msix' }
$OutputDir = (New-Item -ItemType Directory -Path $OutputDir -Force).FullName
$sdk = Get-ChildItem "${env:ProgramFiles(x86)}/Windows Kits/10/bin/10.*/x64/makeappx.exe" -ErrorAction SilentlyContinue |
    Sort-Object { [version]$_.Directory.Parent.Name } | Select-Object -Last 1
if (-not $sdk) { throw 'The Windows SDK (makeappx.exe) is missing.' }
$sdk = $sdk.DirectoryName
function Invoke-Tool([string]$Tool, [string[]]$Arguments) {
    $output = & (Join-Path $sdk $Tool) @Arguments 2>&1
    if ($LASTEXITCODE -ne 0) { throw "$Tool failed: $($output -join [Environment]::NewLine)" }
}

$projectRoot = Split-Path $PSScriptRoot
$parts = Join-Path $projectRoot 'installer/msix'
$work = Join-Path $projectRoot "out/msix/$([Guid]::NewGuid().ToString('N'))"
$layout = Join-Path $work 'layout'
$index = Join-Path $work 'index'
$null = New-Item -ItemType Directory -Path $layout, $index -Force
try {
    Copy-Item -Path (Join-Path $source '*') -Destination $layout -Recurse
    Copy-Item -LiteralPath (Join-Path $parts 'Assets') -Destination $layout -Recurse
    $manifest = Get-Content -LiteralPath (Join-Path $parts 'AppxManifest.xml.in') -Raw
    foreach ($value in @{ IdentityName = $IdentityName; Publisher = $Publisher; PublisherDisplayName = $PublisherDisplayName; Version = $version }.GetEnumerator()) {
        $manifest = $manifest.Replace("@$($value.Key)@", [Security.SecurityElement]::Escape($value.Value))
    }
    $manifestPath = Join-Path $layout 'AppxManifest.xml'
    Set-Content -LiteralPath $manifestPath -Value $manifest -Encoding utf8
    # Index only the pictures and texts, not the program files.
    Copy-Item -LiteralPath (Join-Path $parts 'Assets'), (Join-Path $parts 'Strings') -Destination $index -Recurse
    Invoke-Tool 'makepri.exe' @('new', '/pr', $index, '/cf', (Join-Path $parts 'priconfig.xml'), '/mn', $manifestPath, '/of', (Join-Path $layout 'resources.pri'), '/o')
    $msix = Join-Path $OutputDir "$name.msix"
    Invoke-Tool 'makeappx.exe' @('pack', '/d', $layout, '/p', $msix, '/o')
} finally {
    Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
}
Write-Output "Store package (unsigned): $msix"
