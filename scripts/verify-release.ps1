#requires -Version 7.0
# Exercise the actual download with a Windows-only PATH and conflicting GIS settings.
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string]$Downloads,
    [Parameter(Mandatory)] [string]$Reports,
    [ValidatePattern('^\d+\.\d+\.\d+$')] [string]$Version = '2.1.0',
    [ValidatePattern('^[0-9a-fA-F]{64}$')] [string]$ChecksumDigest
)
$ErrorActionPreference = 'Stop'
$Downloads = (Resolve-Path -LiteralPath $Downloads).Path
$Reports = [IO.Path]::GetFullPath($Reports)
$manifest = Join-Path $Downloads 'SHA256SUMS.txt'
if ($ChecksumDigest -and (Get-FileHash -LiteralPath $manifest).Hash -ne $ChecksumDigest) {
    throw 'The release checksum file does not match the expected SHA-256.'
}
$name = "MYGIS-$Version-Windows-x64"
foreach ($file in @("$name.exe", "$name.zip")) {
    $hash = (Get-FileHash -LiteralPath (Join-Path $Downloads $file)).Hash
    if ((Get-Content -LiteralPath $manifest) -notcontains "$hash  $file") {
        throw "Checksum mismatch for $file"
    }
    Write-Output "$hash  $file"
}
if (Test-Path -LiteralPath $Reports) { throw 'Choose a new report directory.' }
$null = New-Item -Path $Reports -ItemType Directory
$portable = Join-Path $Reports '便携 测试'
[IO.Compression.ZipFile]::ExtractToDirectory((Join-Path $Downloads "$name.zip"), $portable)
$root = Join-Path $portable $name
$launcher = Join-Path $root 'MYGIS.exe'
$single = Join-Path $Downloads "$name.exe"
$cache = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'MYGIS\Desktop\runtime'

function Invoke-DesktopTest([string]$Binary, [string]$Case, [int]$ExpectedExit = 0) {
    $output = Join-Path $Reports $Case
    $argsList = @('--self-test', ('"' + $output + '"'))
    $process = Start-Process -FilePath $Binary -ArgumentList $argsList -PassThru -WindowStyle Hidden -WorkingDirectory $Reports
    if (-not $process.WaitForExit(150000)) { throw "Launch timed out for $Case" }
    $process.Refresh()
    if ($process.ExitCode -ne $ExpectedExit) {
        $detail = Get-Content -LiteralPath "$output\diagnostics.json" -Raw -ErrorAction SilentlyContinue
        throw "Unexpected exit $($process.ExitCode) for $Case. $detail"
    }
    if ($ExpectedExit -ne 0) {
        Write-Output "$Case detected as expected."
        return
    }
    $info = Get-Content -LiteralPath "$output\diagnostics.json" -Raw | ConvertFrom-Json
    if ($info.ok -ne $true -or $info.platform -ne 'windows' -or $info.application -ne $Version -or
        $info.drivers.Count -lt 19 -or $info.layers -ne 13 -or $info.bufferCount -ne 34 -or
        $info.parcelsBeyond500m -ne 553 -or $info.networkWithin500m -ne 149 -or
        $info.ndviCount -ne 705600 -or [Math]::Abs($info.routeMeters - 30033.293) -gt 0.1 -or
        (Get-Item -LiteralPath "$output\主窗口.png").Length -lt 10000) {
        throw "Diagnostics failed for $Case. $($info | ConvertTo-Json -Compress)"
    }
    Write-Output "$Case passed. Qt $($info.Qt), GDAL $($info.GDAL), $($info.driverCount) drivers, $($info.layers) layers, route $($info.routeMeters) m."
    if ([Version]$Version -ge [Version]'2.1.0') {
        if ($info.mapCount -ne 2 -or $info.bookPages -ne 2 -or $info.mapLabels -lt 1 -or
            $info.svgPaths -lt 1 -or $info.svgTexts -lt 1 -or $info.tools -lt 100 -or $info.taskGuides -lt 10 -or
            $info.terrain.maximum -le $info.terrain.minimum -or $info.terrain.vertical -ne 4 -or
            (Get-Item -LiteralPath "$output\地形排版.png").Length -lt 10000 -or
            (Get-Item -LiteralPath "$output\练习地图集.pdf").Length -lt 10000) {
            throw "Studio diagnostics failed for $Case. $($info | ConvertTo-Json -Compress)"
        }
        Write-Output "Studio passed. $($info.mapCount) maps, $($info.mapLabels) labels, $($info.svgPaths) SVG paths, terrain $($info.terrain.minimum) to $($info.terrain.maximum) m."
    }
}

$invalid = 'Z:\missing-mygis-sdk'
$environment = @{
    PATH = "$env:WINDIR\System32;$env:WINDIR"
    MYGIS_SDK = $null
    QT_PLUGIN_PATH = $invalid
    QT_QPA_PLATFORM_PLUGIN_PATH = $invalid
    QT_QPA_PLATFORM = 'nonexistent'
    PROJ_LIB = $invalid
    PROJ_DATA = $invalid
    PROJ_AUX_DB = $invalid
    GDAL_DATA = $invalid
    GDAL_DRIVER_PATH = $invalid
    GDAL_CONFIG_FILE = $invalid
    GDAL_SKIP = 'GTiff GPKG PNG'
    OGR_SKIP = 'GeoJSON XLSX'
}
$old = @{}
try {
    foreach ($key in $environment.Keys) {
        $old[$key] = [Environment]::GetEnvironmentVariable($key, 'Process')
        [Environment]::SetEnvironmentVariable($key, $environment[$key], 'Process')
    }
    Invoke-DesktopTest $single '单文件 首次运行'
    $expected = (Get-FileHash -LiteralPath $launcher).Hash
    $candidates = @(Get-ChildItem -LiteralPath $cache -Directory -Filter "$Version-*" |
        Where-Object { (Test-Path -LiteralPath "$($_.FullName)\MYGIS.exe") -and
            (Get-FileHash -LiteralPath "$($_.FullName)\MYGIS.exe").Hash -eq $expected } |
        Sort-Object LastWriteTime -Descending)
    if (-not $candidates) { throw 'No extracted runtime found' }
    $installed = $candidates[0].FullName
    $marker = Join-Path $installed 'app\Qt6Core.dll'
    $written = (Get-Item -LiteralPath $marker).LastWriteTimeUtc
    Invoke-DesktopTest $single '单文件 再次运行'
    if ($written -ne (Get-Item -LiteralPath $marker).LastWriteTimeUtc) { throw 'Runtime was re-extracted' }
    Invoke-DesktopTest $launcher 'ZIP 完整解压'
    $files = @(Get-ChildItem -LiteralPath $root -File -Recurse)
    foreach ($file in $files) {
        $relative = [IO.Path]::GetRelativePath($root, $file.FullName)
        $other = Join-Path $installed $relative
        if ((Get-FileHash -LiteralPath $file.FullName).Hash -ne (Get-FileHash -LiteralPath $other).Hash) {
            throw "Runtime file differs from the ZIP copy. $relative"
        }
    }
    if ($files.Count -ne @(Get-ChildItem -LiteralPath $installed -File -Recurse).Count) {
        throw 'Unexpected runtime files'
    }
    Write-Output "All $($files.Count) files match. The single-file runtime was reused."
    $incomplete = Join-Path $Reports 'incomplete.exe'
    Copy-Item -LiteralPath $launcher -Destination $incomplete
    Invoke-DesktopTest $incomplete '缺失 app 目录' 1
} finally {
    foreach ($key in $old.Keys) {
        [Environment]::SetEnvironmentVariable($key, $old[$key], 'Process')
    }
}
