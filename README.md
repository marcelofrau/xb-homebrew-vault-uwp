# XB Homebrew Vault (UWP)

An on-console homebrew store for **Xbox Series X|S in Developer Mode**. It runs
*on the Xbox*: browse the [Emulation Revival](https://emulationrevival.github.io)
catalog with the gamepad, then install, update, launch and uninstall homebrew
apps, with no PC, no SSH and no Device Portal session.

It is the native sibling of the desktop
[`xb-homebrew-vault`](https://github.com/marcelofrau/xb-homebrew-vault) and
reads the same catalog feed. Written in **C++20 + C++/WinRT**, rendered with
**Dear ImGui on D3D11**, with a blade dashboard UI (blade art ported from the
web recreation at blades-dashboard.vercel.app, see [docs/ui-design.md](docs/ui-design.md))
and fixed title and button bars.

![Browse > Featured](docs/images/preview/01-browse-featured.png)

| Browse > Emulators | Details |
| --- | --- |
| ![](docs/images/preview/03-browse-emulators.png) | ![](docs/images/preview/04-details.png) |
| **Installed** | **Downloads** |
| ![](docs/images/preview/05-installed.png) | ![](docs/images/preview/06-downloads.png) |

*Screenshots are rendered by [`tools/ui-preview`](tools/ui-preview) from the real
UI code, the live catalog and a few fake installed apps and jobs.*

## Scope

**In:** browse the catalog, install, update, launch, uninstall, a download
queue, install from a URL, install from USB or a local file.

**Out, on purpose:** file browsing ([X-Files](https://github.com/marcelofrau/x-files-uwp)
already does it), Device Portal admin, process/performance/debug tools,
screenshots, SSH/SFTP. See [ADR 0002](docs/decisions/0002-scope.md).

## Status (2026-12-30)

**M0, skeleton.** Builds with VS 2026 / Build Tools (`v145`, SDK 26100) into a
signed `XBVault_0.1.0.0_x64.msix`. The blade UI (Browse, Installed, Downloads,
Settings, About), catalog fetch and cache,
installed-app matching, the PackageManager install pipeline (direct links and
GitHub releases, `.zip` extraction) and the gamepad input are in place.
**It has not run on a console yet.** That is the first task of M1, see
[docs/roadmap.md](docs/roadmap.md).

## Quick start

```powershell
# Visual Studio 2026: open XBHomebrewVault.sln, pick Release|x64, set the XBVault
# project's Debugging target to "Remote Machine" (your Xbox IP), then F5 / Deploy.
# Details: docs/build-and-deploy.md

# Command line
pwsh -NoProfile -File scripts/build.ps1            # signed .msix in out\AppPackages\
pwsh -NoProfile -File scripts/build.ps1 -Bump      # +1 on the 4th version part (do this for console builds)
pwsh -NoProfile -File scripts/preview.ps1          # UI screenshots in out\preview\
pwsh -NoProfile -File scripts/deploy-xbox.ps1 -XboxIp 192.168.x.x -User u -Pass p
```

## Layout

| Path | What |
| --- | --- |
| `src/XBVault/` | The UWP app: `App/` (entry, loop), `Core/` (catalog, versions, matching, asset scoring, no WinRT), `Platform/` (HTTP, PackageManager, paths, zip, log), `Services/` (store orchestrator, URL resolver), `Gfx/` (D3D11, texture cache), `Input/` (gamepad), `Ui/` (shell, views, blade art, drawing, fonts, strings) |
| `tools/ui-preview/` | Desktop host that renders the real UI off-screen to PNG |
| `third_party/` | Vendored Dear ImGui 1.93.1, nlohmann/json 3.12.0, miniz 3.1.0 ([versions](third_party/README.md)) |
| `scripts/` | `build`, `preview`, `deploy-xbox`, `new-dev-cert`, `make-assets` |
| `docs/` | Architecture, roadmap, UI spec, catalog/resolver spec, install pipeline, Xbox platform rules, references, ADRs |
| `AGENTS.md` / `CLAUDE.md` / `.claude/agents/` / `.agents/skills/` | Guidance for AI agents working on the repo |

## Docs

- [Architecture](docs/architecture.md): layers, threads, data flow
- [Roadmap](docs/roadmap.md): milestones M0 to M5, each with its acceptance test
- [UI design](docs/ui-design.md): blades, palette, type, layout grid, input map
- [Catalog and resolvers](docs/catalog.md): feed schema, URL resolution, asset scoring, update detection
- [Package install](docs/package-install.md): PackageManager pipeline and error codes
- [Platform rules](docs/platform-rules.md): Xbox Dev Mode traps that kill apps, with sources
- [References](docs/references.md): what to reuse from the donor repos
- [Build and deploy](docs/build-and-deploy.md): VS 2026, signing, versioning, Device Portal
- [Self-update](docs/self-update.md): how the app updates itself from GitHub releases

## License

GPL-3.0 ([LICENSE](LICENSE)). Fonts are SIL OFL 1.1, and Dear ImGui, nlohmann/json
and miniz are MIT (see `third_party/` and `src/XBVault/Assets/Fonts/licenses/`).
This is a community project, not affiliated with or endorsed by Microsoft or Xbox.
