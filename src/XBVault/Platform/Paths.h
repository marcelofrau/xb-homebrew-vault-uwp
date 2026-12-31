// App data folders, external USB vault layout, FromApp file helpers, and string helpers.
//
// When a writable external USB/HDD drive (E:\..Z:\) is connected, XB Homebrew Vault
// creates and uses `<drive>:\xb-vault\` with three subfolders:
//   - `install\` : drop-in .msix / .appx / bundles / .zip packages
//   - `logs\`    : active log + rotated compressed .zip archives
//   - `config\`  : settings.json (preferred over LocalState when present)
// When no writable external drive is attached, everything falls back seamlessly
// to UWP LocalState.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace xbv::paths {

std::wstring InstalledLocation();  // read-only package folder (fonts, assets)
std::wstring LocalState();         // UWP LocalState (fallback for settings and logs)
std::wstring LocalCache();         // catalog cache, image cache (not roamed, not backed up)
std::wstring TempState();          // download staging: TempState\staging\<job-id>\

// Probes connected external drives (E:\..Z:\) in parallel and creates
// `<drive>:\xb-vault\{install,logs,config}` on the first writable drive.
// Safe to call early at startup (before log::Init); diagnostic messages can be
// flushed to the logger afterwards via StorageProbeNotes().
void InitStorage();
// Re-probes external drives if none was active yet (e.g. USB plugged in after boot).
// Returns true if an external vault root is now active.
bool RefreshExternalStorage();
// Deterministic override for unit tests (never touches real drive letters).
void InitStorageForTest(const std::wstring& externalRootOrEmpty, const std::wstring& localStateOverride);

bool HasExternalStorage();
std::wstring ExternalRoot();        // e.g. "E:\\xb-vault", or empty when using LocalState only
std::wstring ExternalInstallDir();  // e.g. "E:\\xb-vault\\install", or empty
std::wstring ExternalConfigDir();   // e.g. "E:\\xb-vault\\config", or empty
std::wstring ExternalLogsDir();     // e.g. "E:\\xb-vault\\logs", or empty

std::wstring ActiveLogsDir();       // ExternalLogsDir() when USB active, else LocalState\logs
std::wstring ActiveConfigPath();    // ExternalConfigDir()\settings.json when USB active, else LocalState\settings.json
std::wstring LocalConfigPath();     // LocalState\settings.json
std::wstring LocalLogsDir();        // LocalState\logs
std::string StorageSummary();       // e.g. "E:\\xb-vault (USB)" or "LocalState"
std::vector<std::string> StorageProbeNotes();

// *FromAppW file helpers (work on both LocalState and external USB drives on Xbox Dev Mode).
bool EnsureDirectory(const std::wstring& path);
void RemoveTree(const std::wstring& path);
bool FileExists(const std::wstring& path);
uint64_t FileSize(const std::wstring& path);
bool DeleteFilePath(const std::wstring& path);
bool ReadFileBytes(const std::wstring& path, std::string& out);
bool WriteFileBytesAtomic(const std::wstring& path, std::string_view data);

// Free bytes on the volume that holds `path` (0 on failure).
uint64_t FreeBytes(const std::wstring& path);

// AddPackageAsync needs file:/// URIs with forward slashes (docs/package-install.md).
std::wstring ToFileUri(const std::wstring& path);

std::string ToUtf8(std::wstring_view w);
std::wstring ToWide(std::string_view s);

// Stable 64-bit FNV-1a hash rendered as hex, used for cache file names.
std::string HashHex(std::string_view s);

}  // namespace xbv::paths
