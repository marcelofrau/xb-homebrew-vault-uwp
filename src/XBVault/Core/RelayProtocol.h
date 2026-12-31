// Pure C++ Companion Relay protocol helpers (unit-testable, no WinRT/Win32).
// Spec: docs/relay-protocol.md
#pragma once

#include "Core/Installed.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace xbv::core {

inline constexpr const char* kRelayGuideUrl =
    "https://github.com/marcelofrau/xb-homebrew-vault-uwp/blob/main/docs/relay-guide.md";
inline constexpr const char* kCompanionReleasesUrl =
    "https://github.com/marcelofrau/xb-homebrew-vault/releases/latest";
inline constexpr uint16_t kRelayDefaultPort = 8766;
inline constexpr uint16_t kRelayDiscoveryUdpPort = 8767;

struct RelayInfo {
    bool connected = false;
    std::string relayUrl;  // e.g. "http://10.0.0.42:8766" (no trailing slash)
    std::string token;     // X-Relay-Token session secret
    std::string hostName;  // e.g. "Marcelo-PC" or "Pixel 9"
    std::string platform;  // "desktop" | "android" | ""
    std::string version;   // e.g. "3.0.0"
    std::string xboxIp;    // console IP seen by companion
    std::string source;    // "push" | "udp" | "manual"

    std::string DisplayLabel() const;
};

struct WdpInstallState {
    bool done = false;
    bool ok = false;
    bool pending = false;
    int32_t code = 0;
    std::string reason;
};

// Normalizes a user/network relay URL (adds http:// if missing, trims whitespace & trailing '/').
std::string NormalizeRelayUrl(std::string_view raw);

// Builds the UDP broadcast discovery payload sent to port 8767.
std::string BuildDiscoverPacket(uint16_t xboxPort, std::string_view appVersion);

// Parses either a UDP `xbv-relay-offer` packet or an HTTP `POST /api/relay/register` body.
bool ParseRelayOfferJson(std::string_view jsonStr, RelayInfo& out);

// Parses `GET /relay/ping` response JSON and updates hostName/platform/version/xboxIp.
bool ParsePingResponseJson(std::string_view jsonStr, RelayInfo& ioInfo);

// Parses Xbox Device Portal `GET /api/app/packagemanager/state` status + body.
WdpInstallState ParseWdpInstallState(int httpStatus, std::string_view body);

// Parses Xbox Device Portal `GET /api/app/packagemanager/packages` JSON into InstalledPackage entries.
std::vector<InstalledPackage> ParseWdpPackagesJson(std::string_view body);

// Splits "http://host:port/base" into (host, port, basePath). Returns false if invalid.
bool SplitHttpUrl(std::string_view url, std::string& host, uint16_t& port, std::string& basePath);

std::string UrlEncode(std::string_view s);
std::string Base64Encode(std::string_view s);

}  // namespace xbv::core
