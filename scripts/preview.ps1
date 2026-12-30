<#
.SYNOPSIS
    Builds tools\ui-preview and renders the blade UI to out\preview\*.png
    (1920x1080, live catalog, fake installed apps/jobs, scripted gamepad input).
#>
[CmdletBinding()]
param([ValidateSet('Debug', 'Release')][string]$Configuration = 'Release')

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -all -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -format json |
    ConvertFrom-Json | Sort-Object { [version]$_.installationVersion } -Descending | Select-Object -First 1
$msbuild = Join-Path $vs.installationPath 'MSBuild\Current\Bin\amd64\MSBuild.exe'

$env:VisualStudioVersion = $null
& $msbuild (Join-Path $root 'tools\ui-preview\UiPreview.vcxproj') /t:Build "/p:Configuration=$Configuration" /p:Platform=x64 /m /nologo /verbosity:minimal
if ($LASTEXITCODE -ne 0) { throw "UiPreview build failed ($LASTEXITCODE)" }

$exe = Join-Path $root "out\ui-preview\$Configuration\UiPreview.exe"
$out = Join-Path $root 'out\preview'
& $exe $out (Join-Path $root 'src\XBVault\Assets\Fonts')
if ($LASTEXITCODE -ne 0) { throw "UiPreview failed ($LASTEXITCODE)" }
Write-Host "screenshots: $out" -ForegroundColor Green
