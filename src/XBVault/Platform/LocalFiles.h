// Finds installable package files on USB / dev drives for "Install from USB".
// Not a file browser (ADR 0002): it only lists .msix/.appx/bundles/.zip.
//
// Uses the *FromAppW APIs (need rescap:broadFileSystemAccess; StorageFolder
// can't traverse arbitrary drives, x-files-uwp AGENTS.md:147). Drives are probed
// in parallel because a denied drive costs ~210 ms and a serial A:..Z: sweep
// stalled 21.5 s on a retail console (xbox-uwp-lab docs/xb-vault-uwp-plan.md risk table).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace xbv::files {

struct LocalFile {
    std::wstring path;
    std::string name;   // file name (UTF-8)
    std::string where;  // parent folder (UTF-8), for display
    uint64_t size = 0;
};

// Scans the dedicated `<USB>:\xb-vault\install` folder (up to `maxDepth` subfolder levels)
// for `.msix`/`.appx`/bundles/`.zip`, at most `maxResults` files. Blocking: worker threads only.
std::vector<LocalFile> FindPackageFiles(int maxDepth = 3, size_t maxResults = 400);

// CopyFileFromAppW wrapper (used when the deployment service can't read the source in place).
bool CopyPackageFile(const std::wstring& from, const std::wstring& to);

}  // namespace xbv::files
