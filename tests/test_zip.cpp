#include "pch.h"
#include "TestRunner.h"
#include "Platform/Paths.h"
#include "Platform/Zip.h"

#include "miniz/miniz.h"

#include <cstdio>

using namespace xbv;

namespace {

std::wstring MakeTempZipRoot(const wchar_t* tag) {
    wchar_t tmp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmp);
    std::wstring dir = std::wstring(tmp) + L"xbv_test_zip_" + tag + L"_" + std::to_wstring(GetCurrentProcessId());
    paths::RemoveTree(dir);
    paths::EnsureDirectory(dir);
    return dir;
}

bool CreateZip(const std::wstring& zipPath, const std::vector<std::pair<std::string, std::string>>& entries) {
    mz_zip_archive z{};
    const std::string utf8Path = paths::ToUtf8(zipPath);
    if (!mz_zip_writer_init_file(&z, utf8Path.c_str(), 0)) return false;
    bool ok = true;
    for (const auto& [name, data] : entries) {
        if (!mz_zip_writer_add_mem(&z, name.c_str(), data.data(), data.size(), MZ_DEFAULT_COMPRESSION)) {
            ok = false;
            break;
        }
    }
    if (ok) ok = mz_zip_writer_finalize_archive(&z) != 0;
    mz_zip_writer_end(&z);
    return ok;
}

}  // namespace

TEST_CASE("Zip", "extracts x64 packages while filtering out non-x64 deps and non-packages") {
    const std::wstring root = MakeTempZipRoot(L"extract");
    const std::wstring zipPath = root + L"\\release.zip";
    const std::wstring destDir = root + L"\\out";

    CHECK_TRUE(CreateZip(zipPath, {
        {"XBVault_0.9.0.17_x64.msix", "fake-msix-payload-12345"},
        {"Dependencies/x64/Microsoft.VCLibs.x64.14.00.appx", "fake-vclibs-x64"},
        {"Dependencies/arm64/Microsoft.VCLibs.ARM64.14.00.appx", "should-be-skipped-arm64"},
        {"Dependencies/x86/Microsoft.VCLibs.x86.14.00.appx", "should-be-skipped-x86"},
        {"INSTALL.md", "documentation"},
    }));

    int progressCalls = 0;
    const zip::Extracted res = zip::ExtractPackages(zipPath, destDir, [&](uint64_t, uint64_t, const std::string&) {
        ++progressCalls;
        return true;
    });
    CHECK_TRUE(res.ok);
    CHECK_FALSE(res.cancelled);
    CHECK_EQ(res.files.size(), size_t{2});
    CHECK_TRUE(progressCalls >= 2);

    // ReadEntry finds entries case-insensitively and enforces maxBytes.
    std::string content;
    CHECK_TRUE(zip::ReadEntry(zipPath, "install.md", content, 1024));
    CHECK_EQ(content, std::string("documentation"));
    CHECK_FALSE(zip::ReadEntry(zipPath, "install.md", content, 4));  // exceeds maxBytes
    CHECK_FALSE(zip::ReadEntry(zipPath, "missing.txt", content, 1024));

    paths::RemoveTree(root);
}

TEST_CASE("Zip", "handles cancellation, missing files, invalid zips, and package-less archives") {
    const std::wstring root = MakeTempZipRoot(L"errors");

    // Missing file
    const zip::Extracted missing = zip::ExtractPackages(root + L"\\nope.zip", root + L"\\out");
    CHECK_FALSE(missing.ok);
    CHECK_STR_CONTAINS(missing.error, "cannot open");

    // Corrupt zip
    const std::wstring badZip = root + L"\\bad.zip";
    FILE* f = nullptr;
    CHECK_EQ(_wfopen_s(&f, badZip.c_str(), L"wb"), 0);
    fwrite("not a zip archive", 1, 17, f);
    fclose(f);
    const zip::Extracted corrupt = zip::ExtractPackages(badZip, root + L"\\out");
    CHECK_FALSE(corrupt.ok);
    CHECK_STR_CONTAINS(corrupt.error, "not a valid zip");

    // Valid zip without any .msix/.appx
    const std::wstring emptyPkg = root + L"\\docs.zip";
    CHECK_TRUE(CreateZip(emptyPkg, {{"README.txt", "hello"}}));
    const zip::Extracted none = zip::ExtractPackages(emptyPkg, root + L"\\out");
    CHECK_FALSE(none.ok);
    CHECK_STR_CONTAINS(none.error, "no .msix/.appx");

    // Cancellation via progress callback
    const std::wstring cancelZip = root + L"\\cancel.zip";
    CHECK_TRUE(CreateZip(cancelZip, {{"App.msix", std::string(4096, 'X')}}));
    const zip::Extracted cancelled = zip::ExtractPackages(cancelZip, root + L"\\out",
                                                          [](uint64_t, uint64_t, const std::string&) { return false; });
    CHECK_FALSE(cancelled.ok);
    CHECK_TRUE(cancelled.cancelled);

    paths::RemoveTree(root);
}

TEST_CASE("Zip", "rejects packages with colliding output names") {
    const std::wstring root = MakeTempZipRoot(L"collision");
    const std::wstring archive = root + L"\\release.zip";
    CHECK_TRUE(CreateZip(archive, {{"one/App.msix", "first"}, {"two/app.msix", "second"}}));
    const zip::Extracted result = zip::ExtractPackages(archive, root + L"\\out");
    CHECK_FALSE(result.ok);
    CHECK_STR_CONTAINS(result.error, "duplicate");
    paths::RemoveTree(root);
}
