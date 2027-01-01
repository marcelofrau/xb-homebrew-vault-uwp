## XB Homebrew Vault UWP 1.0.0 (1.0.0.36 — x64)

First **1.0.0 stable release** of the native on-console homebrew store for **Xbox Series X|S (Developer Mode)** and **Windows 10/11 (UWP)**, powered by the [Emulation Revival](https://emulationrevival.github.io) catalog.

### Highlights in v1.0.0

- **Companion Relay Mode (automatic LAN pairing with XB Homebrew Vault Desktop/Android v3.0+):**
  - Zero-config auto-discovery over Wi-Fi/LAN (UDP `:8767` + push registration `:8765`, live top-bar `Relay: <Host>` status pill, animated retry spinner when offline, and QR Pairing Guide in Settings & blocked actions).
  - Installs, updates, self-updates, and uninstalls register cleanly for `XBOX\DefaultAccount` so every app appears in Dev Home and launches reliably — with zero SSH, zero `CheckNetIsolation`, surviving console reboots.
- **One-click Clean Reinstall for package conflicts:**
  - When updating an app previously installed with a different signature or publisher (`0x80073CFB` / `0x80073CFA` / downgrade), Downloads offers inline 2-step **Uninstall & Reinstall** (downloads & extracts the new package first before removing the old one).
- **Modern Blade TV UI & 6 Languages:**
  - Full gamepad-first Blade interface (Browse, Installed grid, dual-bar Downloads queue, 2-level Settings, About with rotating 3D Xbox Series X), smooth boot morph animation, rotating featured highlights, name search keyboard, and QR codes for all project & donation links (Ko-fi, Patreon, GitHub, guides).
  - Full localization in **English, Português (Brasil), Español, Français, Italiano, and Deutsch**.
- **USB & URL Installer + Rotating Logs:**
  - Dedicated external USB folder (`E:\xb-vault\{install,logs,config}`) with automatic `LocalState` fallback, `spdlog` + `.zip` rotating logger, and direct URL/GitHub Release/ZIP/MSIX/APPX installation.
- **Native Audio:**
  - 3-track looping soundtrack playlist (`LocalState\music\` extensible) and tactile gamepad SFX via native XAudio2.

### Installation

1. **Easiest (Recommended):** Open **XB Homebrew Vault v3.0+** on PC or Android, connect to your Xbox, and click **Install XB Homebrew Vault on my Xbox** in the v3.0 Companion Relay guide.
2. **Manual (Xbox Device Portal):** Download `XBHomebrewVault-UWP_1.0.0.36_x64.zip`, extract it, and upload `XBVault_1.0.0.36_x64.msix` together with `Dependencies\x64\Microsoft.VCLibs.x64.14.00.appx` in Device Portal (`https://<xbox-ip>:11443`).
3. **Windows 10/11 PC:** Extract the ZIP and run `Install.ps1` with PowerShell.
