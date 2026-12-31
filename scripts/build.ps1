<#
.SYNOPSIS
    Builds XBVault (x64 UWP) with MSBuild (VS 2026 v145 or VS 2022 v143),
    auto-increments the 4th version component on local builds, signs the .msix,
    audits imports, and prunes old packages (keeping the last 3 generated builds).
.PARAMETER Configuration
    Debug or Release (default Release).
.PARAMETER PackageVersion
    Explicit four-part UWP version (X.Y.Z.R, R in 0..65535) for CI or release builds.
    Implies -NoBump and does not mutate version.txt or build_number.txt.
.PARAMETER Bump
    Force incrementing src\XBVault\build_number.txt even with -NoPackage.
    (Local builds already auto-increment unless -NoBump or -PackageVersion is specified.)
.PARAMETER NoBump
    Keep the current build number instead of auto-incrementing.
.PARAMETER NoPackage
    Compile and link only (fast inner loop, no .msix).
.PARAMETER KeepPackages
    Maximum number of newest package versions to retain in out\AppPackages (default 3).
.PARAMETER Preview
    Also build tools\ui-preview and render the UI screenshots to out\preview\.
#>
[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',
    [string]$PackageVersion = '',
    [switch]$Bump,
    [switch]$NoBump,
    [switch]$NoPackage,
    [int]$KeepPackages = 3,
    [switch]$Preview
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if ($PackageVersion) {
    if ($PackageVersion -notmatch '^\d+\.\d+\.\d+\.(\d+)$' -or [int]$Matches[1] -gt 65535) {
        throw "Invalid -PackageVersion '$PackageVersion' (expected X.Y.Z.R with R in 0..65535)."
    }
}

$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$proj = Join-Path $root 'src\XBVault\XBVault.vcxproj'
$buildNum = Join-Path $root 'src\XBVault\build_number.txt'

& (Join-Path $PSScriptRoot 'make-assets.ps1')
if (-not $NoPackage) { & (Join-Path $PSScriptRoot 'new-dev-cert.ps1') }

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw "vswhere.exe not found: $vswhere" }
$vs = & $vswhere -all -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -format json |
    ConvertFrom-Json | Sort-Object { [version]$_.installationVersion } -Descending | Select-Object -First 1
if (-not $vs) { throw 'No Visual Studio / Build Tools with MSVC x64 found.' }
$msbuild = Join-Path $vs.installationPath 'MSBuild\Current\Bin\amd64\MSBuild.exe'
$vsMajor = ([version]$vs.installationVersion).Major
$toolset = if ($vsMajor -ge 18) { 'v145' } elseif ($vsMajor -eq 17) { 'v143' } else { throw "Unsupported Visual Studio major version: $vsMajor" }

$sdkVersion = '10.0.26100.0'
$sdkIncludeRoot = "${env:ProgramFiles(x86)}\Windows Kits\10\Include"
if ((Test-Path $sdkIncludeRoot) -and -not (Test-Path (Join-Path $sdkIncludeRoot $sdkVersion))) {
    $foundSdk = Get-ChildItem $sdkIncludeRoot -Directory |
        Where-Object { $_.Name -match '^10\.0\.\d+\.0$' } |
        Sort-Object { [version]$_.Name } -Descending |
        Select-Object -First 1
    if ($foundSdk) { $sdkVersion = $foundSdk.Name }
}

Write-Host "MSBuild: $msbuild ($($vs.displayName) $($vs.installationVersion), toolset $toolset, SDK $sdkVersion)"

$old = [int]((Get-Content -Raw $buildNum).Trim())
# XBVault.vcxproj (target XbvAutoBumpBuildNumber) auto-increments build_number.txt on
# every real build (both Visual Studio and CLI) unless /p:XbvAutoBump=false is passed.
$autoBump = if ($PackageVersion) { $false } elseif ($Bump) { $true } elseif ($NoBump -or $env:GITHUB_ACTIONS) { $false } else { $true }

try {
    $env:VisualStudioVersion = $null  # avoid VS2022/VS2026 shell mismatch
    $msArgs = @($proj, '/t:Build', "/p:Configuration=$Configuration", '/p:Platform=x64',
              "/p:PlatformToolset=$toolset",
              "/p:WindowsTargetPlatformVersion=$sdkVersion",
              "/p:GenerateAppxPackageOnBuild=$(if ($NoPackage) { 'false' } else { 'true' })",
              "/p:XbvAutoBump=$(if ($autoBump) { 'true' } else { 'false' })",
              '/m', '/nologo', '/verbosity:minimal')
    if ($PackageVersion) { $msArgs += "/p:XbvVersion=$PackageVersion" }

    & $msbuild @msArgs
    if ($LASTEXITCODE -ne 0) { throw "MSBuild failed ($LASTEXITCODE)" }

    # Import audit: desktop-only DLLs or debug CRTs in Release mean a broken AppContainer build.
    $exe = Join-Path $root "out\$Configuration\XBVault.exe"
    $msvc = Get-ChildItem (Join-Path $vs.installationPath 'VC\Tools\MSVC') -Directory | Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1
    $dumpbin = Join-Path $msvc.FullName 'bin\Hostx64\x64\dumpbin.exe'
    $mods = @(& $dumpbin /imports $exe | ForEach-Object { if ($_ -match '^\s{4}([A-Za-z0-9_.-]+\.dll)\s*$') { $Matches[1].ToLowerInvariant() } } | Sort-Object -Unique)
    Write-Host "imports: $($mods -join ', ')"
    $blocked = @('winmm.dll', 'user32.dll', 'gdi32.dll', 'shell32.dll', 'dwmapi.dll', 'uxtheme.dll')
    $bad = @($mods | Where-Object { $_ -in $blocked -or ($Configuration -eq 'Release' -and $_ -match '140d\.dll$|ucrtbased\.dll$') })
    if ($bad.Count -gt 0) { throw "Import audit FAILED: $($bad -join ', ')" }

    $ver = if ($PackageVersion) { $PackageVersion } else { "$((Get-Content -Raw (Join-Path $root 'version.txt')).Trim()).$((Get-Content -Raw $buildNum).Trim())" }
    if (-not $NoPackage) {
        & (Join-Path $PSScriptRoot 'prune-packages.ps1') -Keep $KeepPackages -CurrentVersion $ver
    }
    Write-Host "OK: XBVault $ver ($Configuration)" -ForegroundColor Green
    if (-not $NoPackage) { Get-ChildItem (Join-Path $root 'out\AppPackages') -Recurse -Filter '*.msix' | Sort-Object LastWriteTime | Select-Object -Last 1 | ForEach-Object { Write-Host "package: $($_.FullName)" } }
} catch {
    if ($autoBump) { Set-Content -LiteralPath $buildNum -Value $old -NoNewline }
    throw
}

if ($Preview) { & (Join-Path $PSScriptRoot 'preview.ps1') -Configuration $Configuration }
