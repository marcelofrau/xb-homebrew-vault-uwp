# Package install on the console

Everything here uses `Windows.Management.Deployment.PackageManager` with the
restricted capability `rescap:packageManagement`, measured on a retail Series X
(OS `26100.9691`) by `xbox-uwp-lab` (`docs/native-package-management.md:58-72`
in that repo). No Device Portal, no loopback exemption, no SSH.

| Operation | Call | Measured result (lab) |
| --- | --- | --- |
| List | `FindPackagesForUser(L"")` | `0x00000000`, 55 packages, < 50 ms |
| List all users | `FindPackages()` | `0x80070005`, admin only: don't use it |
| Install from `http://` | `AddPackageAsync("http://...")` | `0x80073CF0`: always download first |
| Install from file | `AddPackageAsync("file:///Q:/.../x.msix", deps, ForceApplicationShutdown)` | `0x00000000`, ~4.9 s, self-signed package, no prior cert trust |
| Uninstall | `RemovePackageAsync(fullName)` | `0x00000000`, ~3.7 s |
| Launch | `Package.GetAppListEntriesAsync()` then `LaunchAsync()` | `0x00000000` |

Implementation: `Platform/PackageService.cpp`. Orchestration: `Services/Store.cpp` (`DoInstall`).

## Rules

1. **Download to `TempState\staging\<job>\` first**, then pass `file:///` URIs
   with forward slashes (`paths::ToFileUri`).
2. **Check free space before staging.** We refuse below 1 GiB. `0x80070070`
   (disk full) otherwise aborts mid-install (lab `docs/xb-vault-uwp-plan.md:153`).
3. **Always delete the staging folder**, on success and on failure.
   Settings > Clear download cache wipes `TempState\staging`.
4. Pass dependencies (`VCLibs`, `UI.Xaml`, ...) as the second argument, filtered
   to x64/neutral. Zips are extracted with only package files kept and
   `Dependencies\arm*`/`x86` dropped (`Platform/Zip.cpp`).
5. **Self-update**: the package's own `AppxManifest.xml` is read first
   (`pkg::ReadIdentity`). If it is this app, the install uses
   `AddPackageByUriAsync` with `DeferRegistrationWhenPackagesAreInUse`, so the
   app isn't killed mid-install, then offers a restart. See [self-update.md](self-update.md).
6. **Cancel**: downloads stop at the next 1 MiB chunk. Once `AddPackageAsync`
   runs, the job can't be cancelled.
7. **Install from USB**: the file is installed in place. If the deployment
   service refuses it (`0x80070005` / `0x80073CF0`), it is copied to staging
   with `CopyFileFromAppW` and retried.
8. Registration is per user. Duplicate identities can appear; keep the highest
   version (`Store::RebuildMatches`).

## Error hints (`pkg::HintFor`)

| HRESULT | Meaning | Shown to the user |
| --- | --- | --- |
| `0x80070070` | ERROR_DISK_FULL | Not enough space on the console |
| `0x80073CF0` | open package failed | corrupt download or http:// URI |
| `0x80073CF3` | dependency/conflict validation failed | missing or wrong dependency (VCLibs / UI.Xaml / .NET) |
| `0x80073CFB` | already installed with different contents | same version already installed |
| `0x80073D02` | packages in use | app is running |
| `0x800B0109` / `0x800B010A` | untrusted root / chaining | signature not trusted |
| `0x80070005` | access denied | packageManagement capability missing? |
