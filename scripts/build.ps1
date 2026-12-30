<#
.SYNOPSIS
    Builds XBVault (x64 UWP) with MSBuild + v145, optionally bumps the 4th
    version component, packages a signed .msix and audits the imports.
.PARAMETER Configuration
    Debug or Release (default Release).
.PARAMETER Bump
    Increment src\XBVault\build_number.txt first. Do this for every build you
    hand to a console, and always after changing capabilities (Xbox refreshes
    the AppContainer firewall rules only on a new version).
.PARAMETER NoPackage
    Compile and link only (fast inner loop, no .msix).
.PARAMETER Preview
    Also build tools\ui-preview and render the UI screenshots to out\preview\.
#>
[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',
    [switch]$Bump,
    [switch]$NoPackage,
    [switch]$Preview
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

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
Write-Host "MSBuild: $msbuild ($($vs.displayName) $($vs.installationVersion))"

$old = [int]((Get-Content -Raw $buildNum).Trim())
if ($Bump) { Set-Content -LiteralPath $buildNum -Value ($old + 1) -NoNewline }

try {
    $env:VisualStudioVersion = $null  # avoid VS2022/VS2026 shell mismatch
    $msArgs = @($proj, '/t:Build', "/p:Configuration=$Configuration", '/p:Platform=x64',
              "/p:GenerateAppxPackageOnBuild=$(if ($NoPackage) { 'false' } else { 'true' })",
              '/m', '/nologo', '/verbosity:minimal')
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

    $ver = "$((Get-Content -Raw (Join-Path $root 'version.txt')).Trim()).$((Get-Content -Raw $buildNum).Trim())"
    Write-Host "OK: XBVault $ver ($Configuration)" -ForegroundColor Green
    if (-not $NoPackage) { Get-ChildItem (Join-Path $root 'out\AppPackages') -Recurse -Filter '*.msix' | Sort-Object LastWriteTime | Select-Object -Last 1 | ForEach-Object { Write-Host "package: $($_.FullName)" } }
} catch {
    if ($Bump) { Set-Content -LiteralPath $buildNum -Value $old -NoNewline }
    throw
}

if ($Preview) { & (Join-Path $PSScriptRoot 'preview.ps1') -Configuration $Configuration }
