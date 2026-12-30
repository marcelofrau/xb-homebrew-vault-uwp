<#
.SYNOPSIS
    Creates the gitignored self-signed signing certificate certs\xbvault-dev.pfx
    (password "dev"). Its subject MUST equal the manifest Publisher
    "CN=XBHomebrewVault Dev" or packaging fails.
    Only needed for .msix packages (scripts/build.ps1, CI). Deploying from
    Visual Studio to the Xbox works without it.
#>
[CmdletBinding()]
param([switch]$Force)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$certs = Join-Path $PSScriptRoot '..\certs'
$pfx = Join-Path $certs 'xbvault-dev.pfx'
$cer = Join-Path $certs 'xbvault-dev.cer'
New-Item -ItemType Directory -Path $certs -Force | Out-Null
if ((Test-Path $pfx) -and -not $Force) { Write-Host "exists: $pfx"; return }

$cert = New-SelfSignedCertificate -Type Custom -Subject 'CN=XBHomebrewVault Dev' `
    -KeyUsage DigitalSignature -FriendlyName 'XB Homebrew Vault UWP (dev)' `
    -CertStoreLocation 'Cert:\CurrentUser\My' `
    -TextExtension @('2.5.29.37={text}1.3.6.1.5.5.7.3.3', '2.5.29.19={text}')
$pwd = ConvertTo-SecureString -String 'dev' -Force -AsPlainText
Export-PfxCertificate -Cert $cert -FilePath $pfx -Password $pwd | Out-Null
Export-Certificate -Cert $cert -FilePath $cer | Out-Null
Remove-Item -Path $cert.PSPath -Force
Write-Host "created $pfx (+ .cer)"
