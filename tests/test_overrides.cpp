#include "pch.h"
#include "TestRunner.h"
#include "Core/Overrides.h"

using namespace xbv::core;

TEST_CASE("Overrides", "parses family, name, version overrides and identity aliases") {
    constexpr const char* kJson = R"({
      "packageFamilyNameOverrides": [
        {"packageFamilyName": " Ymir.Uwp ", "catalogId": "ymir", "imageUrl": "https://img/ymir.png"}
      ],
      "packageNameOverrides": [
        {"packageName": "XeniaCanary", "catalogId": "xenia-canary", "imageUrl": "https://img/xenia.png"}
      ],
      "versionOverrides": [
        {"catalogId": "retroarch", "catalogVersion": "1.19.1", "packageVersion": "1.19.1.0"}
      ],
      "packageIdentityAliases": [
        {"catalogId": "scummvm", "packageFamilyName": "ScummVM.Xbox_abc", "packageName": "ScummVM.Xbox", "current": true},
        {"catalogId": "shared-a", "packageFamilyName": "Dup.Family_123", "packageName": "Dup.Name"},
        {"catalogId": "shared-b", "packageFamilyName": "Dup.Family_123", "packageName": "Dup.Name"}
      ]
    })";

    Overrides ov;
    std::string err;
    CHECK_TRUE(ParseOverrides(kJson, ov, err));

    CHECK_TRUE(ov.CatalogIdForFamilyName("ymir.uwp") != nullptr);
    CHECK_EQ(*ov.CatalogIdForFamilyName("ymir.uwp"), std::string("ymir"));
    CHECK_EQ(*ov.ImageUrlForFamilyName("YMIR.UWP"), std::string("https://img/ymir.png"));

    CHECK_EQ(*ov.CatalogIdForName("xeniacanary"), std::string("xenia-canary"));
    CHECK_EQ(*ov.ImageUrlForName("XeniaCanary"), std::string("https://img/xenia.png"));
    CHECK_TRUE(ov.CatalogIdForName("nonexistent") == nullptr);

    CHECK_TRUE(ov.PackageVersionFor("RETROARCH", "1.19.1") != nullptr);
    CHECK_EQ(*ov.PackageVersionFor("RETROARCH", "1.19.1"), std::string("1.19.1.0"));
    CHECK_TRUE(ov.PackageVersionFor("retroarch", "9.9.9") == nullptr);

    // Unambiguous alias matches by familyName or packageName.
    const auto* a1 = ov.FindAlias("scummvm.xbox_abc", "");
    CHECK_TRUE(a1 != nullptr);
    CHECK_EQ(a1->catalogId, std::string("scummvm"));
    CHECK_TRUE(a1->current);

    const auto* a2 = ov.FindAlias("", "SCUMMVM.XBOX");
    CHECK_TRUE(a2 != nullptr);
    CHECK_EQ(a2->catalogId, std::string("scummvm"));

    // Ambiguous aliases claimed by two different catalogIds are rejected.
    CHECK_TRUE(ov.FindAlias("Dup.Family_123", "") == nullptr);
    CHECK_TRUE(ov.FindAlias("", "Dup.Name") == nullptr);
}

TEST_CASE("Overrides", "rejects invalid JSON") {
    Overrides ov;
    std::string err;
    CHECK_FALSE(ParseOverrides("not-json", ov, err));
    CHECK_FALSE(err.empty());
}
