# Xbox Dev Mode platform rules

Rules that apply to this app. Sources are in the sibling lab repo `xbox-uwp-lab`
(`docs/...:line`) unless marked otherwise. Add new findings here **with the
measurement** (console, OS build, command, output).

## Survive the tile launch (the app gets killed otherwise)

1. `OutputDebugString` only when `IsDebuggerPresent()` (`devmode-limitations.md:156-158`).
   Done in `Platform/Log.cpp`.
2. Call `CoreWindow::Activate()` first and do heavy work async (`devmode-limitations.md:167-171`).
   `App::Run` activates before anything else, and catalog/install/images run on workers.
3. Never tear down the swap chain when backgrounded: there is no device reset on
   resume (`devmode-limitations.md:172-174`). The loop just idles while hidden.
4. Test from the Dev Home tile, `debugger: absent`. F5 hides the App-mode memory
   cap and the OutputDebugString kill (`devmode-limitations.md:68-70`, `:175-176`).
5. Crash-safe log: unbuffered (`_IONBF`), not line-buffered (`port-recipe.md:116-118`).

## Graphics and display

- CoreWindow reports 1920x1080 even on 4K; real mode via `HdmiDisplayInformation` (`devmode-limitations.md:218-221`). We render at 1080p.
- CoreWindow swap chain: `FLIP_SEQUENTIAL` + `DXGI_SCALING_STRETCH`; no `ALLOW_TEARING`, no frame-latency waitable (`devmode-limitations.md:222-226`).
- One swap chain per CoreWindow (`devmode-limitations.md:227-228`, `vulkan-dozen.md:90-93`).
- D3D11 is the proven "simple, rock-solid" path for 2D/UI apps (dosbox-pure-uwp, scummvm-uwp, PPSSPP, RetroArch) (`vulkan-dozen.md:206`).
- **OPEN:** ImGui's dx11 backend calls `D3DCompile` at runtime (imports `d3dcompiler_47.dll`). Not yet verified on Xbox. Fallback: precompile the shaders.
- **OPEN:** WIC WebP decode on Xbox (catalog art is `.webp`). Fallback: libwebp.

## Memory

- App mode is about 1 GB; Game mode (`expandedResources` / Dev Home "Game") is 5,120 MB (`devmode-limitations.md:17-18`, `:65`).
  We run as an App. Texture art is capped at 640 px per side.
- The default 1 MiB stack is too small for some paths. We link with an 8 MiB stack reserve (`devmode-limitations.md:73`).

## Input

- `GamepadAdded` does not fire for pads connected before launch, so enumerate `Gamepad::Gamepads()` at start (`devmode-limitations.md:249-253`; x-files-uwp `AGENTS.md:150`).
- Handle `SystemNavigationManager::BackRequested` so B does not leave the app (`devmode-limitations.md:255-258`; x-files-uwp `XFiles/App.xaml.cs:225-228`).
- ImGui: never gate `NavEnableGamepad` on `io.NavActive`, and set `ConfigNavCursorVisibleAlways = true` (Ymir D22/D23/D33, `devmode-limitations.md:259-261`).
- Sideloaded apps get no physical USB mouse input (`devmode-limitations.md:265-268`). Keyboard: use `AcceleratorKeyActivated` (`:263-264`).

## Packaging and network

- No external DLLs: everything ships inside the MSIX. `build.ps1` audits the imports (`devmode-limitations.md:309-310`).
- No `timeBeginPeriod`/winmm. Use QPC (`devmode-limitations.md:318-319`).
- Adding network capabilities may not refresh the firewall rules until the 4th version part changes (`deploy.md:38-41`).
- The cert subject must equal the manifest `Publisher` (`deploy.md:17-18`).
- Exact tile/logo sizes or `APPX1619` (`devmode-limitations.md:370-371`). `make-assets.ps1` generates them.
- VS 2026 packaging insists on `mp:PhoneIdentity` (APPX1673, seen while building this repo on 2026-12-30), so the manifest carries one.
- Changing `Identity Name` resets Dev Home config (`devmode-limitations.md:71-72`).
- Don't depend on `checknetisolation loopbackexempt`; it resets on reboot (`xb-vault-uwp-plan.md:213`).

## Package deployment & user registration (measured live on Series X, OS `10.0.26100.9691`, 2026-12-31)

- `PackageManager::AddPackageByUriAsync`, `AddPackageAsync`, `RequestAddPackageAsync`,
  `RegisterPackageByFullNameAsync`, and `ProvisionPackageForAllUsersAsync` (even with
  `<rescap:Capability Name="runFullTrust" />` and after a full console reboot) only
  register packages for `XBOX\UserMgr2` (SID `-1004`), never for `XBOX\DefaultAccount`
  (SID `-503`).
- Packages registered only for `UserMgr2` do not appear in Dev Home and fail to launch
  from Vault (`LaunchAsync() -> false`), Dev Home (`0x80070490`), and Device Portal
  (`0x8D160120` / `-1927937760`).
- `PackageManager::FindPackagesForUser(<DefaultAccount SID>)` **succeeds** (`ok: true`,
  returns all `DefaultAccount` packages), while `FindPackages()`, `FindProvisionedPackages()`,
  and `FindUsers()` return `0x80070005` (`E_ACCESSDENIED`).
- Only Xbox Device Portal (`:11443`, running in `SystemOS`) registers and removes packages
  for `DefaultAccount + UserMgr2`. XB Homebrew Vault UWP therefore delegates install,
  update, self-update, and uninstall through the LAN Companion Relay in XB Homebrew Vault
  Desktop/Android `>= 3.0.0` (see `docs/relay-protocol.md`).
