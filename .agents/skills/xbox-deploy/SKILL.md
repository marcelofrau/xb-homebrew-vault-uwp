---
name: xbox-deploy
description: >-
  Build, version-bump, sign, deploy and launch xb-homebrew-vault-uwp on an Xbox
  in Dev Mode, plus the tile-launch verification checklist. Use when asked to
  deploy, install on the console, test on hardware, or ship a build.
---

# Xbox deploy

## Build

```powershell
pwsh -NoProfile -File scripts/build.ps1 -Bump     # signed .msix, 4th version part +1, import audit
```

## Deploy

Either Visual Studio 2026 (XBVault > Debugging > Remote Machine = Xbox IP,
Universal (Unencrypted Protocol), pair with the Dev Home PIN, then F5) or:

```powershell
pwsh -NoProfile -File scripts/deploy-xbox.ps1 -XboxIp 192.168.x.x -User <u> -Pass <p>
```

The script uploads via Device Portal `:11443`, waits for registration and
launches the app. Credentials: parameters or a gitignored `.env`
(`XBOX_IP`, `XBOX_USER`, `XBOX_PASS`). Never commit them.

## Tile-launch checklist (the real test)

1. Close the app. In Dev Home, select XB Homebrew Vault and launch it from the tile (no debugger).
2. First frame within a few seconds, blades and bars visible, and the catalog loads (or shows the offline line).
3. Gamepad: LB/RB blades, LT/RT tabs, A opens details, B closes, and B never exits the app.
4. Install a small catalog app, watch Downloads, then Launch from Installed and Uninstall.
5. Reboot the console and repeat step 1 (no loopback exemption or Device Portal session needed).
6. Pull `LocalState\logs\xbvault.log` (Device Portal file explorer) if anything fails.

Record outcomes in `docs/platform-rules.md` and `docs/roadmap.md` with the console model and OS build.
