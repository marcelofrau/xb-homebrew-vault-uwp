#include "pch.h"
#include "TestRunner.h"
#include "Core/Installed.h"
#include "Core/Overrides.h"

using namespace xbv::core;

namespace {

Catalog SampleCatalog() {
    Catalog c;
    c.items.push_back({.id = "xb-homebrew-vault", .appId = "XBVault", .title = "XB Homebrew Vault", .version = "2.3.0"});
    c.items.push_back({.id = "ymir", .appId = "Ymir", .title = "Ymir", .version = "0.4.2.10"});
    c.items.push_back({.id = "duckstation", .appId = "DuckStation", .title = "DuckStation: PlayStation 1 Emulator", .version = "2.0.0"});
    c.items.push_back({.id = "xenia-canary", .appId = "XeniaCanary", .title = "Xenia Canary", .version = "1.0.0",
                       .downloadUrl = "https://example.invalid/XeniaCanary_uwp_x64.msix"});
    c.items.push_back({.id = "scummvm", .appId = "ScummVM.Xbox.Port", .title = "ScummVM", .version = "2.8.1",
                       .downloadUrl = "https://example.invalid/ScummVM_2.8.1_x64.zip"});
    return c;
}

}  // namespace

TEST_CASE("Installed", "IsHomebrew excludes frameworks, resources, Store, and System apps") {
    InstalledPackage p;
    p.signature = SignatureKind::Developer;
    CHECK_TRUE(p.IsHomebrew());

    p.isFramework = true;
    CHECK_FALSE(p.IsHomebrew());
    p.isFramework = false;

    p.isResource = true;
    CHECK_FALSE(p.IsHomebrew());
    p.isResource = false;

    p.signature = SignatureKind::Store;
    CHECK_FALSE(p.IsHomebrew());

    p.signature = SignatureKind::System;
    CHECK_FALSE(p.IsHomebrew());
}

TEST_CASE("Installed", "never matches XBHomebrewVault.Uwp to desktop xb-homebrew-vault catalog item") {
    const Catalog cat = SampleCatalog();
    InstalledPackage self;
    self.name = "XBHomebrewVault.Uwp";
    self.displayName = "XB Homebrew Vault";
    self.signature = SignatureKind::Developer;
    CHECK_FALSE(MatchCatalogItem(self, cat, nullptr).has_value());
}

TEST_CASE("Installed", "matches via overrides, aliases, port-suffix stripping, subtitle, and download URL") {
    const Catalog cat = SampleCatalog();

    // Port suffix stripping ("Ymir.Uwp" -> "ymir").
    InstalledPackage ymir;
    ymir.name = "Ymir.Uwp";
    ymir.familyName = "Ymir.Uwp_abc123";
    ymir.signature = SignatureKind::Developer;
    CHECK_EQ(MatchCatalogItem(ymir, cat, nullptr), std::optional<size_t>{1});

    // Subtitle suffix ("DuckStation: PlayStation 1 Emulator" vs pkg.name "DuckStation").
    InstalledPackage duck;
    duck.name = "DuckStation";
    duck.signature = SignatureKind::Developer;
    CHECK_EQ(MatchCatalogItem(duck, cat, nullptr), std::optional<size_t>{2});

    // Download URL token prefix match.
    InstalledPackage xenia;
    xenia.name = "XeniaCanary";
    xenia.signature = SignatureKind::Developer;
    CHECK_EQ(MatchCatalogItem(xenia, cat, nullptr), std::optional<size_t>{3});

    // Identity alias match (skipped for Store apps, accepted for Developer apps).
    Overrides ov;
    std::string err;
    CHECK_TRUE(ParseOverrides(R"({
      "packageIdentityAliases": [
        {"catalogId": "scummvm", "packageFamilyName": "OpaqueGuid_xyz", "packageName": "OpaqueGuid"}
      ],
      "packageFamilyNameOverrides": [
        {"packageFamilyName": "CustomFamily", "catalogId": "ymir"}
      ],
      "packageNameOverrides": [
        {"packageName": "CustomPkgName", "catalogId": "xenia-canary"}
      ]
    })", ov, err));

    InstalledPackage aliased;
    aliased.name = "OpaqueGuid";
    aliased.familyName = "OpaqueGuid_xyz";
    aliased.signature = SignatureKind::Store;
    CHECK_FALSE(MatchCatalogItem(aliased, cat, &ov).has_value());  // Store skips aliases
    aliased.signature = SignatureKind::Developer;
    CHECK_EQ(MatchCatalogItem(aliased, cat, &ov), std::optional<size_t>{4});

    InstalledPackage byFamily;
    byFamily.name = "UnrelatedName";
    byFamily.familyName = "CustomFamily_pub123";
    byFamily.signature = SignatureKind::Developer;
    CHECK_EQ(MatchCatalogItem(byFamily, cat, &ov), std::optional<size_t>{1});

    InstalledPackage byName;
    byName.name = "CustomPkgName";
    byName.signature = SignatureKind::Developer;
    CHECK_EQ(MatchCatalogItem(byName, cat, &ov), std::optional<size_t>{3});
}

TEST_CASE("Installed", "computes InstallState with and without version overrides") {
    CatalogItem item;
    item.id = "ymir";
    item.version = "0.4.2";

    CHECK_EQ(StateFor(item, nullptr, nullptr), InstallState::NotInstalled);

    InstalledPackage pkg;
    pkg.version = {0, 4, 2, 0};
    CHECK_EQ(StateFor(item, &pkg, nullptr), InstallState::Installed);

    pkg.version = {0, 4, 1, 9};
    CHECK_EQ(StateFor(item, &pkg, nullptr), InstallState::UpdateAvailable);

    // Version override lifts catalog "0.4.2" to package version "0.4.2.5".
    Overrides ov;
    std::string err;
    CHECK_TRUE(ParseOverrides(R"({
      "versionOverrides": [{"catalogId": "ymir", "catalogVersion": "0.4.2", "packageVersion": "0.4.2.5"}]
    })", ov, err));
    pkg.version = {0, 4, 2, 0};
    CHECK_EQ(StateFor(item, &pkg, &ov), InstallState::UpdateAvailable);
    pkg.version = {0, 4, 2, 5};
    CHECK_EQ(StateFor(item, &pkg, &ov), InstallState::Installed);
}
