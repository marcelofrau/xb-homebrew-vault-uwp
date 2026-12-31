#include "pch.h"
#include "TestRunner.h"
#include "Core/AssetClassifier.h"
#include "Core/PackageIdentity.h"
#include "Core/SelfUpdateCheck.h"
#include "Platform/Paths.h"
#include "Platform/Zip.h"

#include "miniz/miniz.h"

using namespace xbv;
using namespace xbv::core;

namespace {

bool CreateTestZip(const std::wstring& path, const std::vector<std::pair<std::string, std::string>>& entries) {
    mz_zip_archive z{};
    if (!mz_zip_writer_init_file(&z, paths::ToUtf8(path).c_str(), 0)) return false;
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

TEST_CASE("SelfUpdate", "detects 0.9.1.18 release as newer than 0.9.0.17") {
    constexpr const char* kLatestJson = R"({
      "tag_name": "v0.9.1.18",
      "html_url": "https://github.com/marcelofrau/xb-homebrew-vault-uwp/releases/tag/v0.9.1.18",
      "assets": [
        {"name": "XBHomebrewVault-UWP_0.9.1.18_x64.zip", "browser_download_url": "https://example.invalid/main.zip"},
        {"name": "XBHomebrewVault-UWP_0.9.1.18_x64_symbols.zip", "browser_download_url": "https://example.invalid/sym.zip"}
      ]
    })";

    const auto res = ParseSelfUpdateRelease(kLatestJson, Version{0, 9, 0, 17});
    CHECK_TRUE(res.ok);
    CHECK_TRUE(res.updateAvailable);
    CHECK_EQ(res.tagName, std::string("v0.9.1.18"));
    CHECK_EQ(res.latestVersion, std::string("0.9.1.18"));
    CHECK_EQ(res.releaseUrl, std::string("https://github.com/marcelofrau/xb-homebrew-vault-uwp/releases/tag/v0.9.1.18"));

    // Already on 0.9.1.18 -> UpToDate.
    const auto same = ParseSelfUpdateRelease(kLatestJson, Version{0, 9, 1, 18});
    CHECK_TRUE(same.ok);
    CHECK_FALSE(same.updateAvailable);
}

TEST_CASE("SelfUpdate", "prefers 4-part asset version over 3-part or suffixed tags") {
    // Suffixed tag like v0.9.0-pre.1 does not parse as 4-part, so asset name provides 0.9.0.17.
    constexpr const char* kPreTagJson = R"({
      "tag_name": "v0.9.0-pre.1",
      "html_url": "https://github.com/marcelofrau/xb-homebrew-vault-uwp/releases/tag/v0.9.0-pre.1",
      "assets": [
        "ignored-non-object",
        {"name": "XBHomebrewVault-UWP_0.9.0.17_x64.zip"}
      ]
    })";

    const auto upToDate = ParseSelfUpdateRelease(kPreTagJson, Version{0, 9, 0, 17});
    CHECK_TRUE(upToDate.ok);
    CHECK_FALSE(upToDate.updateAvailable);
    CHECK_EQ(upToDate.latestVersion, std::string("0.9.0.17"));

    // 3-part tag v0.9.0 with 4-part asset 0.9.0.18 still triggers update from 0.9.0.17.
    constexpr const char* kThreePartTag = R"({
      "tag_name": "v0.9.0",
      "html_url": "https://github.com/marcelofrau/xb-homebrew-vault-uwp/releases/tag/v0.9.0",
      "assets": [
        {"name": "XBHomebrewVault-UWP_0.9.0.18_x64.zip"}
      ]
    })";
    const auto newer = ParseSelfUpdateRelease(kThreePartTag, Version{0, 9, 0, 17});
    CHECK_TRUE(newer.ok);
    CHECK_TRUE(newer.updateAvailable);
    CHECK_EQ(newer.latestVersion, std::string("0.9.0.18"));
}

TEST_CASE("SelfUpdate", "handles invalid JSON and unparseable tags safely") {
    const auto bad = ParseSelfUpdateRelease("not json", Version{0, 9, 0, 17});
    CHECK_FALSE(bad.ok);
    CHECK_FALSE(bad.error.empty());

    const auto noVer = ParseSelfUpdateRelease(R"({"tag_name":"nightly","assets":[]})", Version{0, 9, 0, 17});
    CHECK_TRUE(noVer.ok);
    CHECK_FALSE(noVer.updateAvailable);
    CHECK_EQ(noVer.latestVersion, std::string("nightly"));
}

TEST_CASE("SelfUpdate", "end-to-end release zip extraction splits MSIX, VCLibs, and confirms self identity") {
    wchar_t tmp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmp);
    const std::wstring root = std::wstring(tmp) + L"xbv_test_selfupd_" + std::to_wstring(GetCurrentProcessId());
    paths::RemoveTree(root);
    paths::EnsureDirectory(root);

    // 1. Build a realistic inner .msix (which is a zip containing AppxManifest.xml).
    const std::wstring innerMsix = root + L"\\XBVault_0.9.1.18_x64.msix";
    constexpr const char* kManifest = R"(<?xml version="1.0" encoding="utf-8"?>
<Package xmlns="http://schemas.microsoft.com/appx/manifest/foundation/windows10">
  <Identity Name="XBHomebrewVault.Uwp" Publisher="CN=XBHomebrewVault Dev" Version="0.9.1.18" ProcessorArchitecture="x64" />
  <Properties><DisplayName>XB Homebrew Vault</DisplayName></Properties>
</Package>)";
    CHECK_TRUE(CreateTestZip(innerMsix, {{"AppxManifest.xml", kManifest}}));

    // Read the generated .msix bytes to embed inside the outer release ZIP.
    std::string msixBytes;
    {
        FILE* f = nullptr;
        CHECK_EQ(_wfopen_s(&f, innerMsix.c_str(), L"rb"), 0);
        _fseeki64(f, 0, SEEK_END);
        msixBytes.resize(static_cast<size_t>(_ftelli64(f)));
        _fseeki64(f, 0, SEEK_SET);
        CHECK_EQ(fread(msixBytes.data(), 1, msixBytes.size(), f), msixBytes.size());
        fclose(f);
    }

    // 2. Build the outer release ZIP just like scripts/package-release.ps1 produces.
    const std::wstring releaseZip = root + L"\\XBHomebrewVault-UWP_0.9.1.18_x64.zip";
    CHECK_TRUE(CreateTestZip(releaseZip, {
        {"XBVault_0.9.1.18_x64.msix", msixBytes},
        {"Dependencies/x64/Microsoft.VCLibs.x64.14.00.appx", "fake-vclibs"},
        {"INSTALL.md", "# Install"},
        {"LICENSE", "GPL-3.0"},
    }));

    // 3. Extract packages -> SelectBestAsset / SelectDependencies -> ParseManifestIdentity.
    const zip::Extracted ex = zip::ExtractPackages(releaseZip, root + L"\\unzipped");
    CHECK_TRUE(ex.ok);
    CHECK_EQ(ex.files.size(), size_t{2});

    std::vector<ReleaseAsset> extracted;
    for (const auto& p : ex.files) {
        const std::string utf8 = paths::ToUtf8(p);
        const size_t sl = utf8.find_last_of("\\/");
        extracted.push_back({sl == std::string::npos ? utf8 : utf8.substr(sl + 1), utf8, 0});
    }
    const auto mainPkg = SelectBestAsset(extracted);
    CHECK_TRUE(mainPkg.has_value());
    CHECK_EQ(mainPkg->name, std::string("XBVault_0.9.1.18_x64.msix"));

    const auto deps = SelectDependencies(extracted);
    CHECK_EQ(deps.size(), size_t{1});
    CHECK_EQ(deps[0].name, std::string("Microsoft.VCLibs.x64.14.00.appx"));

    std::string xml;
    CHECK_TRUE(zip::ReadEntry(paths::ToWide(mainPkg->url), "AppxManifest.xml", xml));
    const auto id = ParseManifestIdentity(xml, false);
    CHECK_TRUE(id.has_value());
    CHECK_EQ(id->name, std::string("XBHomebrewVault.Uwp"));
    CHECK_EQ(id->version, (Version{0, 9, 1, 18}));

    paths::RemoveTree(root);
}
