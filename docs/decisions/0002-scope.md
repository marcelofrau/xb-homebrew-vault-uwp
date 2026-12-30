# ADR 0002: Store only, no admin, debug or file browsing

- Status: accepted (2026-12-30)
- Decided by: maintainer

## Decision

The app manages **installed apps and catalog apps**: browse, install, update,
uninstall, launch, a download queue, plus install from URL and from USB or a
local file. It does **not** include a file browser (X-Files already does that),
Device Portal admin, process/performance/debug tools, screenshots, crash dumps,
SSH/SFTP or loopback helpers, all of which the desktop app has.

## Consequences

- No `:11443` dependency and no loopback exemption: the app works standalone after a reboot.
- Install-from-USB uses a picker or a lister limited to `.msix/.appx/.zip`, not a general browser.
- Features that need Device Portal (cross-app saves, screenshots) stay in the desktop app.
