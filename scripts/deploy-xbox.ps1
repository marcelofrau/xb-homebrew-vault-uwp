<#
.SYNOPSIS
    Installs the newest out\AppPackages\XBVault_*_x64.msix on an Xbox in Dev Mode
    through the Device Portal (:11443) and launches it.
    Adapted from xbox-uwp-lab/harness/scripts/deploy-xbox.ps1.

    Credentials: -XboxIp/-User/-Pass, or XBOX_IP / XBOX_USER / XBOX_PASS in a
    gitignored .env at the repo root. Never commit the .env.

    Tip: the real tile-launch test is launching from Dev Home with no debugger
    attached; this script's launch is a convenience, not that test.
#>
[CmdletBinding()]
param(
    [string]$XboxIp = $env:XBOX_IP,
    [int]$PortalPort = 11443,
    [string]$User = $env:XBOX_USER,
    [string]$Pass = $env:XBOX_PASS,
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',
    [switch]$NoLaunch
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$envFile = Join-Path $root '.env'
if (Test-Path $envFile) {
    foreach ($line in Get-Content $envFile) {
        if ($line -match '^\s*([^#=]+?)\s*=\s*(.*)\s*$') {
            $k = $Matches[1].Trim(); $v = $Matches[2].Trim().Trim('"')
            if ($k -eq 'XBOX_IP' -and -not $XboxIp) { $XboxIp = $v }
            if ($k -eq 'XBOX_USER' -and -not $User) { $User = $v }
            if ($k -eq 'XBOX_PASS' -and -not $Pass) { $Pass = $v }
        }
    }
}
if (-not $XboxIp) { throw 'Provide -XboxIp or set XBOX_IP in .env' }

$suffix = if ($Configuration -eq 'Debug') { '_Debug' } else { '' }
$msix = Get-ChildItem (Join-Path $root 'out\AppPackages') -Recurse -Filter "XBVault_*_x64${suffix}.msix" |
    Sort-Object LastWriteTime -Descending | Select-Object -First 1
if (-not $msix) { throw 'No MSIX found; run scripts\build.ps1 first.' }

$base = "https://${XboxIp}:${PortalPort}"
$auth = if ($User) { @('-u', "${User}:${Pass}") } else { @() }

# CSRF token (Device Portal requires it for POST/DELETE).
$hdr = (& curl.exe -s -k @auth -D - -o NUL "$base/api/os/info") -join "`n"
$csrf = if ($hdr -match 'CSRF-Token=([^;\r\n]+)') { $Matches[1] } else { '' }
$csrfArgs = if ($csrf) { @('-H', "X-CSRF-Token: $csrf", '-H', "Cookie: CSRF-Token=$csrf") } else { @() }

Write-Host "Uploading $($msix.Name) to $base ..."
$form = @('-F', "file=@$($msix.FullName);filename=$($msix.Name)")
$vclibs = Join-Path $msix.Directory.FullName 'Dependencies\x64\Microsoft.VCLibs.x64.14.00.appx'
if (Test-Path $vclibs) { $form += @('-F', "dep0=@$vclibs;filename=Microsoft.VCLibs.x64.14.00.appx") }
$name = [Uri]::EscapeDataString($msix.Name)
$out = (& curl.exe -s -k -w "`nHTTP_CODE:%{http_code}" @auth @csrfArgs -X POST "$base/api/app/packagemanager/package?package=$name" @form) -join "`n"
if ($out -notmatch 'HTTP_CODE:20[02]') { throw "Upload failed: $out" }

$ver = if ($msix.Name -match '_(\d+\.\d+\.\d+\.\d+)_') { $Matches[1] } else { '' }
Write-Host "Waiting for $ver to register ..."
$pkg = $null
for ($i = 0; $i -lt 60 -and -not $pkg; $i++) {
    Start-Sleep -Seconds 1
    $json = (& curl.exe -s -k @auth "$base/api/app/packagemanager/packages") | ConvertFrom-Json
    $pkg = $json.InstalledPackages | Where-Object { $_.PackageFullName -like "XBHomebrewVault.Uwp_${ver}_*" } | Select-Object -First 1
}
if (-not $pkg) { throw "Package $ver did not show up in the installed list." }
Write-Host "Installed: $($pkg.PackageFullName)" -ForegroundColor Green

if (-not $NoLaunch) {
    $appId = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($pkg.PackageRelativeId))
    $pfn = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($pkg.PackageFullName))
    & curl.exe -s -k @auth @csrfArgs -H 'Content-Length: 0' -X POST "$base/api/taskmanager/app?appid=$appId&package=$pfn" | Out-Null
    Write-Host 'Launched (now also test a cold start from the Dev Home tile).'
}
