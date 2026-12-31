#include "pch.h"
#include "Platform/Paths.h"

#include <fileapifromapp.h>
#include <mutex>
#include <thread>

using namespace winrt;
using namespace winrt::Windows::Storage;

namespace xbv::paths {

namespace {

std::mutex g_storageMutex;
bool g_storageInitialized = false;
std::wstring g_localStateOverride;
std::wstring g_externalRoot;
std::vector<std::string> g_probeNotes;

bool IsDirectoryFromApp(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExFromAppW(path.c_str(), GetFileExInfoStandard, &fad)) return false;
    return (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool TestWritableDir(const std::wstring& dir) {
    if (!EnsureDirectory(dir)) return false;
    const std::wstring probe = dir + L"\\.xbv_probe_" + std::to_wstring(GetCurrentProcessId());
    HANDLE h = CreateFile2FromAppW(probe.c_str(), GENERIC_WRITE, 0, CREATE_ALWAYS, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    const char marker[4] = {'X', 'B', 'V', '\n'};
    DWORD written = 0;
    const BOOL ok = WriteFile(h, marker, sizeof(marker), &written, nullptr) && written == sizeof(marker);
    CloseHandle(h);
    DeleteFileFromAppW(probe.c_str());
    return ok != 0;
}

void ScaffoldVaultFolders(const std::wstring& root) {
    EnsureDirectory(root);
    EnsureDirectory(root + L"\\install");
    EnsureDirectory(root + L"\\logs");
    EnsureDirectory(root + L"\\config");
}

#ifndef XBV_UI_PREVIEW
struct DriveProbeResult {
    wchar_t letter = 0;
    bool present = false;
    bool hadExistingRoot = false;
    bool hadExistingConfig = false;
    bool writable = false;
    DWORD lastError = 0;
};

std::wstring ProbeExternalDrives(std::vector<std::string>& notes) {
    // On Xbox Dev Mode: C: is OS, D: is the internal Dev Mode partition (DevelopmentFiles),
    // and E:..Z: are external USB / HDD drives (E: is the first attached USB volume).
    // Probe in parallel because denied drive letters cost ~210 ms each on retail Xbox.
    constexpr int kDriveCount = 22;  // E..Z
    std::vector<DriveProbeResult> results(kDriveCount);
    std::vector<std::thread> threads;
    threads.reserve(kDriveCount);
    for (int i = 0; i < kDriveCount; ++i) {
        threads.emplace_back([i, &results] {
            DriveProbeResult& r = results[static_cast<size_t>(i)];
            r.letter = static_cast<wchar_t>(L'E' + i);
            const std::wstring driveRoot = std::wstring(1, r.letter) + L":\\";
            if (!IsDirectoryFromApp(driveRoot)) {
                r.lastError = GetLastError();
                return;
            }
            r.present = true;
            const std::wstring vaultRoot = std::wstring(1, r.letter) + L":\\xb-vault";
            r.hadExistingRoot = IsDirectoryFromApp(vaultRoot);
            r.hadExistingConfig = FileExists(vaultRoot + L"\\config\\settings.json");
            r.writable = TestWritableDir(vaultRoot);
            if (!r.writable) r.lastError = GetLastError();
        });
    }
    for (auto& t : threads) t.join();

    int chosen = -1;
    for (int pass = 0; pass < 3 && chosen < 0; ++pass) {
        for (int i = 0; i < kDriveCount; ++i) {
            const auto& r = results[static_cast<size_t>(i)];
            if (!r.writable) continue;
            if (pass == 0 && r.hadExistingConfig) { chosen = i; break; }
            if (pass == 1 && r.hadExistingRoot) { chosen = i; break; }
            if (pass == 2) { chosen = i; break; }
        }
    }

    for (const auto& r : results) {
        if (!r.present) continue;
        char buf[160];
        snprintf(buf, sizeof(buf), "storage: detected drive %c:\\ (writable=%s, existingRoot=%s, existingConfig=%s, err=%lu)",
                 static_cast<char>(r.letter), r.writable ? "yes" : "no", r.hadExistingRoot ? "yes" : "no",
                 r.hadExistingConfig ? "yes" : "no", static_cast<unsigned long>(r.lastError));
        notes.emplace_back(buf);
    }

    if (chosen >= 0) {
        const std::wstring root = std::wstring(1, results[static_cast<size_t>(chosen)].letter) + L":\\xb-vault";
        ScaffoldVaultFolders(root);
        notes.push_back("storage: selected external vault root " + ToUtf8(root) + " (install/logs/config ready)");
        return root;
    }
    notes.push_back("storage: no writable external USB drive found (E:..Z:); using LocalState");
    return {};
}
#endif

}  // namespace

std::wstring InstalledLocation() {
    return std::wstring(winrt::Windows::ApplicationModel::Package::Current().InstalledLocation().Path());
}

std::wstring LocalState() {
    {
        std::lock_guard lock(g_storageMutex);
        if (!g_localStateOverride.empty()) return g_localStateOverride;
    }
    return std::wstring(ApplicationData::Current().LocalFolder().Path());
}

std::wstring LocalCache() { return std::wstring(ApplicationData::Current().LocalCacheFolder().Path()); }

std::wstring TempState() { return std::wstring(ApplicationData::Current().TemporaryFolder().Path()); }

void InitStorage() {
    std::lock_guard lock(g_storageMutex);
    if (g_storageInitialized) return;
    g_probeNotes.clear();
#ifndef XBV_UI_PREVIEW
    g_externalRoot = ProbeExternalDrives(g_probeNotes);
#else
    g_probeNotes.push_back("storage: desktop preview/test mode; external drive sweep skipped");
#endif
    g_storageInitialized = true;
}

bool RefreshExternalStorage() {
    std::lock_guard lock(g_storageMutex);
#ifndef XBV_UI_PREVIEW
    if (!g_externalRoot.empty() && TestWritableDir(g_externalRoot)) {
        ScaffoldVaultFolders(g_externalRoot);
        return true;
    }
    std::vector<std::string> notes;
    g_externalRoot = ProbeExternalDrives(notes);
    for (auto& n : notes) g_probeNotes.push_back(std::move(n));
    g_storageInitialized = true;
#endif
    return !g_externalRoot.empty();
}

void InitStorageForTest(const std::wstring& externalRootOrEmpty, const std::wstring& localStateOverride) {
    std::lock_guard lock(g_storageMutex);
    g_probeNotes.clear();
    g_localStateOverride = localStateOverride;
    if (!localStateOverride.empty()) EnsureDirectory(localStateOverride);
    g_externalRoot.clear();
    if (!externalRootOrEmpty.empty() && TestWritableDir(externalRootOrEmpty)) {
        ScaffoldVaultFolders(externalRootOrEmpty);
        g_externalRoot = externalRootOrEmpty;
        g_probeNotes.push_back("storage: test external root " + ToUtf8(externalRootOrEmpty));
    } else if (!externalRootOrEmpty.empty()) {
        g_probeNotes.push_back("storage: test external root not writable; falling back to LocalState");
    } else {
        g_probeNotes.push_back("storage: test mode LocalState only");
    }
    g_storageInitialized = true;
}

bool HasExternalStorage() {
    std::lock_guard lock(g_storageMutex);
    return !g_externalRoot.empty();
}

std::wstring ExternalRoot() {
    std::lock_guard lock(g_storageMutex);
    return g_externalRoot;
}

std::wstring ExternalInstallDir() {
    const std::wstring root = ExternalRoot();
    return root.empty() ? std::wstring{} : root + L"\\install";
}

std::wstring ExternalConfigDir() {
    const std::wstring root = ExternalRoot();
    return root.empty() ? std::wstring{} : root + L"\\config";
}

std::wstring ExternalLogsDir() {
    const std::wstring root = ExternalRoot();
    return root.empty() ? std::wstring{} : root + L"\\logs";
}

std::wstring LocalConfigPath() { return LocalState() + L"\\settings.json"; }

std::wstring LocalLogsDir() { return LocalState() + L"\\logs"; }

std::wstring ActiveLogsDir() {
    const std::wstring ext = ExternalLogsDir();
    return ext.empty() ? LocalLogsDir() : ext;
}

std::wstring ActiveConfigPath() {
    const std::wstring ext = ExternalConfigDir();
    return ext.empty() ? LocalConfigPath() : ext + L"\\settings.json";
}

std::string StorageSummary() {
    const std::wstring ext = ExternalRoot();
    return ext.empty() ? "LocalState" : ToUtf8(ext) + " (USB)";
}

std::vector<std::string> StorageProbeNotes() {
    std::lock_guard lock(g_storageMutex);
    return g_probeNotes;
}

bool EnsureDirectory(const std::wstring& path) {
    if (path.empty()) return false;
    if (IsDirectoryFromApp(path)) return true;
    const size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos && slash > 2) EnsureDirectory(path.substr(0, slash));
    if (CreateDirectoryFromAppW(path.c_str(), nullptr)) return true;
    const DWORD err = GetLastError();
    if (err == ERROR_ALREADY_EXISTS) return true;
    return CreateDirectoryW(path.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS;
}

void RemoveTree(const std::wstring& path) {
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileExFromAppW((path + L"\\*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, 0);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            const std::wstring name = fd.cFileName;
            if (name == L"." || name == L"..") continue;
            const std::wstring child = path + L"\\" + name;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                RemoveTree(child);
            } else {
                DeleteFileFromAppW(child.c_str());
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryFromAppW(path.c_str());
}

bool FileExists(const std::wstring& path) {
    if (path.empty()) return false;
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExFromAppW(path.c_str(), GetFileExInfoStandard, &fad)) return false;
    return (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

uint64_t FileSize(const std::wstring& path) {
    if (path.empty()) return 0;
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExFromAppW(path.c_str(), GetFileExInfoStandard, &fad)) return 0;
    if (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return 0;
    return (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
}

bool DeleteFilePath(const std::wstring& path) {
    if (path.empty()) return false;
    return DeleteFileFromAppW(path.c_str()) != 0;
}

bool ReadFileBytes(const std::wstring& path, std::string& out) {
    out.clear();
    if (path.empty()) return false;
    HANDLE h = CreateFile2FromAppW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, OPEN_EXISTING,
                                   nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0) {
        CloseHandle(h);
        return false;
    }
    out.resize(static_cast<size_t>(sz.QuadPart));
    size_t offset = 0;
    while (offset < out.size()) {
        const DWORD chunk = static_cast<DWORD>((std::min)(out.size() - offset, size_t{1u << 20}));
        DWORD got = 0;
        if (!ReadFile(h, out.data() + offset, chunk, &got, nullptr) || got == 0) {
            CloseHandle(h);
            out.clear();
            return false;
        }
        offset += got;
    }
    CloseHandle(h);
    return true;
}

bool WriteFileBytesAtomic(const std::wstring& path, std::string_view data) {
    if (path.empty()) return false;
    const size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos && slash > 2) EnsureDirectory(path.substr(0, slash));
    const std::wstring tmp = path + L".tmp." + std::to_wstring(GetCurrentThreadId());
    HANDLE h = CreateFile2FromAppW(tmp.c_str(), GENERIC_WRITE, 0, CREATE_ALWAYS, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    size_t offset = 0;
    bool ok = true;
    while (offset < data.size()) {
        const DWORD chunk = static_cast<DWORD>((std::min)(data.size() - offset, size_t{1u << 20}));
        DWORD wrote = 0;
        if (!WriteFile(h, data.data() + offset, chunk, &wrote, nullptr) || wrote != chunk) {
            ok = false;
            break;
        }
        offset += wrote;
    }
    if (ok) FlushFileBuffers(h);
    CloseHandle(h);
    if (!ok) {
        DeleteFileFromAppW(tmp.c_str());
        return false;
    }
    DeleteFileFromAppW(path.c_str());
    if (MoveFileFromAppW(tmp.c_str(), path.c_str())) return true;
    const bool copied = CopyFileFromAppW(tmp.c_str(), path.c_str(), FALSE) != 0;
    DeleteFileFromAppW(tmp.c_str());
    return copied;
}

uint64_t FreeBytes(const std::wstring& path) {
    ULARGE_INTEGER freeToCaller{};
    if (GetDiskFreeSpaceExW(path.c_str(), &freeToCaller, nullptr, nullptr)) return freeToCaller.QuadPart;
    return 0;
}

std::wstring ToFileUri(const std::wstring& path) {
    std::wstring uri = L"file:///";
    for (wchar_t c : path) uri.push_back(c == L'\\' ? L'/' : c);
    return uri;
}

std::string ToUtf8(std::wstring_view w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring ToWide(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::string HashHex(std::string_view s) {
    uint64_t h = 1469598103934665603ull;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ull;
    }
    char buf[17];
    snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(h));
    return buf;
}

}  // namespace xbv::paths
