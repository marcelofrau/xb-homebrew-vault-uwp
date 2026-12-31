# Self-update

XB Homebrew Vault updates itself from the GitHub releases of
`marcelofrau/xb-homebrew-vault-uwp`. **Untested on a console**: verify it in
M1 (see the checklist below).

## Flow

```mermaid
sequenceDiagram
    participant App as XB Homebrew Vault
    participant GH as GitHub API
    participant PM as PackageManager
    App->>GH: GET /repos/marcelofrau/xb-homebrew-vault-uwp/releases/latest (at startup, and Settings > Check for app updates)
    GH-->>App: tag_name, assets[] (XBHomebrewVault-UWP_<a.b.c.d>_x64.zip)
    App->>App: newer than Package::Current().Id().Version()? -> badge "Update available"
    App->>App: user picks Update now -> normal install job (resolve, download, unzip)
    App->>App: read AppxManifest.xml from the .msix -> Identity Name == ours -> self-update
    App->>PM: AddPackageByUriAsync(file:///..., AddPackageOptions{ ForceTargetAppShutdown = true, DeferRegistrationWhenPackagesAreInUse = false })
    Note over PM: Out-of-process AppXDeploymentServer stages the MSIX, closes the old process, registers the new version for the user, and removes the old version
    App->>App: Next launch starts on the new version (and cleans TempState\staging on startup)
```

- Detection uses the 4-part version in the asset name when present (more precise
  than the tag), else the tag (`v0.2.0` becomes `0.2.0.0`). Code: `core::ParseSelfUpdateRelease` + `Store::DoCheckSelfUpdate`.
- Any install path (catalog entry, URL, USB file) that turns out to be this
  app's identity takes the self-update route (`Store::DoInstall`, step 5).
- **Measured on Xbox Series X Dev Mode (2026-12-31, 0.9.0.17 -> 0.9.1.18):**
  `DeferRegistrationWhenPackagesAreInUse = true` staged `0.9.1.18` only under
  `NT AUTHORITY\SYSTEM`, leaving `0.9.0.17` registered for `XBOX\UserMgr2` /
  `XBOX\DefaultAccount`. Neither `CoreApplication::RequestRestartAsync` nor
  relaunching from the Dev Home tile completed deferred registration.
  Self-update therefore uses `ForceTargetAppShutdown = true` with
  `DeferRegistrationWhenPackagesAreInUse = false` so `AppXDeploymentServer`
  completes user registration immediately.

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
