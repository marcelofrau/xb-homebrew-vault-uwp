<#
.SYNOPSIS
    Queries and controls XB Homebrew Vault (UWP)'s embedded REST probe server (port 8765).
.DESCRIPTION
    Reads `XBOX_IP` and optional `XBVAULT_PROBE_PORT` (default 8765) from `.env` at the repo root,
    or accepts `-XboxIp` / `-Port` directly (use `127.0.0.1` for a local PC UWP run).
.EXAMPLE
    pwsh -NoProfile -File scripts/probe-xbox.ps1
    pwsh -NoProfile -File scripts/probe-xbox.ps1 -Endpoint capabilities
    pwsh -NoProfile -File scripts/probe-xbox.ps1 -Endpoint screenshot -Out out/xbox-shot.png
    pwsh -NoProfile -File scripts/probe-xbox.ps1 -Endpoint logs -Lines 150
    pwsh -NoProfile -File scripts/probe-xbox.ps1 -Endpoint input -Arg "rb,down,menu"
    pwsh -NoProfile -File scripts/probe-xbox.ps1 -Endpoint navigate -Arg "downloads"
    pwsh -NoProfile -File scripts/probe-xbox.ps1 -Endpoint install -Arg "azahar"
    pwsh -NoProfile -File scripts/probe-xbox.ps1 -Endpoint launch -Arg "azahar"
    pwsh -NoProfile -File scripts/probe-xbox.ps1 -Endpoint uninstall -Arg "azahar"
#>
[CmdletBinding()]
param(
    [ValidateSet(
        'all', 'health', 'state', 'catalog', 'installed', 'jobs', 'usb', 'textures',
        'logs', 'screenshot', 'capabilities', 'input', 'navigate', 'install',
        'install-url', 'install-file', 'update', 'update-all', 'uninstall', 'launch',
        'open-uri', 'cancel', 'clear-finished', 'refresh', 'scan-usb', 'clear-cache',
        'self-update'
    )]
    [string]$Endpoint = 'all',
    [string]$Arg = '',
    [string]$Query = '',
    [string]$Out = '',
    [int]$Lines = 200,
    [int]$DelayMs = 140,
    [string]$XboxIp = $env:XBOX_IP,
    [int]$Port = 0,
    [int]$TimeoutSec = 15
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$envFile = Join-Path $root '.env'
if (Test-Path $envFile) {
    foreach ($line in Get-Content $envFile) {
        if ($line -match '^\s*([^#=]+?)\s*=\s*(.*)\s*$') {
            $k = $Matches[1].Trim()
            $v = $Matches[2].Trim().Trim('"').Trim("'")
            if ($k -eq 'XBOX_IP' -and -not $XboxIp) { $XboxIp = $v }
            if ($k -eq 'XBVAULT_PROBE_PORT' -and $Port -le 0 -and $v) { $Port = [int]$v }
        }
    }
}
if ($Port -le 0) { $Port = 8765 }
if (-not $XboxIp) { throw 'Provide -XboxIp (e.g. 192.168.x.x or 127.0.0.1) or set XBOX_IP in .env' }

$base = "http://${XboxIp}:${Port}"

function Invoke-Probe([string]$Method, [string]$Path) {
    $url = "${base}${Path}"
    Write-Host "=== $Method $url ===" -ForegroundColor Cyan
    $resp = Invoke-WebRequest -Method $Method -Uri $url -UseBasicParsing -TimeoutSec $TimeoutSec
    Write-Output $resp.Content
}

function Esc([string]$s) { [Uri]::EscapeDataString($s) }

switch ($Endpoint) {
    'all' {
        Invoke-Probe 'GET' '/api/health'
        Invoke-Probe 'GET' '/api/state'
        Invoke-Probe 'GET' '/api/textures'
    }
    'health'        { Invoke-Probe 'GET' '/api/health' }
    'state'         { Invoke-Probe 'GET' '/api/state' }
    'catalog' {
        $qs = @()
        if ($Arg)   { $qs += "q=$(Esc $Arg)" }
        if ($Query) { $qs += $Query }
        $suf = if ($qs.Count -gt 0) { '?' + ($qs -join '&') } else { '' }
        Invoke-Probe 'GET' "/api/catalog$suf"
    }
    'installed'     { Invoke-Probe 'GET' '/api/installed' }
    'jobs'          { Invoke-Probe 'GET' '/api/jobs' }
    'usb'           { Invoke-Probe 'GET' '/api/usb' }
    'textures'      { Invoke-Probe 'GET' '/api/textures' }
    'logs'          { Invoke-Probe 'GET' "/api/logs?lines=$Lines&format=text" }
    'screenshot' {
        $dest = if ($Out) { $Out } else { Join-Path $root 'out\xbox-screenshot.png' }
        $dir = Split-Path -Parent $dest
        if ($dir) { New-Item -ItemType Directory -Path $dir -Force | Out-Null }
        $url = "${base}/api/screenshot"
        Write-Host "=== GET $url -> $dest ===" -ForegroundColor Cyan
        Invoke-WebRequest -Method Get -Uri $url -OutFile $dest -UseBasicParsing -TimeoutSec $TimeoutSec
        Write-Host "saved: $dest ($((Get-Item $dest).Length) B)" -ForegroundColor Green
    }
    'capabilities'  { Invoke-Probe 'POST' '/api/probe/capabilities' }
    'input' {
        if (-not $Arg) { throw 'Pass -Arg "rb,down,a" (up|down|left|right|a|b|x|y|lb|rb|lt|rt|menu|view)' }
        Invoke-Probe 'POST' "/api/input?actions=$(Esc $Arg)&delay_ms=$DelayMs"
    }
    'navigate' {
        if ($Query) { Invoke-Probe 'POST' "/api/navigate?$Query" }
        elseif ($Arg) { Invoke-Probe 'POST' "/api/navigate?blade=$(Esc $Arg)" }
        else { throw 'Pass -Arg "browse|installed|downloads|settings|about" or -Query "blade=browse&details=cemu"' }
    }
    'install'       { if (-not $Arg) { throw 'Pass -Arg <catalog-id-or-title>' }; Invoke-Probe 'POST' "/api/install?id=$(Esc $Arg)" }
    'update'        { if (-not $Arg) { throw 'Pass -Arg <catalog-id-or-title>' }; Invoke-Probe 'POST' "/api/update?id=$(Esc $Arg)" }
    'install-url'   { if (-not $Arg) { throw 'Pass -Arg <https://...>' }; Invoke-Probe 'POST' "/api/install-url?url=$(Esc $Arg)" }
    'install-file'  { if (-not $Arg) { throw 'Pass -Arg <E:\...>' }; Invoke-Probe 'POST' "/api/install-file?path=$(Esc $Arg)" }
    'update-all'    { Invoke-Probe 'POST' '/api/update-all' }
    'uninstall'     { if (-not $Arg) { throw 'Pass -Arg <fullName-or-id-or-name>' }; Invoke-Probe 'POST' "/api/uninstall?id=$(Esc $Arg)" }
    'launch'        { if (-not $Arg) { throw 'Pass -Arg <familyName-or-id-or-name>' }; Invoke-Probe 'POST' "/api/launch?id=$(Esc $Arg)" }
    'open-uri'      { if (-not $Arg) { throw 'Pass -Arg <https://...>' }; Invoke-Probe 'POST' "/api/open-uri?url=$(Esc $Arg)" }
    'cancel'        { if (-not $Arg) { throw 'Pass -Arg <jobId>' }; Invoke-Probe 'POST' "/api/cancel?jobId=$(Esc $Arg)" }
    'clear-finished'{ Invoke-Probe 'POST' '/api/clear-finished' }
    'refresh'       { Invoke-Probe 'POST' '/api/refresh?force=1&self=1' }
    'scan-usb'      { Invoke-Probe 'POST' '/api/scan-usb' }
    'clear-cache'   { Invoke-Probe 'POST' '/api/clear-cache' }
    'self-update' {
        $act = if ($Arg) { $Arg } else { 'check' }
        Invoke-Probe 'POST' "/api/self-update?action=$(Esc $act)"
    }
}
