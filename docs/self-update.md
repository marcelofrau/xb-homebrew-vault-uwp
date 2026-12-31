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
    App->>PM: AddPackageByUriAsync(file:///..., AddPackageOptions{ DeferRegistrationWhenPackagesAreInUse = true })
    PM-->>App: ok, IsRegistered = false (staged, waits for us to close)
    App->>App: "Update ready: restart to finish" -> Restart now
    App->>App: CoreApplication::RequestRestartAsync (else CoreApplication::Exit)
    Note over PM: registration completes when the old process exits; next launch runs the new version
```

- Detection uses the 4-part version in the asset name when present (more precise
  than the tag), else the tag (`v0.2.0` becomes `0.2.0.0`). Code: `Store::DoCheckSelfUpdate`.
- Any install path (catalog entry, URL, USB file) that turns out to be this
  app's identity takes the self-update route (`Store::DoInstall`, step 5).
- If `AddPackageOptions` / deferral is unavailable, the code falls back to
  `ForceApplicationShutdown`. The app is then closed by the deployment and the
  user relaunches it from the tile.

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
