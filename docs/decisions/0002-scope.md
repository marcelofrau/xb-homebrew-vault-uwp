# ADR 0002: Store only, no admin, debug or file browsing (Amended for Companion Relay)

- Status: accepted (2026-12-30), amended (2026-12-31)
- Decided by: maintainer

## Decision

The app manages **installed apps and catalog apps**: browse, install, update,
uninstall, launch, a download queue, plus install from URL and from USB
(`E:\xb-vault\install`). It does **not** include a file browser (X-Files already
does that), Device Portal admin UI, process/performance/debug tools, screenshots,
crash dumps, SSH/SFTP or `checknetisolation` loopback helpers, all of which stay
in the desktop/Android app.

## 2026-12-31 Hardware Amendment — Companion Relay Mode

Live testing on a retail **Xbox Series X** (`OS 10.0.26100.9691`) proved that
in-app UWP `PackageManager` APIs (`AddPackageByUriAsync`, `AddPackageAsync`,
`RequestAddPackageAsync`, `ProvisionPackageForAllUsersAsync`, with and without
`runFullTrust`) only register packages for `XBOX\UserMgr2`, never for
`XBOX\DefaultAccount`. Packages lacking `DefaultAccount` registration do not
appear in Dev Home and fail to launch (`LaunchAsync() -> false`, Dev Home
`0x80070490`, Device Portal `0x8D160120`) even after a console reboot.

To keep **zero SSH and zero loopback exemptions** while delivering 100% working
install/update/uninstall/self-update on the console:

- **XB Homebrew Vault Desktop / Android (`>= 3.0.0`)** automatically exposes a
  token-authenticated, whitelisted LAN Device Portal Relay (`TCP :8766`,
  UDP discovery `:8767`, push handshake to Xbox `:8765/api/relay/register`)
  whenever connected to the console.
- **XB Homebrew Vault UWP** pairs automatically over normal LAN
  (`privateNetworkClientServer`), forwards package deployment & removal through
  the Companion Relay (registering packages for `DefaultAccount + UserMgr2`),
  and cleanly disables install/update/uninstall with an interactive QR pairing
  guide when no Companion is connected.
- See [docs/relay-protocol.md](../relay-protocol.md) and
  [docs/relay-guide.md](../relay-guide.md).

## Consequences

- Zero SSH and zero `checknetisolation loopbackexempt`; survives console reboots.
- Browsing, search, update checking, and launching already-installed apps work
  standalone without any companion.
- Full install, update, self-update, and uninstall require XB Homebrew Vault
  Desktop or Android (`>= 3.0.0`) open on the same LAN.
- Install-from-USB stays scoped to `<USB>:\xb-vault\install` (`.msix/.appx/.zip`),
  not a general file browser.
