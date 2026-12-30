# AGENTS.md

Guide for any AI agent (Claude Code, Codex, Copilot, OpenCode) working on
`xb-homebrew-vault-uwp`. Read it before changing anything. `CLAUDE.md` imports
this file.

## What this is

A native **Xbox Series X|S Developer Mode** UWP app: a gamepad-first homebrew
store for the [Emulation Revival](https://emulationrevival.github.io) catalog. It
lists, installs, updates, launches and uninstalls apps **on the console itself**
through `Windows.Management.Deployment.PackageManager`.

- **Stack:** C++20, C++/WinRT (Windows SDK 26100 projection), `IFrameworkView`
  on `CoreWindow`, D3D11, Dear ImGui 1.93.1 (custom-drawn shell on the
  foreground draw list), nlohmann/json, miniz, WIC for images.
  See [ADR 0001](docs/decisions/0001-cpp-imgui-d3d11.md).
- **UI:** blade dashboard modeled on the reference implementation at
  blades-dashboard.vercel.app (blade SVG paths ported 1:1), with fixed full-width
  top and bottom bars. See [docs/ui-design.md](docs/ui-design.md).
- **Language:** the app, code, comments, docs and commits are **English only**.

## Scope (hard rule)

In scope: catalog browsing, install, update, uninstall, launch, a download
queue, install from URL, install from USB or a local file.

**Out of scope, do not add:** a file browser (X-Files does that), Device Portal
admin, process/performance/debug tools, screenshots, crash dumps, SSH/SFTP, or
anything that needs `:11443` or a loopback exemption.
See [ADR 0002](docs/decisions/0002-scope.md).

## Hard rules

1. **Xbox platform rules are not optional.** Read [docs/platform-rules.md](docs/platform-rules.md).
   The ones that kill the app: no `OutputDebugString` without `IsDebuggerPresent()`,
   call `CoreWindow::Activate()` before any heavy work, never block the UI thread
   (no `.get()` on the ASTA thread), never tear down the swap chain on background,
   and keep one swap chain per `CoreWindow`.
2. **Never fabricate platform claims.** Cite a `repo/path:line`, a commit, a
   Microsoft doc or a console measurement, or mark the claim **unverified**.
   Measured facts live in the sibling lab repo `xbox-uwp-lab`.
3. **Reference repos are read-only:** `xb-homebrew-vault`, `x-files-uwp`,
   `xbox-uwp-lab` and everything under `_references/`. Read and cite them, never
   edit them.
4. **`Identity Name` is frozen** (`XBHomebrewVault.Uwp`, publisher `CN=XBHomebrewVault Dev`).
   Changing it resets Dev Home settings and leaves the old app installed.
5. **Bump the 4th version part** (`scripts/build.ps1 -Bump`) for every build
   that goes to a console, and always after capability changes.
6. **No secrets in git:** `certs/`, `*.pfx`, `.env` are gitignored. Console
   credentials only via `-User/-Pass` or a local `.env`.
7. **Third-party code stays vendored as-is** in `third_party/`; record version
   and commit in `third_party/README.md` when you update it.
8. **Commit or push only when the maintainer asks.** Until CI exists (M5) work
   lands on `main`; after that use `feat/`, `fix/`, `chore/`, `docs/` branches.
   Commit messages explain *why*. The remote must use the SSH alias
   `git@github-personal:marcelofrau/xb-homebrew-vault-uwp.git`, never
   `github.com`, so it doesn't clash with the maintainer's corporate GitHub key.

## UI rules (maintainer)

- Gamepad first. Every on-screen action is a glyph button bound to its own pad
  button; **buttons are never focusable** (D-pad focus only for content items and forms).
- Don't repeat in the bottom bar what is already on screen with its glyph.
- No modals or popups; use pages inside the current blade (details, keyboard, USB list) and inline confirmations.
- Details in [docs/ui-design.md#gamepad-rules](docs/ui-design.md#gamepad-rules).

## Build, check, look

```powershell
pwsh -NoProfile -File scripts/build.ps1 -NoPackage   # fast compile + import audit
pwsh -NoProfile -File scripts/build.ps1              # signed .msix
pwsh -NoProfile -File scripts/preview.ps1            # renders the UI to out/preview/*.png
```

- **Every UI change must be checked with `scripts/preview.ps1`.** Open the PNGs
  and compare them with `docs/images/preview/` and the concept art in `docs/images/`.
  The preview host (`tools/ui-preview`) runs the same `Ui/` code as the app.
  Add a scene to `tools/ui-preview/main.cpp` when you add a screen or state.
- The import audit in `build.ps1` fails on desktop-only DLLs (`user32`, `gdi32`,
  `winmm`, ...). Don't work around it; replace the API.
- "Done" for anything that touches the platform means **tested on a console,
  launched from the Dev Home tile with no debugger**. Until then, say "builds,
  untested on console".

## Code map

| Folder | Rule |
| --- | --- |
| `src/XBVault/Core/` | Pure C++ (no WinRT, no Win32): catalog model and parser, versions, asset scoring, installed-to-catalog matching. Unit-testable. |
| `src/XBVault/Platform/` | The only place that talks to WinRT/Win32: HTTP, PackageManager, paths, zip, log. Blocking calls run **only on worker threads**. |
| `src/XBVault/Services/` | `Store` (state snapshots + workers) and `Resolver` (URLs to files). |
| `src/XBVault/Gfx/` | D3D11 device and swap chain, async texture cache (WIC). |
| `src/XBVault/Input/` | `Windows.Gaming.Input` to semantic actions and ImGui keys. |
| `src/XBVault/Ui/` | `Shell` (blades, bars, overlays), `Views.cpp` (one function per blade), `BladeArt` (reference blade art), `Draw` (primitives), `Theme`, `Strings`, `Fonts`. All user-visible text goes through `Strings`. |
| `tools/ui-preview/` | Desktop screenshot host. |

The UI thread only reads immutable `StoreSnapshot`s. Work goes through `Store`
methods, which post to the `control` or `jobs` worker. See
[docs/architecture.md](docs/architecture.md).

## Conventions

- C++20, `.clang-format` (Google-based, 4 spaces, 120 columns). `#include "pch.h"` first in every `.cpp` under `src/`.
- Diagrams are Mermaid, never ASCII art.
- Logging: `XBV_LOG_INFO/WARN/ERROR`. Never swallow an `hresult_error` silently; log it.
- User-facing errors are plain sentences (`pkg::HintFor` maps HRESULTs).
- Port logic from `xb-homebrew-vault` with a `// port of File.cs:line` comment so it can be kept in sync.

## Where things are

- Roadmap and next steps: [docs/roadmap.md](docs/roadmap.md)
- Catalog schema and resolvers: [docs/catalog.md](docs/catalog.md)
- Install pipeline and HRESULTs: [docs/package-install.md](docs/package-install.md)
- What to reuse from the donor repos: [docs/references.md](docs/references.md)
- Build, VS 2026, signing, deploy: [docs/build-and-deploy.md](docs/build-and-deploy.md)
- Agents: `.claude/agents/` · skills: `.agents/skills/`
