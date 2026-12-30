# Downloads a Qt kit for Windows from download.qt.io, only the parts this project uses.
# aqtinstall 3.3 does not know the folder layout of Qt 6.12, hence this script.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Version,
    [Parameter(Mandatory)][string]$Destination,  # the kit ends up in <Destination>/<Version>/msvc2022_64
    [string]$Kit = 'msvc2022_64'
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'

$number = $Version.Replace('.', '')
$base = "https://download.qt.io/online/qtsdkrepository/windows_x86/desktop/qt6_$number/qt6_${number}_$Kit"
# SVG is not shipped, but windeployqt only knows --no-svg if the kit has it.
$wanted = @{
    "qt.qt6.$number.win64_$Kit"                     = 'qtbase', 'qttools', 'qttranslations', 'd3dcompiler_47', 'qtsvg'
    "qt.qt6.$number.addons.qtmultimedia.win64_$Kit" = @('qtmultimedia')
}
$target = Join-Path $Destination "$Version/$Kit"
$work = Join-Path ([IO.Path]::GetTempPath()) "qt-$number-$PID"
New-Item -ItemType Directory -Force $work, $target | Out-Null
try {
    $index = Join-Path $work 'Updates.xml'
    Invoke-WebRequest "$base/Updates.xml" -OutFile $index -MaximumRetryCount 5 -RetryIntervalSec 10
    $packages = ([xml](Get-Content -LiteralPath $index -Raw)).Updates.PackageUpdate
    foreach ($name in $wanted.Keys) {
        $package = $packages | Where-Object Name -EQ $name
        if (-not $package) { throw "$name is not offered at $base" }
        $archives = $package.DownloadableArchives -split ',\s*'
        foreach ($prefix in $wanted[$name]) {
            $archive = @($archives | Where-Object { $_ -like "$prefix-*" })
            if ($archive.Count -ne 1) { throw "Expected one archive $prefix in $name, found $($archive.Count)" }
            $url = "$base/$name/$($package.Version)$($archive[0])"
            $file = Join-Path $work $archive[0]
            Invoke-WebRequest $url -OutFile $file -MaximumRetryCount 5 -RetryIntervalSec 10
            # Detects a broken download; the origin itself is trusted through HTTPS.
            $answer = Invoke-WebRequest "$url.sha1" -MaximumRetryCount 5 -RetryIntervalSec 10
            $sum = $answer.Content -is [byte[]] ? [Text.Encoding]::ASCII.GetString($answer.Content) : $answer.Content
            if ((Get-FileHash -LiteralPath $file -Algorithm SHA1).Hash -ne $sum.Trim().Split()[0]) { throw "Checksum mismatch: $url" }
            7z x $file "-o$work/out" -y -bso0 -bsp0
            if ($LASTEXITCODE) { throw "7z failed on $file" }
            Write-Output "$($archive[0]): $([math]::Round((Get-Item -LiteralPath $file).Length / 1MB)) MB"
        }
    }
    # Older archives contain <Version>/<Kit>, newer ones start inside the kit.
    $root = Join-Path $work "out/$Version/$Kit"
    if (Test-Path -LiteralPath $root) { Copy-Item "$root/*" $target -Recurse -Force }
    Get-ChildItem -LiteralPath (Join-Path $work 'out') | Where-Object Name -NE $Version | Copy-Item -Destination $target -Recurse -Force
    # The tools were built for another folder.
    "[Paths]`nPrefix=.." | Set-Content -LiteralPath (Join-Path $target 'bin/qt.conf') -Encoding ascii
    $found = & (Join-Path $target 'bin/qtpaths.exe') -query QT_VERSION
    if ($found -ne $Version) { throw "Installed Qt reports version '$found'" }
    Write-Output "Qt $found is in $target"
} finally {
    Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
}
