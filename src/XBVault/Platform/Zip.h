// Release ZIP handling (miniz 3.1.0, streaming to disk).
#pragma once

#include <string>
#include <vector>

namespace xbv::zip {

struct Extracted {
    bool ok = false;
    std::string error;
    std::vector<std::wstring> files;  // full paths of extracted package files
};

// Extracts only installable entries (.msix/.appx/.msixbundle/.appxbundle and
// their Dependencies\x64\ or Dependencies\neutral\ siblings) into `destDir`,
// flattening folders. Certificates, symbols and other files are skipped.
Extracted ExtractPackages(const std::wstring& zipPath, const std::wstring& destDir);

}  // namespace xbv::zip
