// Winsock2 LAN Companion Relay client: UDP auto-discovery + streaming HTTP/1.1
// multipart package upload, WDP state polling, uninstall and launch.
//
// Blocking calls — run on worker threads only (never on the UI thread).
#pragma once

#include "Core/Installed.h"
#include "Core/RelayProtocol.h"
#include "Platform/PackageService.h"

#include <atomic>
#include <functional>
#include <string>
#include <vector>

namespace xbv::relay {

// Broadcasts an `xbv-discover` UDP packet on port 8767 and waits up to `timeoutMs`
// for a Companion Relay (`xbv-relay-offer`) response on the local network.
bool DiscoverOnce(uint16_t xboxPort, std::string_view appVersion, core::RelayInfo& out, int timeoutMs = 1200);

// Verifies that `info.relayUrl` is reachable, accepts `info.token`, and is connected to the Xbox.
bool Ping(const core::RelayInfo& info, core::RelayInfo& updated, std::string& error);

// Lists installed packages via the Relay's whitelisted Device Portal packages endpoint.
std::vector<core::InstalledPackage> ListInstalled(const core::RelayInfo& info, std::string& error);

// Streams `mainPath` + `depPaths` as multipart/form-data to the Relay (0..55% progress),
// then polls Device Portal install state until completion (55..100% progress).
pkg::Result InstallPackage(const core::RelayInfo& info, const std::wstring& mainPath,
                           const std::vector<std::wstring>& depPaths,
                           const std::function<void(double)>& progress01,
                           const std::function<bool()>& isCancelled = {});

// Uninstalls a package cleanly from both DefaultAccount and UserMgr2 via the Relay.
pkg::Result UninstallPackage(const core::RelayInfo& info, const std::string& fullName);

// Launches an installed app via Device Portal through the Relay (fallback when native LaunchAsync returns false).
pkg::Result LaunchApp(const core::RelayInfo& info, const std::string& aumid, const std::string& fullName);

}  // namespace xbv::relay
