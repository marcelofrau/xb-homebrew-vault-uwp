#include "pch.h"
#include "TestRunner.h"
#include "Core/AssetClassifier.h"

using namespace xbv::core;

TEST_CASE("AssetClassifier", "classifies supported package, bundle, zip, and unsupported extensions") {
    CHECK_EQ(KindFromFileName("App_1.0.msix"), PackageKind::Package);
    CHECK_EQ(KindFromFileName("App_1.0.APPX"), PackageKind::Package);
    CHECK_EQ(KindFromFileName("App.emsix"), PackageKind::Package);
    CHECK_EQ(KindFromFileName("App.eappx"), PackageKind::Package);
    CHECK_EQ(KindFromFileName("Game.xvc"), PackageKind::Package);
    CHECK_EQ(KindFromFileName("App.msixbundle"), PackageKind::Bundle);
    CHECK_EQ(KindFromFileName("App.APPXBUNDLE"), PackageKind::Bundle);
    CHECK_EQ(KindFromFileName("App.emsixbundle"), PackageKind::Bundle);
    CHECK_EQ(KindFromFileName("App.eappxbundle"), PackageKind::Bundle);
    CHECK_EQ(KindFromFileName("XBHomebrewVault-UWP_0.9.0.17_x64.zip"), PackageKind::Zip);
    CHECK_EQ(KindFromFileName("README.md"), PackageKind::NotPackage);
    CHECK_EQ(KindFromFileName("noextension"), PackageKind::NotPackage);

    CHECK_TRUE(IsSupportedAssetExtension("foo.msix"));
    CHECK_FALSE(IsSupportedAssetExtension("foo.tar.gz"));
}

TEST_CASE("AssetClassifier", "identifies dependency packages accurately") {
    CHECK_TRUE(IsDependencyName("Microsoft.VCLibs.x64.14.00.appx"));
    CHECK_TRUE(IsDependencyName("Microsoft.UI.Xaml.2.8.appx"));
    CHECK_TRUE(IsDependencyName("Microsoft.NET.CoreRuntime.2.2.appx"));
    CHECK_TRUE(IsDependencyName("app_dependencies_x64.zip"));
    CHECK_FALSE(IsDependencyName("XBVault_0.9.0.17_x64.msix"));
}

TEST_CASE("AssetClassifier", "prefers UWP x64 package over symbols, linux, arm64, and dependencies") {
    const std::vector<ReleaseAsset> assets = {
        {"app-linux-x64.zip", "https://example.invalid/linux.zip", 100},
        {"app-arm64.msix", "https://example.invalid/arm64.msix", 100},
        {"XBHomebrewVault-UWP_0.9.0.17_x64_symbols.zip", "https://example.invalid/sym.zip", 100},
        {"Microsoft.VCLibs.x64.14.00.appx", "https://example.invalid/vclibs.appx", 100},
        {"XBHomebrewVault-UWP_0.9.0.17_x64.zip", "https://example.invalid/uwp.zip", 100},
    };

    const auto best = SelectBestAsset(assets);
    CHECK_TRUE(best.has_value());
    CHECK_EQ(best->name, std::string("XBHomebrewVault-UWP_0.9.0.17_x64.zip"));
}

TEST_CASE("AssetClassifier", "prefers neutral msixbundle when no x64 token is present") {
    const std::vector<ReleaseAsset> assets = {
        {"Emulator_1.0_win32.zip", "https://example.invalid/win32.zip", 100},
        {"Emulator_1.0_neutral_uwp.msixbundle", "https://example.invalid/bundle.msixbundle", 100},
    };
    const auto best = SelectBestAsset(assets);
    CHECK_TRUE(best.has_value());
    CHECK_EQ(best->name, std::string("Emulator_1.0_neutral_uwp.msixbundle"));
}

TEST_CASE("AssetClassifier", "returns nullopt when only invalid or non-Xbox assets exist") {
    const std::vector<ReleaseAsset> bad = {
        {"checksums.txt", "https://example.invalid/c.txt", 10},
        {"app-macos-arm64.zip", "https://example.invalid/mac.zip", 10},
        {"Microsoft.VCLibs.x64.14.00.appx", "https://example.invalid/dep.appx", 10},
    };
    CHECK_FALSE(SelectBestAsset(bad).has_value());
    CHECK_FALSE(SelectBestAsset({}).has_value());
}

TEST_CASE("AssetClassifier", "accepts a UWP 3DS emulator without selecting native 3DS builds") {
    const std::vector<ReleaseAsset> assets = {
        {"RetroArch-3ds-UWP_1.0.1.0_x64.msix", "uwp", 0},
        {"RetroArch-3ds.zip", "3ds", 0},
    };
    const auto best = SelectBestAsset(assets);
    CHECK_TRUE(best.has_value());
    CHECK_EQ(best->url, std::string("uwp"));
    CHECK_FALSE(SelectBestAsset({assets[1]}).has_value());
}

TEST_CASE("AssetClassifier", "selects x64 and architecture-neutral dependencies while dropping arm/x86") {
    const std::vector<ReleaseAsset> assets = {
        {"Microsoft.VCLibs.x64.14.00.appx", "u1", 1},
        {"Microsoft.VCLibs.ARM64.14.00.appx", "u2", 1},
        {"Microsoft.VCLibs.x86.14.00.appx", "u3", 1},
        {"Microsoft.UI.Xaml.2.8.appx", "u4", 1},
        {"dependencies.zip", "u5", 1},
        {"App_x64.msix", "u6", 1},
    };
    const auto deps = SelectDependencies(assets);
    CHECK_EQ(deps.size(), size_t{2});
    CHECK_EQ(deps[0].name, std::string("Microsoft.VCLibs.x64.14.00.appx"));
    CHECK_EQ(deps[1].name, std::string("Microsoft.UI.Xaml.2.8.appx"));
}
