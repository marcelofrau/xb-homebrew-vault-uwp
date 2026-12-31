#include "pch.h"
#include "TestRunner.h"
#include "Core/PackageIdentity.h"

using xbv::core::ParseManifestIdentity;
using xbv::core::Version;

TEST_CASE("PackageIdentity", "parses standard AppxManifest XML") {
    constexpr const char* kXml = R"(<?xml version="1.0" encoding="utf-8"?>
<Package xmlns="http://schemas.microsoft.com/appx/manifest/foundation/windows10">
  <Identity Name="XBHomebrewVault.Uwp" Publisher="CN=XBHomebrewVault Dev" Version="0.9.0.17" ProcessorArchitecture="x64" />
  <Properties>
    <DisplayName>XB Homebrew Vault</DisplayName>
  </Properties>
</Package>)";

    const auto id = ParseManifestIdentity(kXml, false);
    CHECK_TRUE(id.has_value());
    CHECK_FALSE(id->bundle);
    CHECK_EQ(id->name, std::string("XBHomebrewVault.Uwp"));
    CHECK_EQ(id->publisher, std::string("CN=XBHomebrewVault Dev"));
    CHECK_EQ(id->architecture, std::string("x64"));
    CHECK_EQ(id->version, (Version{0, 9, 0, 17}));
    CHECK_EQ(id->displayName, std::string("XB Homebrew Vault"));
}

TEST_CASE("PackageIdentity", "parses namespaced bundle manifest and picks first Identity") {
    constexpr const char* kBundle = R"(<?xml version="1.0" encoding="utf-8"?>
<b:Bundle xmlns:b="http://schemas.microsoft.com/appx/2013/bundle">
  <b:Identity Name="RetroArch.Bundle" Publisher="CN=Libretro" Version="1.19.1.0" />
  <b:Packages>
    <b:Package><b:Identity Name="Inner.App" Version="9.9.9.9" /></b:Package>
  </b:Packages>
  <b:DisplayName>RetroArch Xbox</b:DisplayName>
</b:Bundle>)";

    const auto id = ParseManifestIdentity(kBundle, true);
    CHECK_TRUE(id.has_value());
    CHECK_TRUE(id->bundle);
    CHECK_EQ(id->name, std::string("RetroArch.Bundle"));
    CHECK_EQ(id->version, (Version{1, 19, 1, 0}));
    CHECK_EQ(id->displayName, std::string("RetroArch Xbox"));
}

TEST_CASE("PackageIdentity", "returns nullopt when Identity or Name is missing") {
    CHECK_FALSE(ParseManifestIdentity("<Package></Package>", false).has_value());
    CHECK_FALSE(ParseManifestIdentity("<Package><Identity Publisher=\"CN=Test\" Version=\"1.0.0.0\" /></Package>", false).has_value());
}
