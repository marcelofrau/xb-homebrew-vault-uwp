// Release ZIP handling (miniz 3.1.0, streaming to disk).
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace xbv::zip {

struct Extracted {
    bool ok = false;
    bool cancelled = false;
    std::string error;
    std::vector<std::wstring> files;  // full paths of extracted package files
};

// Optional progress callback: (bytesDone, bytesTotal, currentEntryBaseName).
// Return false to cancel extraction.
using ExtractProgress = std::function<bool(uint64_t, uint64_t, const std::string&)>;

// Extracts only installable entries (.msix/.appx/.msixbundle/.appxbundle and
// their Dependencies\x64\ or Dependencies\neutral\ siblings) into `destDir`,
// flattening folders. Certificates, symbols and other files are skipped.
Extracted ExtractPackages(const std::wstring& zipPath, const std::wstring& destDir,
                          const ExtractProgress& progress = nullptr);

// Reads one entry (case-insensitive name, '/' separators) fully into `out`.
// .msix/.appx/bundles are zip files, so this reads their manifests too.
// Refuses entries larger than `maxBytes`.
bool ReadEntry(const std::wstring& zipPath, const char* entryName, std::string& out, size_t maxBytes = 4u << 20);

}  // namespace xbv::zip
