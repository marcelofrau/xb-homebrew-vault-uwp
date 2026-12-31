<#
.SYNOPSIS
    Ensures the UWP tile, icon, splash screen, and social preview PNGs exist
    (scale-100 + scale-200 + unplated targetsize-24). Generates them via
    scripts\make-assets.py from Assets\Brand\xbvault-logo.png and Assets\Fonts\.
.PARAMETER Force
    Regenerate every PNG even if all files already exist.
#>
[CmdletBinding()]
param([switch]$Force)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$assets = Join-Path $PSScriptRoot '..\src\XBVault\Assets'
$required = @(
    'StoreLogo.png'
    'StoreLogo.scale-200.png'
    'Square44x44Logo.png'
    'Square44x44Logo.scale-200.png'
    'Square44x44Logo.targetsize-24_altform-unplated.png'
    'Square71x71Logo.png'
    'Square71x71Logo.scale-200.png'
    'Square150x150Logo.png'
    'Square150x150Logo.scale-200.png'
    'Square310x310Logo.png'
    'Square310x310Logo.scale-200.png'
    'Wide310x150Logo.png'
    'Wide310x150Logo.scale-200.png'
    'SplashScreen.png'
    'SplashScreen.scale-200.png'
    'LockScreenLogo.scale-200.png'
)

$missing = @($required | Where-Object { -not (Test-Path (Join-Path $assets $_)) })
if (-not $Force -and $missing.Count -eq 0) {
    return
}

$py = Get-Command python -ErrorAction SilentlyContinue
if (-not $py) {
    throw "Missing assets ($($missing -join ', ')) and Python was not found to run scripts\make-assets.py."
}

& $py.Source (Join-Path $PSScriptRoot 'make-assets.py')
if ($LASTEXITCODE -ne 0) { throw "make-assets.py failed ($LASTEXITCODE)" }
