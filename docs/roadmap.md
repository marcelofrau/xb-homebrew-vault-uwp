# Roadmap

Each milestone ends with an acceptance test **on a retail Xbox Series X|S in
Dev Mode, launched from the Dev Home tile with no debugger attached.**

## M0: skeleton (done 2026-12-30)

- [x] Repo, solution (`XBHomebrewVault.sln`, VS 2026 `v145`), MSBuild-generated
      manifest and version header, signed `.msix` via `scripts/build.ps1`, import audit.
- [x] App shell: `IFrameworkView`, D3D11 swap chain, Dear ImGui 1.93.1, gamepad
      input, `DisplayRequest`, crash-safe log.
- [x] Blade UI: five blades, fixed top and bottom bars, reference blade art,
      Browse (Featured/All/categories), details overlay, Installed, Downloads,
      Settings, About.
- [x] Catalog fetch + 6 h cache + offline fallback, installed list + name matching.
- [x] Install pipeline: direct links, GitHub releases (latest/tag), zip
      extraction, dependency split, `AddPackageAsync`, uninstall, launch.
- [x] `tools/ui-preview` screenshot host.
- Not done: **nothing has run on a console yet.**

## M1: first light on the console

- [ ] Deploy (VS Remote Machine or `scripts/deploy-xbox.ps1`), then cold-launch from the tile. Confirm no crash and that the log is written.
- [ ] **Verify open risks** and record the results in `docs/platform-rules.md`:
  - `d3dcompiler_47.dll` exists for the ImGui dx11 backend's runtime `D3DCompile`. If not, precompile the two shaders with `fxc` and patch the backend.
  - WIC decodes `.webp` catalog art on the Xbox OS. If not, vendor libwebp.
  - App mode (~1 GB) is enough with ~150 cached textures (`TextureCache::kMaxSide = 640`).
  - `AppListEntry::LaunchAsync` and `Launcher::LaunchUriAsync` work from where we call them (worker / UI thread).
- [ ] Install a real catalog app end to end (e.g. Azahar `.msix`, Celeste Classic `.zip`), launch it, uninstall it.
- [x] Load `package-overrides.json` (same file as desktop, 24 h cache) before name matching. *(code done, untested on console)*
- [x] Self-update: GitHub release check, deferred registration, restart ([self-update.md](self-update.md)). *(code done, untested on console)*
- [x] Cancel a download (X), clear finished (Y), scrolling Downloads list, update all (View in Installed, Settings).
- [ ] Verify on a console: deferred registration + `RequestRestartAsync`, install in place from USB vs the copy-to-staging fallback.
- [ ] Motion: blade slide (420 ms, `cubic-bezier(.22,.68,.2,1)`) and page-enter (380 ms) from the reference.

## M2: resolvers and search

- [x] GitHub fallbacks, GoFile, Google Drive, OneDrive and the generic resolver, ported from desktop ([catalog.md](catalog.md#resolvers)). *(untested on console)*
- [ ] Search on Y: on-screen keyboard via `CoreTextEditContext` / `InputPane` (prior art: UWP-ImGui-Frontend).
- [ ] Tab-strip scrolling when categories overflow. Optional GitHub stars (24 h cache, 60 req/h limit).

## M3: install from URL and from USB

- [x] Settings > Install from URL: built-in gamepad keyboard (`Ui/Keyboard`) -> `Store::InstallFromUrl`.
- [x] Settings > Install from USB / file: parallel `FindFirstFileExFromAppW` scan of `D:\DevelopmentFiles` and `E:`..`Z:` (depth 3, packages only, `Platform/LocalFiles`), then `Store::InstallFromFile`. Falls back to copying into staging if in-place install is refused.
- [ ] Verify both on a console (USB NTFS ACLs: `icacls E:\ /grant "*S-1-15-2-1:(OI)(CI)F" /T` may be needed, xbox-uwp-lab `docs/port-recipe.md`).

## M4: polish

- [ ] Update-all, update badges on the Browse tiles, sort/filter.
- [ ] Sounds (the reference has optional navigation sounds), reduced-motion setting.
- [ ] Real app art (tiles/splash) to replace the generated placeholders.
- [ ] Resolve the blade-art license question (ask the reference author or redraw).

## M5: release

- [x] GitHub Actions on `windows-2025`: build, import audit, signed `.msix` + release ZIP on `v*` tags (`.github/workflows/release.yml`). *(not run yet)*
- [ ] Unit tests for `Core/` (catalog parsing, asset scoring parity with desktop, version compare).
- [ ] Submit the app to the Emulation Revival catalog.
