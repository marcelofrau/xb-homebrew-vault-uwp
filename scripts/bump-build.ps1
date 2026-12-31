<#
.SYNOPSIS
    Increments or sets the tracked UWP build number (src/XBVault/build_number.txt).
.DESCRIPTION
    The UWP package version is <version.txt>.<build_number.txt> (for example 0.9.0.2).
    Matches the Ymir / Gopher64 UWP build-number workflow: always bump before console
    deploys or after manifest capability changes.
.PARAMETER Set
    Optional explicit build number (0..65535). When omitted, increments the current value by 1.
.EXAMPLE
    pwsh -NoProfile -File scripts/bump-build.ps1
    pwsh -NoProfile -File scripts/bump-build.ps1 -Set 10
#>
[CmdletBinding()]
param(
    [int]$Set = -1
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$verFile = Join-Path $root 'version.txt'
$buildFile = Join-Path $root 'src\XBVault\build_number.txt'

$base = (Get-Content -Raw $verFile).Trim()
$current = if (Test-Path $buildFile) { [int]((Get-Content -Raw $buildFile).Trim()) } else { 0 }
$next = if ($PSBoundParameters.ContainsKey('Set')) { $Set } else { $current + 1 }

if ($next -lt 0 -or $next -gt 65535) {
    throw "UWP build number must be between 0 and 65535 (got $next)"
}

Set-Content -LiteralPath $buildFile -Value "$next" -NoNewline
Write-Host "UWP build number: $current -> $next (package version $base.$next)" -ForegroundColor Green
