# App Update Check & Release Flow

XB Homebrew Vault checks for newer releases of
`marcelofrau/xb-homebrew-vault-uwp` at startup and on demand from **Settings →
System** or **About**.

## Flow

```mermaid
sequenceDiagram
    participant App as XB Homebrew Vault
    participant GH as GitHub API
    App->>GH: GET /repos/marcelofrau/xb-homebrew-vault-uwp/releases/latest
    GH-->>App: tag_name, html_url, assets[] (XBHomebrewVault-UWP_<a.b.c.d>_x64.zip)
    App->>App: newer than Package::Current().Id().Version()? -> badge "Update available"
    App->>App: user picks Update now -> opens QR Code overlay for the GitHub release URL
    Note over App: User scans QR on PC/phone and installs the ZIP via Xbox Device Portal (:11443)
```

- Detection uses the 4-part version in the asset name when present (more precise
  than the tag), else the tag (`v0.2.0` becomes `0.2.0.0`). Code: `core::ParseSelfUpdateRelease` + `Store::DoCheckSelfUpdate`.
- **Why in-place `PackageManager` self-update is disabled on Xbox Dev Mode
  (measured live on retail Xbox Series X, 2026-12-31):**
  1. `DeferRegistrationWhenPackagesAreInUse = true` (`0.9.0.17 -> 0.9.1.18`)
     staged `0.9.1.18` only under `NT AUTHORITY\SYSTEM`; neither
     `CoreApplication::RequestRestartAsync` nor relaunching from Dev Home
     completed user registration.
  2. `ForceTargetAppShutdown = true` (`0.9.1.19 -> 0.9.2.20`) registered
     `0.9.2.20` only for `XBOX\UserMgr2` while leaving `0.9.1.19` registered for
     `XBOX\DefaultAccount` (Device Portal installs for both users, whereas a
     non-admin AppContainer cannot register for `DefaultAccount`). Launching
     then failed with `0x80073D06` (`ERROR_INSTALL_PACKAGE_DOWNGRADE`), and
     even after removing `0.9.1.19`, launching a `UserMgr2`-only package failed
     with `0x8D160120`.
  3. Therefore, `Update now` opens the QR Code overlay for the GitHub release
     and `Store::DoInstall` safely refuses installing `XBHomebrewVault.Uwp` over
     itself so the Dev Home tile can never be bricked.

## Publishing a release

1. Update `version.txt` (major.minor.patch) and `src/XBVault/build_number.txt` (4th part), then commit.
2. Choose one of three release flows in `.github/workflows/release.yml` (runs on `windows-2025`):
   - **Pre-release (manual):** run the **UWP (Xbox)** workflow via `workflow_dispatch` with `release=true` and `prerelease=true`, or push a pre-release tag such as `v0.9.0-pre.1`.
   - **Stable release (draft first):** push a tag such as `v0.9.0.18` (or `v0.9.0`). CI validates manifest/locales/assets, builds and audits the Release MSIX, verifies `UiPreview`, packages `XBHomebrewVault-UWP_<a.b.c.d>_x64.zip` + `_symbols.zip`, and creates a **draft** GitHub release. Publish the draft after validating the build on Xbox to trigger in-app self-update.

The publisher subject (`CN=XBHomebrewVault Dev`) must never change, otherwise the package family name
changes and the update would install side by side.

## Verify on a console (M1)

- [ ] Install an older build, publish (or fake) a newer release, and check that the badge appears.
- [ ] Update now: the job reaches "Update ready: restart to finish" and the app keeps running.
- [ ] Restart now: `RequestRestartAsync` either relaunches the new version, or the app exits and the new version starts from the tile.
- [ ] Record whether `DeferRegistrationWhenPackagesAreInUse` and `RequestRestartAsync` work on Xbox in `platform-rules.md`.
