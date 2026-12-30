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
    std::vector<std::thread> threads;
    std::vector<std::vector<LocalFile>> perDrive(23);  // D..Z
    for (int i = 0; i < 23; ++i) {
        threads.emplace_back([i, maxDepth, maxResults, &perDrive] {
            const std::wstring root = std::wstring(1, static_cast<wchar_t>(L'D' + i)) + L":";
            // D: holds the dev partition; only DevelopmentFiles is ours to read there.
            const std::wstring start = i == 0 ? root + L"\\DevelopmentFiles" : root;
            Walk(start, maxDepth, maxResults, perDrive[static_cast<size_t>(i)]);
        });
    }
    for (auto& t : threads) t.join();

    std::vector<LocalFile> all;
    for (auto& v : perDrive)
        for (auto& f : v)
            if (all.size() < maxResults) all.push_back(std::move(f));
    std::sort(all.begin(), all.end(), [](const LocalFile& a, const LocalFile& b) { return a.path < b.path; });
    XBV_LOG_INFO("local package scan: %zu file(s)", all.size());
    return all;
}

bool CopyPackageFile(const std::wstring& from, const std::wstring& to) {
    return CopyFileFromAppW(from.c_str(), to.c_str(), FALSE) != 0;
}

}  // namespace xbv::files
