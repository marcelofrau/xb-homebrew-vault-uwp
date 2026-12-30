// App data folders and string helpers.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace xbv::paths {

std::wstring InstalledLocation();  // read-only package folder (fonts, assets)
std::wstring LocalState();         // settings, logs
std::wstring LocalCache();         // catalog cache, image cache (not roamed, not backed up)
std::wstring TempState();          // download staging: TempState\staging\<job-id>\

bool EnsureDirectory(const std::wstring& path);
void RemoveTree(const std::wstring& path);

// Free bytes on the volume that holds `path` (0 on failure).
uint64_t FreeBytes(const std::wstring& path);

// AddPackageAsync needs file:/// URIs with forward slashes (docs/package-install.md).
std::wstring ToFileUri(const std::wstring& path);

std::string ToUtf8(std::wstring_view w);
std::wstring ToWide(std::string_view s);

// Stable 64-bit FNV-1a hash rendered as hex, used for cache file names.
std::string HashHex(std::string_view s);

}  // namespace xbv::paths
