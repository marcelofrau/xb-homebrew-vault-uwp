#include "pch.h"
#include "TestRunner.h"
#include "Platform/Log.h"
#include "Platform/Paths.h"

#include "miniz/miniz.h"

#include <algorithm>
#include <cstdio>

using namespace xbv;

namespace {

std::vector<std::wstring> ListZipFiles(const std::wstring& dir) {
    std::vector<std::wstring> out;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileExW((dir + L"\\*.zip").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, 0);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) out.emplace_back(fd.cFileName);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::string ReadFirstZipEntry(const std::wstring& zipPath) {
    std::string raw;
    if (!paths::ReadFileBytes(zipPath, raw) || raw.empty()) return {};
    mz_zip_archive zip{};
    if (!mz_zip_reader_init_mem(&zip, raw.data(), raw.size(), 0)) return {};
    std::string content;
    if (mz_zip_reader_get_num_files(&zip) > 0) {
        size_t sz = 0;
        if (void* p = mz_zip_reader_extract_to_heap(&zip, 0, &sz, 0)) {
            content.assign(static_cast<const char*>(p), sz);
            mz_free(p);
        }
    }
    mz_zip_reader_end(&zip);
    return content;
}

}  // namespace

TEST_CASE("Paths", "converts UTF-8/UTF-16, builds file URIs, hashes deterministically, and manages trees") {
    CHECK_EQ(paths::ToUtf8(L""), std::string(""));
    CHECK_EQ(paths::ToWide(""), std::wstring(L""));

    const std::string utf8 = "Ol\xC3\xA1 Xbox \xC3\x9C" "ber";
    const std::wstring wide = paths::ToWide(utf8);
    CHECK_EQ(paths::ToUtf8(wide), utf8);

    CHECK_EQ(paths::ToFileUri(L"C:\\Temp\\App.msix"), std::wstring(L"file:///C:/Temp/App.msix"));

    const std::string h1 = paths::HashHex("https://example.invalid/icon.png");
    const std::string h2 = paths::HashHex("https://example.invalid/icon.png");
    const std::string h3 = paths::HashHex("https://example.invalid/other.png");
    CHECK_EQ(h1.size(), size_t{16});
    CHECK_EQ(h1, h2);
    CHECK_NE(h1, h3);

    CHECK_FALSE(paths::EnsureDirectory(L""));
    CHECK_FALSE(paths::FileExists(L""));
    CHECK_EQ(paths::FileSize(L""), uint64_t{0});
    CHECK_FALSE(paths::DeleteFilePath(L""));

    wchar_t tmp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmp);
    const std::wstring root = std::wstring(tmp) + L"xbv_test_paths_" + std::to_wstring(GetCurrentProcessId());
    const std::wstring nested = root + L"\\a\\b\\c";
    paths::RemoveTree(root);

    CHECK_TRUE(paths::EnsureDirectory(nested));
    CHECK_TRUE(paths::EnsureDirectory(nested));  // idempotent
    CHECK_TRUE(paths::FreeBytes(root) > 0);
    CHECK_EQ(paths::FreeBytes(L"Z:\\definitely_missing_drive_xbv_999"), uint64_t{0});

    const std::wstring file = nested + L"\\file.txt";
    CHECK_TRUE(paths::WriteFileBytesAtomic(file, "hello atomic"));
    CHECK_TRUE(paths::FileExists(file));
    CHECK_EQ(paths::FileSize(file), uint64_t{12});
    std::string readBack;
    CHECK_TRUE(paths::ReadFileBytes(file, readBack));
    CHECK_EQ(readBack, std::string("hello atomic"));
    CHECK_TRUE(paths::DeleteFilePath(file));
    CHECK_FALSE(paths::FileExists(file));

    paths::RemoveTree(root);
    CHECK_EQ(GetFileAttributesW(root.c_str()), INVALID_FILE_ATTRIBUTES);
}

TEST_CASE("Paths", "scaffolds external USB xb-vault folders and falls back to LocalState when absent") {
    wchar_t tmp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmp);
    const std::wstring base = std::wstring(tmp) + L"xbv_test_storage_" + std::to_wstring(GetCurrentProcessId());
    const std::wstring localDir = base + L"\\local";
    const std::wstring usbVault = base + L"\\usb\\xb-vault";
    paths::RemoveTree(base);

    // 1) With writable external root -> creates install/, logs/, config/ and prefers USB paths.
    paths::InitStorageForTest(usbVault, localDir);
    CHECK_TRUE(paths::HasExternalStorage());
    CHECK_EQ(paths::ExternalRoot(), usbVault);
    CHECK_EQ(paths::ExternalInstallDir(), usbVault + L"\\install");
    CHECK_EQ(paths::ExternalConfigDir(), usbVault + L"\\config");
    CHECK_EQ(paths::ExternalLogsDir(), usbVault + L"\\logs");
    CHECK_EQ(paths::ActiveLogsDir(), usbVault + L"\\logs");
    CHECK_EQ(paths::ActiveConfigPath(), usbVault + L"\\config\\settings.json");
    CHECK_EQ(paths::LocalConfigPath(), localDir + L"\\settings.json");
    CHECK_STR_CONTAINS(paths::StorageSummary(), "(USB)");
    CHECK_NE(GetFileAttributesW((usbVault + L"\\install").c_str()), INVALID_FILE_ATTRIBUTES);
    CHECK_NE(GetFileAttributesW((usbVault + L"\\logs").c_str()), INVALID_FILE_ATTRIBUTES);
    CHECK_NE(GetFileAttributesW((usbVault + L"\\config").c_str()), INVALID_FILE_ATTRIBUTES);
    CHECK_FALSE(paths::StorageProbeNotes().empty());

    // 2) Without external root -> falls back cleanly to LocalState.
    paths::InitStorageForTest(L"", localDir);
    CHECK_FALSE(paths::HasExternalStorage());
    CHECK_EQ(paths::ExternalRoot(), std::wstring(L""));
    CHECK_EQ(paths::ExternalInstallDir(), std::wstring(L""));
    CHECK_EQ(paths::ActiveLogsDir(), localDir + L"\\logs");
    CHECK_EQ(paths::ActiveConfigPath(), localDir + L"\\settings.json");
    CHECK_EQ(paths::StorageSummary(), std::string("LocalState"));

    paths::RemoveTree(base);
}

TEST_CASE("Log", "formats messages, rotates by size and session, compresses to zip, and prunes archives") {
    CHECK_EQ(log::Format("count=%d name=%s", 42, "xbv"), std::string("count=42 name=xbv"));

    // > 1024 bytes exercises dynamic heap formatting buffer.
    const std::string big(1500, 'Z');
    const std::string formatted = log::Format("prefix:%s", big.c_str());
    CHECK_EQ(formatted.size(), size_t{7 + 1500});

    wchar_t tmp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmp);
    const std::wstring logDir = std::wstring(tmp) + L"xbv_test_logs_" + std::to_wstring(GetCurrentProcessId());
    paths::RemoveTree(logDir);

    // Small threshold (1024 bytes) + maxArchives = 2 to exercise size rotation, zip creation & pruning.
    log::Init(logDir, /*maxFileBytes=*/1024, /*maxArchives=*/2);
    CHECK_EQ(log::CurrentLogDir(), logDir);
    CHECK_EQ(log::CurrentLogFile(), logDir + L"\\xbvault.log");

    log::Write("DEBUG", "debug-marker-0");
    log::Write("INFO", "unit-test-marker-1");
    log::Write("WARN", "unit-test-marker-2");
    log::Write("ERROR", "unit-test-marker-3");
    const auto tail = log::Tail(4);
    CHECK_EQ(tail.size(), size_t{4});
    CHECK_STR_CONTAINS(tail[0], "[debug]");
    CHECK_STR_CONTAINS(tail[0], "debug-marker-0");
    CHECK_STR_CONTAINS(tail[1], "[info]");
    CHECK_STR_CONTAINS(tail[1], "unit-test-marker-1");
    CHECK_STR_CONTAINS(tail[2], "[warning]");
    CHECK_STR_CONTAINS(tail[2], "unit-test-marker-2");
    CHECK_STR_CONTAINS(tail[3], "[error]");
    CHECK_STR_CONTAINS(tail[3], "unit-test-marker-3");

    // Emit enough log payload to trigger multiple rotations and archive pruning.
    const std::string payload(120, 'L');
    for (int i = 0; i < 40; ++i) log::Write("INFO", "rot-" + std::to_string(i) + "-" + payload);
    log::Flush();

    auto zips = ListZipFiles(logDir);
    CHECK_TRUE(zips.size() >= size_t{1});
    CHECK_TRUE(zips.size() <= size_t{2});  // pruned to maxArchives=2
    const std::string unzipped = ReadFirstZipEntry(logDir + L"\\" + zips.back());
    CHECK_STR_CONTAINS(unzipped, "rot-");

    // Re-initializing archives the previous session's active xbvault.log into a zip.
    log::Write("INFO", "session-end-marker");
    log::Shutdown();
    log::Init(logDir, /*maxFileBytes=*/4096, /*maxArchives=*/3);
    zips = ListZipFiles(logDir);
    CHECK_TRUE(zips.size() >= size_t{2});
    const std::string sessionUnzipped = ReadFirstZipEntry(logDir + L"\\" + zips.back());
    CHECK_STR_CONTAINS(sessionUnzipped, "session-end-marker");

    // Exercise ring buffer wrap-around (>= 2000 lines).
    log::Init(L"");  // ring-only mode
    for (int i = 0; i < 2010; ++i) log::Write("INFO", "fill-" + std::to_string(i));
    const auto all = log::Tail(3000);
    CHECK_EQ(all.size(), size_t{2000});
    CHECK_STR_CONTAINS(all.back(), "fill-2009");

    log::Shutdown();
    paths::RemoveTree(logDir);
}
