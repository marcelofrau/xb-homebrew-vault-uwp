#include "pch.h"
#include "Platform/LocalFiles.h"
#include "Core/AssetClassifier.h"
#include "Platform/Log.h"
#include "Platform/Paths.h"

#include <fileapifromapp.h>

namespace xbv::files {

namespace {

bool SkipFolder(const std::wstring& name) {
    static const wchar_t* kSkip[] = {L"$RECYCLE.BIN", L"System Volume Information", L"WindowsApps", L"WpSystem",
                                     L"Program Files", L"Windows", L"$WinREAgent", L"Recovery"};
    if (name.empty() || name[0] == L'.') return true;
    for (const wchar_t* s : kSkip)
        if (_wcsicmp(name.c_str(), s) == 0) return true;
    return false;
}

void Walk(const std::wstring& dir, int depthLeft, size_t maxResults, std::vector<LocalFile>& out) {
    if (out.size() >= maxResults) return;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileExFromAppW((dir + L"\\*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr,
                                       FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return;
    std::vector<std::wstring> subdirs;
    do {
        const std::wstring name = fd.cFileName;
        if (name == L"." || name == L"..") continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depthLeft > 0 && !SkipFolder(name) && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
                subdirs.push_back(dir + L"\\" + name);
            continue;
        }
        const std::string utf8 = paths::ToUtf8(name);
        if (!core::IsSupportedAssetExtension(utf8)) continue;
        LocalFile f;
        f.path = dir + L"\\" + name;
        f.name = utf8;
        f.where = paths::ToUtf8(dir);
        f.size = (static_cast<uint64_t>(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
        out.push_back(std::move(f));
    } while (out.size() < maxResults && FindNextFileW(h, &fd));
    FindClose(h);
    for (const auto& sub : subdirs) Walk(sub, depthLeft - 1, maxResults, out);
}

}  // namespace

std::vector<LocalFile> FindPackageFiles(int maxDepth, size_t maxResults) {
    // Re-probe external USB drives in case one was connected after boot, ensuring
    // <drive>:\xb-vault\{install,logs,config} exists before scanning.
    const bool hasExt = paths::RefreshExternalStorage();
    const std::wstring vaultInstall = paths::ExternalInstallDir();
    if (!hasExt || vaultInstall.empty()) {
        XBV_LOG_INFO("local package scan: no writable USB drive connected (xb-vault\\install unavailable)");
        return {};
    }

    paths::EnsureDirectory(vaultInstall);
    XBV_LOG_INFO("local package scan started: scanning '%s' (maxDepth=%d, maxResults=%zu)",
                 paths::ToUtf8(vaultInstall).c_str(), maxDepth, maxResults);

    std::vector<LocalFile> all;
    Walk(vaultInstall, maxDepth, maxResults, all);
    std::sort(all.begin(), all.end(), [](const LocalFile& a, const LocalFile& b) {
        return _stricmp(a.name.c_str(), b.name.c_str()) < 0;
    });
    XBV_LOG_INFO("local package scan finished: %zu file(s) in '%s'", all.size(),
                 paths::ToUtf8(vaultInstall).c_str());
    return all;
}

bool CopyPackageFile(const std::wstring& from, const std::wstring& to) {
    const bool ok = CopyFileFromAppW(from.c_str(), to.c_str(), FALSE) != 0;
    if (!ok) {
        XBV_LOG_WARN("CopyFileFromAppW failed (err=%lu): %s -> %s", static_cast<unsigned long>(GetLastError()),
                     paths::ToUtf8(from).c_str(), paths::ToUtf8(to).c_str());
    } else {
        XBV_LOG_DEBUG("copied package file: %s -> %s", paths::ToUtf8(from).c_str(), paths::ToUtf8(to).c_str());
    }
    return ok;
}

}  // namespace xbv::files
