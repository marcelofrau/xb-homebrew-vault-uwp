<#
.SYNOPSIS
    Bundles the newest signed XBVault .msix into the release ZIP that the
    in-app self-update (and the catalog) consume:
        out\dist\XBHomebrewVault-UWP_<version>_x64.zip
            XBVault_<version>_x64.msix
            Dependencies\x64\*.appx      (VCLibs etc., when present)
            xbvault-dev.cer              (for PCs that want to trust it)
    The "UWP" and "x64" tokens make the asset win the same scoring the desktop
    app and our resolver use (docs/catalog.md#asset-selection).
#>
[CmdletBinding()]
param([ValidateSet('Debug', 'Release')][string]$Configuration = 'Release')

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$suffix = if ($Configuration -eq 'Debug') { '_Debug' } else { '' }
$msix = Get-ChildItem (Join-Path $root 'out\AppPackages') -Recurse -Filter "XBVault_*_x64${suffix}.msix" |
    Sort-Object LastWriteTime -Descending | Select-Object -First 1
if (-not $msix) { throw 'No MSIX found; run scripts\build.ps1 first.' }
$ver = if ($msix.Name -match '_(\d+\.\d+\.\d+\.\d+)_') { $Matches[1] } else { throw "Cannot read version from $($msix.Name)" }

$name = "XBHomebrewVault-UWP_${ver}_x64"
$stage = Join-Path $root "out\dist\$name"
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item $msix.FullName $stage
$deps = Join-Path $msix.Directory.FullName 'Dependencies\x64'
if (Test-Path $deps) {
    New-Item -ItemType Directory -Force (Join-Path $stage 'Dependencies\x64') | Out-Null
    Copy-Item (Join-Path $deps '*.appx') (Join-Path $stage 'Dependencies\x64')
}
$cer = Join-Path $root 'certs\xbvault-dev.cer'
if (Test-Path $cer) { Copy-Item $cer $stage }

$zip = Join-Path $root "out\dist\$name.zip"
if (Test-Path $zip) { Remove-Item -Force $zip }
Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $zip
Write-Host "release zip: $zip" -ForegroundColor Green
