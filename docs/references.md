# References and donor code

All of these are **read-only**: cite them, port from them, never edit them. On
the maintainer's machines they sit next to this repo.

| Repo | What it is | Take | Leave |
| --- | --- | --- | --- |
| `../xb-homebrew-vault` (`marcelofrau/xb-homebrew-vault`, .NET 10 / Avalonia, GPL-3.0) | Desktop store that installs over Device Portal | Catalog model + cache (`XBVault/Services/CatalogApiService.cs`, `XBVault/Models/CatalogApi.cs`), resolvers + asset scoring (`XBVault/Services/UrlResolverService.cs`), matching + overrides (`XBVault/Services/VersionCheckerService.cs`, `XBVault/Assets/package-overrides.json`), version compare (`XBVault/Helpers/VersionComparison.cs`), custom install wizard flow (`CustomInstallViewModel.cs`) | File Explorer/SFTP, User Files, Process Manager, Performance Monitor, Screenshots, Crash Dumps, System Info, USB permission wizard, loopback tools, Inspector, Device Portal connection (README.md:41-53) |
| `../x-files-uwp` (`marcelofrau/x-files-uwp`, C#/XAML UWP, GPL-3.0) | Gamepad file manager for Xbox | Gamepad timing (`XFiles/Navigation/GamepadInputService.cs:529-533`), back suppression (`XFiles/App.xaml.cs:225-228`), safe-zone bounds mode (`:220-222`), download streaming + partial cleanup (`XFiles/Services/DownloadService.cs`), `*FromAppW` file access for USB (`docs/FILEBROWSER.md`), Oxanium font | the file browser itself (out of scope) |
| `../xbox-uwp-lab` (`marcelofrau/xbox-uwp-lab`) | Platform handbook + probe harness | Measured PackageManager behavior (`docs/native-package-management.md`), platform limits (`docs/devmode-limitations.md`), build/package/deploy scripts (`harness/scripts/`), D3D11 CoreWindow setup (`harness/xbox-probe/src/main.cpp:64-94`) | dev-lab probes, ZRAM/JIT experiments |
| `../_references/*` (Cemu-UWP, xemu-uwp, XBSX2, ppsspp, Azahar-UWP, SDL3-uwp, ...) | Ports that ship ImGui on Xbox | ImGui on UWP: Cemu-UWP `dependencies/UwpImGuiFrontend/`, `src/uwp/UwpFrontend.cpp:1937-1956` (WGI to UI); xemu-uwp `ui/xui/main.cc:470-502` (SDL3 + DX12); Azahar-UWP `src/citra_uwp/ui/imgui_manager.cpp:92-113` | emulator cores |
| `marcelofrau/UWP-ImGui-Frontend` (0BSD, not cloned here) | Controller-first ImGui kit for UWP | `CoreTextEditContext` on-screen keyboard (M2/M3), storage picker | |
| blades-dashboard.vercel.app | Web recreation of the blades dashboard | Blade geometry, colors, layout, timings ([ui-design.md](ui-design.md#reference-blades-dashboard)) | its license is unknown: don't copy code; resolve before 1.0 |
| Emulation Revival (`emulationrevival.github.io`) | The catalog | `api/catalog.json` | |
