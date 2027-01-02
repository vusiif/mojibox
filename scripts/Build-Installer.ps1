# PowerShell 7: build the installer from a finished package folder of Package-Windows.ps1.
# It holds the same files as the ZIP next to it. Needs Inno Setup 7.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Package,
    [string]$OutputDir,
    [string]$Iscc = (Join-Path $env:ProgramFiles 'Inno Setup 7/ISCC.exe')
)
$ErrorActionPreference = 'Stop'
if (-not (Test-Path -LiteralPath $Iscc)) { throw "Inno Setup 7 is missing: $Iscc" }
$source = (Resolve-Path -LiteralPath $Package).Path
if (-not (Test-Path -LiteralPath (Join-Path $source 'Mojibox.exe'))) { throw "Not a package folder: $source" }
$name = Split-Path $source -Leaf
if ($name -notmatch '^Mojibox-([0-9]+\.[0-9]+\.[0-9]+)-windows-x64-release-[0-9]{8}-[0-9]{6}$') { throw "Not a release package: $name" }
$version = $Matches[1]
if (-not $OutputDir) { $OutputDir = Split-Path $source }
$OutputDir = (New-Item -ItemType Directory -Path $OutputDir -Force).FullName

& $Iscc /Qp "/DSourceDir=$source" "/DVersion=$version" "/DOutputDir=$OutputDir" "/DOutputName=$name-setup" `
    (Join-Path (Split-Path $PSScriptRoot) 'installer/Mojibox.iss')
if ($LASTEXITCODE -ne 0) { throw "ISCC failed with exit code $LASTEXITCODE" }
$setup = Join-Path $OutputDir "$name-setup.exe"
"$((Get-FileHash -LiteralPath $setup -Algorithm SHA256).Hash)  $name-setup.exe" | Set-Content -LiteralPath "$setup.sha256" -Encoding utf8
Write-Output "Installer: $setup"
