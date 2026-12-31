# XB Homebrew Vault Companion Relay Protocol (v1)

Technical specification for the automatic LAN pairing and Device Portal relay
between **XB Homebrew Vault (Desktop / Android `>= 3.0.0`)** and
**XB Homebrew Vault UWP (`>= 0.9.4`)** on Xbox Series X|S Developer Mode.

## Why a Companion Relay is needed (Hardware Measurements)

Measured live on a retail **Xbox Series X** (`OS 10.0.26100.9691`, 2026-12-31):

- Native in-app `Windows.Management.Deployment.PackageManager` (`AddPackageByUriAsync`,
  `AddPackageAsync`, `RequestAddPackageAsync`, `RegisterPackageByFullNameAsync`,
  `ProvisionPackageForAllUsersAsync`, with and without `runFullTrust`) only
  registers packages for `XBOX\UserMgr2` (SID `-1004`), never for
  `XBOX\DefaultAccount` (SID `-503`).
- Packages registered only for `UserMgr2` do not appear in Dev Home, fail to
  launch from Dev Home (`0x80070490`), fail `AppListEntry::LaunchAsync()`
  (`false`), and fail Device Portal launch (`0x8D160120`), even after a full
  console reboot.
- Xbox OS WFP firewall drops cross-process loopback connections from UWP apps
  to `127.0.0.1:11443` and `<xbox-lan-ip>:11443` (`WSAETIMEDOUT`) unless a
  temporary `checknetisolation loopbackexempt` is applied via SSH (lost on reboot).
- **Solution:** XB Homebrew Vault Desktop/Android already connects to the console's
  Device Portal (`https://<xbox-ip>:11443`) over the LAN. By exposing a tiny,
  token-authenticated HTTP relay on LAN port `8766`, the Xbox UWP app calls the
  companion over normal LAN (`privateNetworkClientServer`) — **zero SSH, zero
  loopback exemption, survives reboots, and registers every app for both
  `DefaultAccount` and `UserMgr2`**.

## Discovery & Pairing Flow

```mermaid
sequenceDiagram
    participant Xbox as XB Homebrew Vault (UWP :8765)
    participant LAN as LAN Broadcast (UDP :8767)
    participant Comp as Companion (Desktop/Android :8766)
    participant WDP as Xbox Device Portal (:11443)

    Note over Comp,WDP: 1. Companion connects to Xbox Device Portal
    Comp->>WDP: GET /api/os/info (Basic Auth)
    WDP-->>Comp: 200 OK
    Comp->>Comp: Start Relay TCP :8766 + generate 32-hex X-Relay-Token

    Note over Comp,Xbox: 2a. Push Handshake (instant if Xbox app is open)
    Comp->>Xbox: POST /api/relay/register {relayUrl, token, hostName, platform, version}
    Xbox-->>Comp: 200 OK {ok: true}

    Note over Xbox,Comp: 2b. UDP Auto-Discovery (instant if Xbox app opens later)
    Xbox->>LAN: UDP broadcast :8767 {"type":"xbv-discover","xboxPort":8765}
    Comp-->>Xbox: UDP reply {"type":"xbv-relay-offer","relayUrl","token","hostName","platform","version"}
    Comp->>Xbox: POST /api/relay/register {...}

    Note over Xbox,WDP: 3. Install / Update / Uninstall via Relay
    Xbox->>Comp: POST /relay/wdp/api/app/packagemanager/package?package=... (X-Relay-Token + multipart)
    Comp->>WDP: POST /api/app/packagemanager/package?package=... (Basic Auth + CSRF)
    WDP-->>Comp: 200 OK
    Comp-->>Xbox: 200 OK
    loop Poll install state
        Xbox->>Comp: GET /relay/wdp/api/app/packagemanager/state (X-Relay-Token)
        Comp->>WDP: GET /api/app/packagemanager/state
        WDP-->>Comp: 200/204 JSON state
        Comp-->>Xbox: 200/204 JSON state
    end
```

## Ports

| Port | Proto | Owner | Purpose |
| --- | --- | --- | --- |
| `8765` | TCP | Xbox UWP | Receives `/api/relay/register`, `/api/relay/unregister`, serves `GET /api/relay` |
| `8766` | TCP | Companion (Desktop/Android) | Authenticated HTTP Device Portal relay (`X-Relay-Token` required) |
| `8767` | UDP | Companion listens / Xbox broadcasts | Zero-config LAN auto-discovery (`xbv-discover` -> `xbv-relay-offer`) |

## Endpoints

### 1. Xbox UWP (`http://<xbox-ip>:8765`)

- `POST /api/relay/register`
  ```json
  {
    "relayUrl": "http://192.168.1.50:8766",
    "token": "a1b2c3d4...",
    "hostName": "Marcelo-PC",
    "platform": "desktop",
    "version": "3.0.0"
  }
  ```
- `POST /api/relay/unregister` — clears active relay if token matches (or empty).
- `GET /api/relay` — returns current relay state (`connected`, `relayUrl`, `hostName`, `platform`, `version`, `source`).

### 2. Companion Relay (`http://<companion-ip>:8766`)

All endpoints require header `X-Relay-Token: <token>` (returns `401 Unauthorized` on mismatch).

- `GET /relay/ping` -> `200 OK`:
  ```json
  {
    "ok": true,
    "hostName": "Marcelo-PC",
    "platform": "desktop",
    "version": "3.0.0",
    "xboxIp": "10.0.0.98",
    "xboxConnected": true,
    "fullWdp": true,
    "mode": "full-wdp",
    "capabilities": ["packages", "filesystem", "wdp-full", "streaming", "smb"]
  }
  ```
- **Multi-app UDP `:8767` discovery (`"xboxPort": 0`):** Secondary Xbox UWP apps (such as **X-Files**) that do not bind `:8765` send `{"type":"xbv-discover","xboxPort":0}`. Companion replies unicast `xbv-relay-offer` directly to the sender's UDP endpoint and skips HTTP push to `:8765/api/relay/register`.
- `GET|HEAD|POST|PUT|DELETE|PATCH|OPTIONS /relay/wdp/<wdp-path>[?<query>]`
  - **Full transparent LAN Device Portal forwarding (verbatim query strings):** Any valid relative path on the
    configured Xbox Device Portal (`/api/*`, `/ext/*`) is forwarded transparently with query strings preserved
    verbatim (percent-encoded backslashes `%5C` in `path=%5C...` are never unescaped or rewritten to `/`).
  - Supported XBVault & X-Files routes include:
    - `GET    /relay/wdp/api/app/packagemanager/packages`
    - `GET    /relay/wdp/api/app/packagemanager/state`
    - `POST   /relay/wdp/api/app/packagemanager/package?package=...` (streams `multipart/form-data`)
    - `DELETE /relay/wdp/api/app/packagemanager/package?package=...`
    - `POST   /relay/wdp/api/taskmanager/app?appid=...&package=...`
    - `GET    /relay/wdp/api/filesystem/apps/knownfolders`
    - `GET    /relay/wdp/api/filesystem/apps/files?knownfolderid=...&packagefullname=...&path=...`
    - `GET    /relay/wdp/api/filesystem/apps/file?knownfolderid=...&filename=...&packagefullname=...&path=...` (streaming response preserving `Content-Length`)
    - `POST   /relay/wdp/api/filesystem/apps/file?knownfolderid=...&packagefullname=...&path=...&extract=false` (streaming `multipart/form-data`)
    - `DELETE /relay/wdp/api/filesystem/apps/file?knownfolderid=...&filename=...&packagefullname=...&path=...`
    - `POST   /relay/wdp/api/filesystem/apps/rename?knownfolderid=...&filename=...&newfilename=...&packagefullname=...&path=...` (empty body + CSRF)
    - `POST   /relay/wdp/api/filesystem/apps/folder?knownfolderid=...&newfoldername=...&packagefullname=...&path=...` (empty body + CSRF)
    - `GET    /relay/wdp/ext/smb/developerfolder`
  - Companion automatically injects Device Portal Basic Auth, refreshes `X-CSRF-Token`
    for mutating (`POST`/`PUT`/`DELETE`/`PATCH`) calls, accepts the console's self-signed
    TLS certificate, passes safe headers (`Range`, `Accept`, `Content-Disposition`,
    `Content-Range`, `ETag`), and streams both request and response bodies end-to-end
    without buffering large packages or files in RAM.
  - Open-proxy / scheme-injection targets (`//host`, `http://...`, CR/LF) are rejected with HTTP `400`.

## Security Model

- Ephemeral 128-bit random session token (`X-Relay-Token`, constant-time check) generated per Companion session.
- Relay is only active while Companion is connected to the console's Device Portal; closing or disconnecting immediately sends `/api/relay/unregister` and closes the listener.
- Strictly scoped to relative paths on the already-paired Xbox Device Portal (never an open proxy).
- LAN-only (`privateNetworkClientServer`); no internet exposure and Device Portal credentials never leave the Companion.
