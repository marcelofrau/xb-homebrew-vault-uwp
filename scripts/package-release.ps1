<#
.SYNOPSIS
    Validates and bundles the newest signed XBVault .msix into the distributable
    release ZIP (plus a separate debug symbols ZIP) under out\dist\:

        out\dist\XBHomebrewVault-UWP_<version>_x64[_Debug].zip
            XBVault_<version>_x64[_Debug].msix     signed UWP package
            XBVault_<version>_x64[_Debug].cer      signing certificate (for PC trust)
            Dependencies\x64\Microsoft.VCLibs*.appx  framework dependency
            Install.ps1, Add-AppDevPackage.ps1, Add-AppDevPackage.resources\  PC installer
            INSTALL.md                             Xbox Dev Mode + Windows install guide
            LICENSE                                GPL-3.0 license

        out\dist\XBHomebrewVault-UWP_<version>_x64[_Debug]_symbols.zip
            XBVault.pdb (and .appxsym when present)

    The "UWP" and "x64" tokens make the main ZIP win the same asset scoring that
    the desktop app and our in-app self-update use (docs/catalog.md).
    Writes version, zip, and symbols to $env:GITHUB_OUTPUT when running in CI.
.PARAMETER Configuration
    Debug or Release (default Release).
.PARAMETER Keep
    Maximum number of newest distributable versions to retain in out\dist (default 3).
#>
[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',
    [int]$Keep = 3
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

Add-Type -AssemblyName System.IO.Compression.FileSystem

$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$suffix = if ($Configuration -eq 'Debug') { '_Debug' } else { '' }
$pkgRoot = Join-Path $root 'out\AppPackages'
if (-not (Test-Path -LiteralPath $pkgRoot)) {
    throw 'No out\AppPackages folder found; run scripts\build.ps1 first.'
}

$isDebug = $Configuration -eq 'Debug'
$msix = Get-ChildItem -LiteralPath $pkgRoot -Recurse -Filter 'XBVault_*_x64*.msix' -File |
    Where-Object { ($_.Name -like '*_Debug.msix') -eq $isDebug } |
    Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1
if (-not $msix) { throw "No $Configuration MSIX found; run scripts\build.ps1 -Configuration $Configuration first." }
$ver = if ($msix.Name -match '_(\d+\.\d+\.\d+\.\d+)_') { $Matches[1] } else { throw "Cannot read version from $($msix.Name)" }

$pkgDir = $msix.DirectoryName
$depsDir = Join-Path $pkgDir 'Dependencies\x64'
$deps = @(Get-ChildItem -LiteralPath $depsDir -Filter '*.appx' -File -ErrorAction SilentlyContinue)
if ($deps.Count -eq 0) {
    throw "No x64 dependency packages found in $depsDir"
}

# Validate MSIX contents and package identity before distributing.
$archive = [IO.Compression.ZipFile]::OpenRead($msix.FullName)
try {
    foreach ($required in @('AppxManifest.xml', 'XBVault.exe', 'Assets/Lang/en.json', 'Assets/Fonts/Oxanium-Bold.ttf')) {
        $entry = $archive.Entries | Where-Object { $_.FullName -ieq $required } | Select-Object -First 1
        if (-not $entry) { throw "MSIX $($msix.Name) is missing required entry: $required" }
    }
    $manifestEntry = $archive.GetEntry('AppxManifest.xml')
    $reader = [IO.StreamReader]::new($manifestEntry.Open())
    try { [xml]$manifest = $reader.ReadToEnd() } finally { $reader.Dispose() }
    $id = $manifest.Package.Identity
    if ($id.Name -ne 'XBHomebrewVault.Uwp' -or $id.ProcessorArchitecture -ne 'x64') {
        throw "Unexpected MSIX identity: Name='$($id.Name)' Arch='$($id.ProcessorArchitecture)'"
    }
    if ($id.Publisher -ne 'CN=XBHomebrewVault Dev') {
        throw "Unexpected MSIX publisher: '$($id.Publisher)'"
    }
    Write-Host "validated MSIX: $($id.Name) $($id.Version) ($($id.ProcessorArchitecture))"
} finally {
    $archive.Dispose()
}

$name = "XBHomebrewVault-UWP_${ver}_x64${suffix}"
$distRoot = Join-Path $root 'out\dist'
$stage = Join-Path $distRoot $name
$zip = Join-Path $distRoot "$name.zip"
$symbolsZip = Join-Path $distRoot "${name}_symbols.zip"

New-Item -ItemType Directory -Path $distRoot -Force | Out-Null
if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
New-Item -ItemType Directory -Path (Join-Path $stage 'Dependencies\x64') -Force | Out-Null

Copy-Item -LiteralPath $msix.FullName -Destination $stage
$deps | ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $stage 'Dependencies\x64') }

$cer = Get-ChildItem -LiteralPath $pkgDir -Filter '*.cer' -File -ErrorAction SilentlyContinue | Select-Object -First 1
if ($cer) {
    Copy-Item -LiteralPath $cer.FullName -Destination $stage
} elseif (Test-Path -LiteralPath (Join-Path $root 'certs\xbvault-dev.cer')) {
    Copy-Item -LiteralPath (Join-Path $root 'certs\xbvault-dev.cer') -Destination $stage
}

foreach ($installer in 'Install.ps1', 'Add-AppDevPackage.ps1', 'Add-AppDevPackage.resources') {
    $p = Join-Path $pkgDir $installer
    if (Test-Path -LiteralPath $p) { Copy-Item -LiteralPath $p -Destination $stage -Recurse }
}

$license = Join-Path $root 'LICENSE'
if (Test-Path -LiteralPath $license) { Copy-Item -LiteralPath $license -Destination (Join-Path $stage 'LICENSE') }

$msixName = $msix.Name
$depNames = ($deps | ForEach-Object { "``Dependencies\x64\$($_.Name)``" }) -join ', '
@"
# XB Homebrew Vault UWP $ver (x64)

Native on-console homebrew store for **Xbox Series X|S (Dev Mode)** and **Windows 10/11 (UWP)**,
powered by the [Emulation Revival](https://emulationrevival.github.io) catalog.

## Xbox Series X|S (Dev Mode)

1. Open the Xbox Device Portal in a browser: ``https://<xbox-ip>:11443`` (enable Remote Access in Dev Home).
2. Go to *Home* -> *My games & apps* -> **Add** -> select ``$msixName`` -> **Next**.
3. Under dependencies, add $depNames -> click **Start** to install.
4. Launch **XB Homebrew Vault** from the Dev Home tile.
5. Navigation is gamepad-first:
   - **LB / RB** switch blades (Browse, Installed, Downloads, Settings, About).
   - **A** selects / installs / launches; **B** goes back; **X / Y / Menu** contextual actions shown in the bottom bar.
   - Change UI language (English, Português, Español, Français, Italiano, Deutsch) and audio/BGM in **Settings**.
6. Optional: drop additional `.m4a`, `.mp3`, or `.wav` tracks into ``LocalState\music\`` to append them to the soundtrack playlist, or turn background music off in **Settings -> Audio**.

## Windows 10/11 (PC)

1. Enable Developer Mode (*Settings* -> *System* -> *For developers*).
2. Extract this archive to a folder.
3. Right-click ``Install.ps1`` -> *Run with PowerShell*. It trusts the signing certificate (prompts for elevation),
   installs the VCLibs dependency, and registers **XB Homebrew Vault**.
4. Launch **XB Homebrew Vault** from the Start menu.

## Updating & Logs

- Stable GitHub Releases are detected automatically by the in-app updater (**Settings -> System -> Check for app updates**).
- Log file: ``LocalState\xbvault.log`` (accessible via Device Portal File Explorer).
- Project repository & issue tracker: https://github.com/marcelofrau/xb-homebrew-vault-uwp
"@ | Set-Content -LiteralPath (Join-Path $stage 'INSTALL.md') -Encoding utf8NoBOM

if (Test-Path -LiteralPath $zip) { Remove-Item -LiteralPath $zip -Force }
Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $zip -Force
$zipMb = [math]::Round((Get-Item -LiteralPath $zip).Length / 1MB, 2)
Write-Host "Distributable: $zip ($zipMb MB)" -ForegroundColor Green

$symbolsCreated = $false
$symbolInputs = @()
$appxsym = Get-ChildItem -LiteralPath $pkgDir -Filter '*.appxsym' -File -ErrorAction SilentlyContinue | Select-Object -First 1
if ($appxsym) { $symbolInputs += $appxsym.FullName }
$pdb = Join-Path $root "out\$Configuration\XBVault.pdb"
if (Test-Path -LiteralPath $pdb) { $symbolInputs += $pdb }
if ($symbolInputs.Count -gt 0) {
    if (Test-Path -LiteralPath $symbolsZip) { Remove-Item -LiteralPath $symbolsZip -Force }
    Compress-Archive -Path $symbolInputs -DestinationPath $symbolsZip -Force
    $symMb = [math]::Round((Get-Item -LiteralPath $symbolsZip).Length / 1MB, 2)
    Write-Host "Symbols:       $symbolsZip ($symMb MB)" -ForegroundColor Green
    $symbolsCreated = $true
}

Remove-Item -LiteralPath $stage -Recurse -Force

# Prune old distributables under out\dist, keeping the newest $Keep versions.
$distPattern = "^XBHomebrewVault-UWP_(\d+\.\d+\.\d+\.\d+)_x64${suffix}(?:_symbols)?(?:\.zip)?$"
$distItems = @(Get-ChildItem -LiteralPath $distRoot -ErrorAction SilentlyContinue | ForEach-Object {
    if ($_.Name -match $distPattern) { [pscustomobject]@{ Item = $_; Version = [version]$Matches[1] } }
})
$others = @($distItems.Version | Where-Object { $_ -ne [version]$ver } | Sort-Object -Descending -Unique)
$kept = @([version]$ver) + @($others | Select-Object -First ([Math]::Max(0, $Keep - 1)))
foreach ($entry in $distItems) {
    if ($kept -contains $entry.Version) { continue }
    try {
        Remove-Item -LiteralPath $entry.Item.FullName -Recurse -Force -ErrorAction Stop
        Write-Host "Pruned old dist artifact: $($entry.Item.FullName)" -ForegroundColor DarkGray
    } catch {
        Write-Warning "Could not remove $($entry.Item.FullName): $($_.Exception.Message)"
    }
}

if ($env:GITHUB_OUTPUT) {
    "version=$ver" | Out-File -FilePath $env:GITHUB_OUTPUT -Append -Encoding utf8
    "zip=$zip" | Out-File -FilePath $env:GITHUB_OUTPUT -Append -Encoding utf8
    if ($symbolsCreated) {
        "symbols=$symbolsZip" | Out-File -FilePath $env:GITHUB_OUTPUT -Append -Encoding utf8
    }
}
