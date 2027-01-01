# XB Homebrew Vault for Xbox

<p align="center">
  <img src="docs/images/social-preview.png" alt="XB Homebrew Vault: on-console homebrew store for Xbox Series X|S" width="100%"/>
</p>

<p align="center">
  <a href="https://github.com/marcelofrau/xb-homebrew-vault-uwp/releases/latest"><img alt="Latest release" src="https://img.shields.io/github/v/release/marcelofrau/xb-homebrew-vault-uwp?style=flat-square&color=107C10"></a>
  <a href="https://github.com/marcelofrau/xb-homebrew-vault-uwp/releases"><img alt="Downloads" src="https://img.shields.io/github/downloads/marcelofrau/xb-homebrew-vault-uwp/total?style=flat-square&color=107C10"></a>
  <a href="https://github.com/marcelofrau/xb-homebrew-vault-uwp/actions/workflows/release.yml"><img alt="Build" src="https://img.shields.io/github/actions/workflow/status/marcelofrau/xb-homebrew-vault-uwp/release.yml?branch=main&style=flat-square&label=build"></a>
  <a href="LICENSE"><img alt="License: GPL-3.0" src="https://img.shields.io/badge/license-GPL--3.0-blue?style=flat-square"></a>
  <a href="https://github.com/marcelofrau/xb-homebrew-vault-uwp"><img alt="Stars" src="https://img.shields.io/github/stars/marcelofrau/xb-homebrew-vault-uwp?style=flat-square"></a>
</p>

<p align="center">
  <img alt="Platform: Xbox Series X|S Dev Mode" src="https://img.shields.io/badge/Xbox%20Series%20X%7CS-Dev%20Mode-107C10?style=flat-square">
  <img alt="C++20" src="https://img.shields.io/badge/C%2B%2B-20-00599C?style=flat-square&logo=cplusplus&logoColor=white">
  <img alt="UWP with C++/WinRT" src="https://img.shields.io/badge/UWP-C%2B%2B%2FWinRT-0078D6?style=flat-square">
  <img alt="Direct3D 11" src="https://img.shields.io/badge/Direct3D-11-5C2D91?style=flat-square">
  <img alt="Dear ImGui 1.93.1" src="https://img.shields.io/badge/Dear%20ImGui-1.93.1-444444?style=flat-square">
  <img alt="6 languages" src="https://img.shields.io/badge/languages-6-F28C28?style=flat-square">
</p>

<p align="center">
  <a href="https://github.com/marcelofrau/xb-homebrew-vault-uwp/releases/latest"><strong>Download</strong></a>
  &nbsp;·&nbsp;
  <a href="docs/relay-guide.md"><strong>Setup guide (EN / PT-BR / ES)</strong></a>
  &nbsp;·&nbsp;
  <a href="https://github.com/marcelofrau/xb-homebrew-vault"><strong>PC and Android app</strong></a>
  &nbsp;·&nbsp;
  <a href="https://github.com/marcelofrau/xb-homebrew-vault-uwp/issues">Report a bug</a>
</p>

A homebrew store that runs on your **Xbox Series X|S in Developer Mode**. Browse
the [Emulation Revival](https://emulationrevival.github.io) catalog from the
couch, then install, update, launch and remove apps with your controller.

> [!IMPORTANT]
> Installing, updating and removing apps needs **XB Homebrew Vault 3.0 or later**
> running on a PC or Android phone on the same network. Browsing the catalog and
> launching installed apps work without it. [See why](#how-relay-mode-works).

## Features

| | |
| --- | --- |
| **Catalog** | Emulators, ports, apps, utilities and more, with categories, featured apps and search by name |
| **Install and update** | One button to install, badges for available updates, and Update all |
| **Download queue** | Progress for each step: resolving, downloading, extracting and installing |
| **Clean reinstall** | When an update conflicts with the installed package, offers to uninstall and reinstall it. The new package is downloaded before the old one is removed |
| **Other sources** | Install from a URL, or from `.msix`, `.appx` and `.zip` files on a USB drive |
| **Relay Mode** | Finds the PC or Android app on your network and pairs automatically |
| **Blade interface** | Five color-coded blades designed for a TV and a controller |
| **QR codes** | Open project pages, release notes and creators' donation links on your phone |
| **Sound** | Interface sounds and background music, each with its own volume |
| **Languages** | English, Português (Brasil), Español, Français, Italiano and Deutsch |

## Screenshots

![Browse: featured apps](docs/images/preview/01-browse-featured.png)

| Browse by category | App details |
| --- | --- |
| ![Browse: emulators](docs/images/preview/03-browse-emulators.png) | ![App details](docs/images/preview/04-details.png) |
| **Installed apps** | **Download queue** |
| ![Installed apps](docs/images/preview/05-installed.png) | ![Download queue](docs/images/preview/06-downloads.png) |
| **Settings** | **About** |
| ![Settings](docs/images/preview/07-settings.png) | ![About](docs/images/preview/08-about.png) |

*Rendered by [`tools/ui-preview`](tools/ui-preview) from the real UI code and the
live catalog, with sample installed apps, downloads and version numbers.*

## Getting started

You need an Xbox Series X|S in
[Developer Mode](https://wiki.sternserv.xyz/docs/xbox-setup/xbox-developer-mode-setup).

1. **Install the Xbox app.** Download `XBHomebrewVault-UWP_<version>_x64.zip` from
   the [latest release](https://github.com/marcelofrau/xb-homebrew-vault-uwp/releases/latest)
   and extract it. In Xbox Device Portal (`https://<xbox-ip>:11443`), install the
   `.msix` and add the package from `Dependencies\x64` as a dependency.
2. **Connect your PC or phone.** Open
   [XB Homebrew Vault](https://github.com/marcelofrau/xb-homebrew-vault/releases)
   3.0 or later on the same network and connect it to your Xbox.
3. **Open XB Homebrew Vault on the Xbox.** When the top bar shows
   **Relay: [device name]**, you can install apps.

If it doesn't connect, see the [setup guide](docs/relay-guide.md).

**Installing from USB:** the app creates an `xb-vault\install` folder on a
writable USB drive. Put your packages there, then open
**Settings → Install → Install from USB / file**.

## How Relay Mode works

Apps on the Xbox can't register new packages for the account that Dev Home uses,
so anything they install themselves doesn't show up or launch. Xbox Device Portal
can, and the PC or Android app is already connected to it. The Xbox app therefore
sends installs and removals through that device.

```mermaid
flowchart LR
    A["XB Homebrew Vault<br/>on Xbox"] -- "local network" --> B["XB Homebrew Vault 3.0+<br/>on PC or Android"]
    B -- "Device Portal" --> C["App installed<br/>on Xbox"]
```

Pairing uses a random token for each session, and your Device Portal password
stays on the PC or phone. It needs no SSH or loopback exemption. See the
[protocol](docs/relay-protocol.md) and the
[console measurements](docs/platform-rules.md) behind this design.

## Scope

This app is a store. File browsing belongs to
[X-Files](https://github.com/marcelofrau/x-files-uwp), and Device Portal tools,
performance monitoring, screenshots and SFTP belong to the
[PC and Android app](https://github.com/marcelofrau/xb-homebrew-vault).
See [ADR 0002](docs/decisions/0002-scope.md).

## Building from source

Requires Visual Studio 2026 or its Build Tools and Windows SDK 26100.
[Build and deploy](docs/build-and-deploy.md) covers setup, signing and deployment.

```powershell
pwsh -NoProfile -File scripts/build.ps1            # signed .msix in out\AppPackages\
pwsh -NoProfile -File scripts/build.ps1 -Bump      # same, with a new build number (use for console builds)
pwsh -NoProfile -File scripts/test.ps1             # unit tests, 80% line coverage required
pwsh -NoProfile -File scripts/check.ps1            # manifest, language and asset checks
pwsh -NoProfile -File scripts/preview.ps1          # UI screenshots in out\preview\
pwsh -NoProfile -File scripts/deploy-xbox.ps1 -XboxIp 192.168.x.x -User u -Pass p
```

| Path | Contents |
| --- | --- |
| `src/XBVault/` | The app: `Core/` (platform-independent logic), `Platform/` (Windows APIs), `Services/`, `Gfx/`, `Input/` and `Ui/` |
| `tests/` | Unit tests |
| `tools/ui-preview/` | Renders the UI to PNG on a PC |
| `third_party/` | Vendored libraries ([versions](third_party/README.md)) |
| `scripts/` | Build, test, packaging and deployment |
| `docs/` | Design, specs and guides |

## Documentation

- **Using the app:** [Setup guide](docs/relay-guide.md) · [1.0.0 release notes](docs/releases/RELEASE_NOTES_1.0.0.36.md)
- **Design:** [Architecture](docs/architecture.md) · [UI design](docs/ui-design.md) · [Roadmap](docs/roadmap.md)
- **Internals:** [Catalog and resolvers](docs/catalog.md) · [Package install](docs/package-install.md) · [Relay protocol](docs/relay-protocol.md) · [Self-update](docs/self-update.md)
- **Xbox development:** [Platform rules](docs/platform-rules.md) · [Build and deploy](docs/build-and-deploy.md) · [References](docs/references.md)

Working on the code with an AI agent? Start with [AGENTS.md](AGENTS.md).

## Credits

- [Emulation Revival](https://emulationrevival.github.io) for the catalog, and every developer and porter listed in it.
- The [blades dashboard recreation](https://blades-dashboard.vercel.app), the reference for the blade interface.
- [Dear ImGui](https://github.com/ocornut/imgui), [nlohmann/json](https://github.com/nlohmann/json), [miniz](https://github.com/richgel999/miniz) and [spdlog](https://github.com/gabime/spdlog).

## License

[GPL-3.0](LICENSE). The libraries above are MIT licensed (see `third_party/`), and
the fonts are SIL OFL 1.1 (see `src/XBVault/Assets/Fonts/licenses/`).

This is a community project, not affiliated with or endorsed by Microsoft or Xbox.
