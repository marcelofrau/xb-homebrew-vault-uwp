<#
.SYNOPSIS
    Regenerates the placeholder tile/splash PNGs (exact sizes, avoids APPX1619)
    with the vault-dial mark. Replace them with real art whenever you like;
    keep the file names and pixel sizes.
.PARAMETER Force
    Overwrite existing PNGs.
#>
[CmdletBinding()]
param([switch]$Force)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
Add-Type -AssemblyName System.Drawing

$assets = Join-Path $PSScriptRoot '..\src\XBVault\Assets'
New-Item -ItemType Directory -Path $assets -Force | Out-Null

$specs = [ordered]@{
    'StoreLogo.png'         = @(50, 50)
    'Square44x44Logo.png'   = @(44, 44)
    'Square71x71Logo.png'   = @(71, 71)
    'Square150x150Logo.png' = @(150, 150)
    'Square310x310Logo.png' = @(310, 310)
    'Wide310x150Logo.png'   = @(310, 150)
    'SplashScreen.png'      = @(620, 300)
}

$bg = [System.Drawing.Color]::FromArgb(255, 10, 26, 38)
$ring = [System.Drawing.Color]::FromArgb(255, 214, 226, 234)
$accent = [System.Drawing.Color]::FromArgb(255, 93, 194, 30)

foreach ($name in $specs.Keys) {
    $path = Join-Path $assets $name
    if ((Test-Path $path) -and -not $Force) { continue }
    $w, $h = $specs[$name]
    $bmp = New-Object System.Drawing.Bitmap($w, $h)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.Clear($bg)

    $r = [Math]::Min($w, $h) * 0.36
    $cx = $w / 2.0; $cy = $h / 2.0
    $ringPen = New-Object System.Drawing.Pen($ring, [float]([Math]::Max(2, $r * 0.12)))
    $g.DrawEllipse($ringPen, [float]($cx - $r), [float]($cy - $r), [float](2 * $r), [float](2 * $r))
    $tick = New-Object System.Drawing.Pen($accent, [float]([Math]::Max(1, $r * 0.06)))
    for ($i = 0; $i -lt 24; $i += 2) {
        $a = $i * [Math]::PI * 2 / 24
        $r0 = $r * 0.66; $r1 = $r * 0.80
        $g.DrawLine($tick, [float]($cx + [Math]::Cos($a) * $r0), [float]($cy + [Math]::Sin($a) * $r0),
                           [float]($cx + [Math]::Cos($a) * $r1), [float]($cy + [Math]::Sin($a) * $r1))
    }
    $spoke = New-Object System.Drawing.Pen($accent, [float]([Math]::Max(2, $r * 0.14)))
    for ($i = 0; $i -lt 3; $i++) {
        $a = -[Math]::PI / 2 + $i * [Math]::PI * 2 / 3
        $g.DrawLine($spoke, [float]$cx, [float]$cy, [float]($cx + [Math]::Cos($a) * $r * 0.5), [float]($cy + [Math]::Sin($a) * $r * 0.5))
    }
    $hub = New-Object System.Drawing.SolidBrush($accent)
    $g.FillEllipse($hub, [float]($cx - $r * 0.18), [float]($cy - $r * 0.18), [float]($r * 0.36), [float]($r * 0.36))

    $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
    $ringPen.Dispose(); $tick.Dispose(); $spoke.Dispose(); $hub.Dispose(); $g.Dispose(); $bmp.Dispose()
    Write-Host "wrote $name ($w x $h)"
}
