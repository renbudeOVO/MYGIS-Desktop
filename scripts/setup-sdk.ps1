# Run from PowerShell on Windows x64. The SDK and its package cache stay local.
[CmdletBinding()]
param(
    [string]$Conda = $env:CONDA_EXE,
    [string]$Prefix,
    [string]$Cache,
    [switch]$Offline
)
$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $PSScriptRoot
if (-not $Prefix) { $Prefix = Join-Path $Root ".sdk" }
if (-not $Cache) { $Cache = Join-Path $Root ".conda-cache" }
$Prefix = [IO.Path]::GetFullPath($Prefix)
$Cache = [IO.Path]::GetFullPath($Cache)
if (Test-Path -LiteralPath $Prefix) {
    throw "The target already exists. Use an empty new -Prefix and set MYGIS_SDK when building."
}
if (-not $Conda) {
    $Conda = (Get-Command conda.exe -ErrorAction Stop).Source
}
if (-not (Test-Path -LiteralPath $Conda -PathType Leaf)) {
    throw "Supply -Conda with the path to conda.exe."
}
$Lock = Join-Path $Root "sdk-win-64.lock"
$Specs = @(Get-Content -LiteralPath $Lock -Encoding UTF8 | Where-Object { $_ -match "^(?!#|@)\S+" })
if ($Specs.Count -eq 0) { throw "Missing SDK specifications." }
foreach ($Spec in $Specs) {
    if ($Spec -notmatch '^https://conda\.anaconda\.org/conda-forge/(win-64|noarch)/[a-zA-Z0-9._+-]+\.(conda|tar\.bz2)#[0-9a-f]{64}$') {
        throw "Invalid SDK lock entry: $Spec"
    }
}
$Vars = @("CONDA_PKGS_DIRS","CONDA_REGISTER_ENVS","CONDA_SUBDIR","CONDA_AUTO_UPDATE_CONDA","CONDA_SOLVER","PYTHONUTF8")
$Before = @{}
foreach ($Key in $Vars) { $Before[$Key] = [Environment]::GetEnvironmentVariable($Key, "Process") }
$LocalLock = $null
try {
    $env:CONDA_PKGS_DIRS = $Cache
    $env:CONDA_REGISTER_ENVS = "false"
    $env:CONDA_SUBDIR = "win-64"
    $env:CONDA_AUTO_UPDATE_CONDA = "false"
    $env:CONDA_SOLVER = "classic"
    $env:PYTHONUTF8 = "1"
    if ($Offline) {
        $LocalLock = Join-Path $Cache (([guid]::NewGuid()).ToString() + ".lock")
        $Urls = @("@EXPLICIT")
        foreach ($Spec in $Specs) {
            $Url,$Digest = $Spec.Split("#")
            $Archive = Join-Path $Cache ([IO.Path]::GetFileName($Url))
            if ((Get-FileHash -LiteralPath $Archive -Algorithm SHA256).Hash -ne $Digest) {
                throw "Missing or corrupt offline archive: $Archive"
            }
            $Urls += ([Uri]$Archive).AbsoluteUri + "#" + $Digest
        }
        [IO.File]::WriteAllLines($LocalLock, [string[]]$Urls, [System.Text.UTF8Encoding]::new($false))
        $Lock = $LocalLock
    }
    $Arguments = @("create","--yes","--no-default-packages","--prefix",$Prefix,"--file",$Lock,"--override-channels","-c","conda-forge")
    if ($Offline) { $Arguments += "--offline" }
    & $Conda @Arguments
    if ($LASTEXITCODE -ne 0) { throw "Conda failed to provision the SDK." }
    foreach ($Spec in $Specs) {
        $Url,$Digest = $Spec.Split("#")
        $Archive = Join-Path $Cache ([IO.Path]::GetFileName($Url))
        $Actual = (Get-FileHash -LiteralPath $Archive -Algorithm SHA256).Hash
        if ($Actual -ne $Digest) { throw "SDK package verification failed: $Archive" }
    }
    foreach ($Item in @("Library\bin\gdal.dll","Library\lib\gdal.lib","Library\share\proj\proj.db","Library\lib\cmake\Qt6\Qt6Config.cmake")) {
        if (-not (Test-Path -LiteralPath (Join-Path $Prefix $Item))) { throw "SDK file not found: $Item" }
    }
    Write-Output "Verified $($Specs.Count) SDK archives in $Cache"
    Write-Output "SDK ready at $Prefix"
} finally {
    if ($LocalLock -and (Test-Path -LiteralPath $LocalLock -PathType Leaf)) {
        Remove-Item -LiteralPath $LocalLock
    }
    foreach ($Key in $Vars) { [Environment]::SetEnvironmentVariable($Key, $Before[$Key], "Process") }
}
