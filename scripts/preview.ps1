<#
.SYNOPSIS
    Builds tools\ui-preview and renders the blade UI to out\preview\*.png
    (1920x1080, live catalog, fake installed apps/jobs, scripted gamepad input).
.PARAMETER Configuration
    Debug or Release (default Release).
.PARAMETER BuildOnly
    Compile UiPreview.exe without executing it (useful in headless CI verification).
#>
[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',
    [switch]$BuildOnly
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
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

$env:VisualStudioVersion = $null
& $msbuild (Join-Path $root 'tools\ui-preview\UiPreview.vcxproj') /t:Build `
    "/p:Configuration=$Configuration" /p:Platform=x64 `
    "/p:PlatformToolset=$toolset" "/p:WindowsTargetPlatformVersion=$sdkVersion" `
    /m /nologo /verbosity:minimal
if ($LASTEXITCODE -ne 0) { throw "UiPreview build failed ($LASTEXITCODE)" }

if ($BuildOnly) {
    Write-Host "UiPreview build OK ($Configuration, $toolset)" -ForegroundColor Green
    return
}

$exe = Join-Path $root "out\ui-preview\$Configuration\UiPreview.exe"
$out = Join-Path $root 'out\preview'
& $exe $out (Join-Path $root 'src\XBVault\Assets\Fonts')
if ($LASTEXITCODE -ne 0) { throw "UiPreview failed ($LASTEXITCODE)" }
Write-Host "screenshots: $out" -ForegroundColor Green
