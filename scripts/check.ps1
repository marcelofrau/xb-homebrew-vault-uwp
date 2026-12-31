<#
.SYNOPSIS
    Fast repository quality gates run in CI before building the UWP package:
      - version.txt & build_number.txt format and range (0..65535)
      - Frozen UWP Identity Name & Publisher in Package.appxmanifest.in
      - Full key parity & UTF-8 JSON validity across Assets\Lang\*.json
      - Presence of required UWP tile/splash/brand assets and bundled fonts
#>
[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path

# 1. Version files
$verRaw = (Get-Content -LiteralPath (Join-Path $root 'version.txt') -Raw).Trim()
if ($verRaw -notmatch '^\d+\.\d+\.\d+$') {
    throw "Invalid version.txt: '$verRaw' (expected Major.Minor.Patch)"
}
$buildRaw = (Get-Content -LiteralPath (Join-Path $root 'src\XBVault\build_number.txt') -Raw).Trim()
if ($buildRaw -notmatch '^\d+$' -or [int]$buildRaw -lt 0 -or [int]$buildRaw -gt 65535) {
    throw "Invalid src/XBVault/build_number.txt: '$buildRaw' (expected 0..65535)"
}
Write-Host "version: $verRaw.$buildRaw OK"

# 2. Frozen UWP package identity (AGENTS.md rule 4)
$manifestPath = Join-Path $root 'src\XBVault\Package.appxmanifest.in'
[xml]$manifest = Get-Content -LiteralPath $manifestPath -Raw
$id = $manifest.Package.Identity
if ($id.Name -ne 'XBHomebrewVault.Uwp') {
    throw "Frozen Identity Name mismatch in Package.appxmanifest.in: got '$($id.Name)', expected 'XBHomebrewVault.Uwp'"
}
if ($id.Publisher -ne 'CN=XBHomebrewVault Dev') {
    throw "Frozen Identity Publisher mismatch in Package.appxmanifest.in: got '$($id.Publisher)', expected 'CN=XBHomebrewVault Dev'"
}
if ($id.Version -ne '@XBV_PACKAGE_VERSION@') {
    throw "Package.appxmanifest.in Version must remain '@XBV_PACKAGE_VERSION@' (got '$($id.Version)')"
}
Write-Host "manifest identity: $($id.Name) / $($id.Publisher) OK"

# 3. Locale JSON files (UTF-8, valid JSON, 100% key parity with en.json)
$langDir = Join-Path $root 'src\XBVault\Assets\Lang'
$enPath = Join-Path $langDir 'en.json'
if (-not (Test-Path -LiteralPath $enPath)) { throw "Missing base locale: $enPath" }

$enObj = Get-Content -LiteralPath $enPath -Raw -Encoding utf8 | ConvertFrom-Json -AsHashtable
if (-not $enObj.ContainsKey('strings')) { throw 'en.json missing "strings" object' }
$baseKeys = @($enObj['strings'].Keys | Sort-Object)
if ($baseKeys.Count -eq 0) { throw 'en.json has 0 strings' }

$langFiles = @(Get-ChildItem -LiteralPath $langDir -Filter '*.json' -File | Sort-Object Name)
$errors = @()
foreach ($f in $langFiles) {
    $obj = Get-Content -LiteralPath $f.FullName -Raw -Encoding utf8 | ConvertFrom-Json -AsHashtable
    if (-not $obj['code'] -or -not $obj['name']) {
        $errors += "$($f.Name): missing 'code' or 'name'"
        continue
    }
    if (-not $obj.ContainsKey('strings')) {
        $errors += "$($f.Name): missing 'strings'"
        continue
    }
    $strings = $obj['strings']
    $keys = @($strings.Keys | Sort-Object)
    $missing = @($baseKeys | Where-Object { -not $strings.ContainsKey($_) })
    $extra = @($keys | Where-Object { -not $enObj['strings'].ContainsKey($_) })
    $empty = @($keys | Where-Object { [string]::IsNullOrWhiteSpace([string]$strings[$_]) })
    if ($missing.Count -gt 0) { $errors += "$($f.Name): missing $($missing.Count) key(s): $($missing -join ', ')" }
    if ($extra.Count -gt 0) { $errors += "$($f.Name): extra $($extra.Count) key(s): $($extra -join ', ')" }
    if ($empty.Count -gt 0) { $errors += "$($f.Name): empty $($empty.Count) value(s): $($empty -join ', ')" }
    Write-Host "locale $($f.Name): code=$($obj['code']) name='$($obj['name'])' keys=$($keys.Count)"
}
if ($errors.Count -gt 0) {
    throw ("Locale validation failed:`n  - " + ($errors -join "`n  - "))
}

# 4. Required UWP visual assets & bundled fonts
$assets = Join-Path $root 'src\XBVault\Assets'
$requiredAssets = @(
    'StoreLogo.png', 'StoreLogo.scale-200.png',
    'Square44x44Logo.png', 'Square44x44Logo.scale-200.png',
    'Square44x44Logo.targetsize-24_altform-unplated.png',
    'Square71x71Logo.png', 'Square71x71Logo.scale-200.png',
    'Square150x150Logo.png', 'Square150x150Logo.scale-200.png',
    'Square310x310Logo.png', 'Square310x310Logo.scale-200.png',
    'Wide310x150Logo.png', 'Wide310x150Logo.scale-200.png',
    'SplashScreen.png', 'SplashScreen.scale-200.png',
    'LockScreenLogo.scale-200.png',
    'Brand\xbvault-logo.png',
    'Brand\emulation-revival-logo.png',
    'Fonts\Oxanium-Regular.ttf', 'Fonts\Oxanium-Bold.ttf',
    'Fonts\Barlow-Medium.ttf', 'Fonts\Barlow-SemiBold.ttf',
    'Fonts\BarlowCondensed-Medium.ttf', 'Fonts\BarlowCondensed-SemiBold.ttf',
    'Fonts\ShareTechMono-Regular.ttf',
    'Music\bgmusic_01.m4a', 'Music\bgmusic_02.m4a', 'Music\bgmusic_03.m4a'
)
$missingAssets = @($requiredAssets | Where-Object { -not (Test-Path -LiteralPath (Join-Path $assets $_)) })
if ($missingAssets.Count -gt 0) {
    throw "Missing required assets: $($missingAssets -join ', ')"
}
Write-Host "assets & fonts: $($requiredAssets.Count) files OK"
Write-Host 'ALL CHECKS PASSED' -ForegroundColor Green
