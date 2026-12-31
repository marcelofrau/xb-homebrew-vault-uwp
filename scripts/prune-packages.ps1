<#
.SYNOPSIS
    Prunes old generated UWP packages under out\AppPackages, keeping only the
    most recent builds so incremental version bumps do not fill up the disk.
.PARAMETER Path
    Root directory containing XBVault_<version>_* package folders/files.
    Defaults to <repo>\out\AppPackages.
.PARAMETER Keep
    Maximum number of newest package versions to keep (default 3).
.PARAMETER CurrentVersion
    Optional four-part version (e.g. 0.9.0.2) that is always kept even if an
    older or higher version already exists on disk.
.EXAMPLE
    pwsh -NoProfile -File scripts/prune-packages.ps1 -Keep 3
#>
[CmdletBinding()]
param(
    [string]$Path = '',
    [int]$Keep = 3,
    [string]$CurrentVersion = ''
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if ($Keep -lt 1) { throw "Keep must be >= 1 (got $Keep)" }

$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if (-not $Path) { $Path = Join-Path $root 'out\AppPackages' }
if (-not (Test-Path -LiteralPath $Path)) { exit 0 }

$currentVer = $null
if ($CurrentVersion -match '^\d+\.\d+\.\d+\.\d+$') {
    $currentVer = [version]$CurrentVersion
}

# Scan both out\AppPackages and out\AppPackages\XBVault (Visual Studio layout).
$scanDirs = @($Path)
$nested = Join-Path $Path 'XBVault'
if (Test-Path -LiteralPath $nested) { $scanDirs += $nested }

$entries = @()
$pattern = '^XBVault_(\d+\.\d+\.\d+\.\d+)_x64(?:_|$)'
foreach ($dir in $scanDirs) {
    foreach ($item in (Get-ChildItem -LiteralPath $dir -ErrorAction SilentlyContinue)) {
        if ($item.Name -match $pattern) {
            $entries += [pscustomobject]@{
                Item      = $item
                Version   = [version]$Matches[1]
                WriteTime = $item.LastWriteTimeUtc
            }
        }
    }
}

if ($entries.Count -eq 0) { exit 0 }

# Group by version (using newest LastWriteTime per version as tiebreaker) and keep top $Keep.
$byVersion = $entries | Group-Object Version | ForEach-Object {
    [pscustomobject]@{
        Version   = [version]$_.Name
        WriteTime = ($_.Group | Sort-Object WriteTime -Descending | Select-Object -First 1).WriteTime
    }
} | Sort-Object @{ Expression = { $_.Version }; Descending = $true },
                @{ Expression = { $_.WriteTime }; Descending = $true }

$kept = @()
if ($currentVer) { $kept += $currentVer }
foreach ($v in $byVersion) {
    if ($kept.Count -ge $Keep) { break }
    if ($kept -notcontains $v.Version) { $kept += $v.Version }
}

$removed = 0
foreach ($entry in $entries) {
    if ($kept -contains $entry.Version) { continue }
    try {
        Remove-Item -LiteralPath $entry.Item.FullName -Recurse -Force -ErrorAction Stop
        Write-Host "Pruned old package: $($entry.Item.FullName)" -ForegroundColor DarkGray
        $removed++
    } catch {
        Write-Warning "Could not remove old package $($entry.Item.FullName): $_"
    }
}

if ($removed -gt 0) {
    Write-Host "Retention policy: kept newest $Keep build(s), removed $removed old artifact(s)." -ForegroundColor Cyan
}
