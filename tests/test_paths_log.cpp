#include "pch.h"
#include "TestRunner.h"
#include "Platform/Log.h"
#include "Platform/Paths.h"

#include <cstdio>

using namespace xbv;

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

    wchar_t tmp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmp);
    const std::wstring root = std::wstring(tmp) + L"xbv_test_paths_" + std::to_wstring(GetCurrentProcessId());
    const std::wstring nested = root + L"\\a\\b\\c";
    paths::RemoveTree(root);

    CHECK_TRUE(paths::EnsureDirectory(nested));
    CHECK_TRUE(paths::EnsureDirectory(nested));  // idempotent
    CHECK_TRUE(paths::FreeBytes(root) > 0);
    CHECK_EQ(paths::FreeBytes(L"Z:\\definitely_missing_drive_xbv_999"), uint64_t{0});

    FILE* f = nullptr;
    CHECK_EQ(_wfopen_s(&f, (nested + L"\\file.txt").c_str(), L"wb"), 0);
    fwrite("hi", 1, 2, f);
    fclose(f);

    paths::RemoveTree(root);
    CHECK_EQ(GetFileAttributesW(root.c_str()), INVALID_FILE_ATTRIBUTES);
}

TEST_CASE("Log", "formats short and long messages and maintains bounded ring tail") {
    CHECK_EQ(log::Format("count=%d name=%s", 42, "xbv"), std::string("count=42 name=xbv"));

    // > 1024 bytes exercises dynamic heap formatting buffer.
    const std::string big(1500, 'Z');
    const std::string formatted = log::Format("prefix:%s", big.c_str());
    CHECK_EQ(formatted.size(), size_t{7 + 1500});

    log::Write("INFO", "unit-test-marker-1");
    log::Write("WARN", "unit-test-marker-2");
    const auto tail = log::Tail(2);
    CHECK_EQ(tail.size(), size_t{2});
    CHECK_STR_CONTAINS(tail[0], "[INFO] unit-test-marker-1");
    CHECK_STR_CONTAINS(tail[1], "[WARN] unit-test-marker-2");

    // Exercise ring buffer wrap-around (>= 1000 lines).
    for (int i = 0; i < 1005; ++i) log::Write("INFO", "fill-" + std::to_string(i));
    const auto all = log::Tail(2000);
    CHECK_EQ(all.size(), size_t{1000});
    CHECK_STR_CONTAINS(all.back(), "fill-1004");

    log::Shutdown();
}
