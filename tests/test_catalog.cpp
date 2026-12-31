#include "pch.h"
#include "TestRunner.h"
#include "Core/Catalog.h"

using namespace xbv::core;

TEST_CASE("Catalog", "identifies only explicit PC compatibility values") {
    CatalogItem item;
    for (const char* value : {"Desktop", " Windows OS ", "DESKTOP"}) {
        item.compatibility = value;
        CHECK_TRUE(item.IsPcOnly());
    }
    for (const char* value : {"", "Xbox Series S|X", "Xbox One & Series S|X", "Windows and Xbox", "UWP"}) {
        item.compatibility = value;
        CHECK_FALSE(item.IsPcOnly());
    }
}

TEST_CASE("Catalog", "extracts GitHub owner/repo from URLs and rejects invalid ones") {
    CHECK_EQ(GitHubRepoFromUrl("https://github.com/marcelofrau/xb-homebrew-vault-uwp/releases/latest"),
             std::string("marcelofrau/xb-homebrew-vault-uwp"));
    CHECK_EQ(GitHubRepoFromUrl("https://github.com/stenzek/duckstation?tab=readme"),
             std::string("stenzek/duckstation"));
    CHECK_EQ(GitHubRepoFromUrl("https://github.com/onlyowner"), std::string(""));
    CHECK_EQ(GitHubRepoFromUrl("https://github.com/onlyowner/"), std::string(""));
    CHECK_EQ(GitHubRepoFromUrl("https://github.com//repo"), std::string(""));
    CHECK_EQ(GitHubRepoFromUrl("https://emulationrevival.github.io/"), std::string(""));
}

TEST_CASE("Catalog", "parses full catalog JSON with contributors, donations, downloads, and categories") {
    constexpr const char* kJson = R"({
      "schemaVersion": 2,
      "generatedAt": "2026-12-30T12:00:00Z",
      "site": "https://emulationrevival.github.io",
      "items": [
        {
          "id": "ymir-uwp",
          "appId": "Ymir.Uwp",
          "title": "Ymir",
          "description": "Sega Saturn emulator",
          "category": "Emulators",
          "categorySlug": "emulators",
          "version": "0.4.2.1",
          "releaseTag": "uwp-v0.4.2.1",
          "releaseDate": "2026-12-20",
          "firstReleaseDate": "2026-11-01",
          "compatibility": "Xbox Series X|S",
          "isExperimental": true,
          "isGzdoomMod": false,
          "imageUrl": "https://example.invalid/ymir.png",
          "downloadUrl": "https://github.com/marcelofrau/Ymir/releases/latest",
          "sourceCodeUrl": "https://github.com/marcelofrau/Ymir",
          "setupGuideUrl": "https://example.invalid/guide",
          "tutorialUrl": "https://example.invalid/video",
          "releaseNotesUrl": "https://github.com/marcelofrau/Ymir/releases",
          "requirements": ["Saturn BIOS", "NTFS USB"],
          "features": ["D3D12", "Fast boot"],
          "contributors": {
            "developers": [{"name": "StrikerX3", "github": "StrikerX3"}],
            "porters": [
              {
                "name": "Marcelo Frau",
                "github": "marcelofrau",
                "donations": [{"type": "kofi", "url": "https://ko-fi.com/example"}]
              },
              {"name": "marcelo frau", "github": "marcelofrau"}
            ],
            "maintainers": [{"name": "HelperA"}, {"name": "HelperB"}]
          },
          "downloads": [
            {"label": "UWP x64", "url": "https://github.com/marcelofrau/Ymir/releases/download/uwp-v0.4.2.1/ymir.zip", "assetId": "1"}
          ]
        },
        {
          "id": "port-fallback",
          "title": "OpenLara",
          "category": "Ports",
          "releaseNotesUrl": "https://github.com/XProger/OpenLara/releases"
        },
        {
          "id": "dl-only",
          "title": "DownloadOnly",
          "category": "Emulators",
          "downloadUrl": "https://github.com/SomeOwner/SomeRepo/releases/latest"
        },
        {
          "id": "",
          "title": "SkippedMissingId"
        },
        "not-an-object"
      ]
    })";

    Catalog cat;
    std::string err;
    CHECK_TRUE(ParseCatalog(kJson, cat, err));
    CHECK_EQ(cat.schemaVersion, 2);
    CHECK_EQ(cat.site, std::string("https://emulationrevival.github.io"));
    CHECK_EQ(cat.items.size(), size_t{3});

    const auto& ymir = cat.items[0];
    CHECK_EQ(ymir.id, std::string("ymir-uwp"));
    CHECK_TRUE(ymir.isExperimental);
    CHECK_FALSE(ymir.isGzdoomMod);
    CHECK_EQ(ymir.requirements.size(), size_t{2});
    CHECK_EQ(ymir.features.size(), size_t{2});
    CHECK_EQ(ymir.downloads.size(), size_t{1});
    CHECK_EQ(ymir.GitHubRepo(), std::string("marcelofrau/Ymir"));
    // Porters first, deduplicated case-insensitively, capped at 3 names.
    CHECK_EQ(ymir.AuthorSummary(), std::string("Marcelo Frau, StrikerX3, HelperA"));

    // Fallback GitHubRepo from releaseNotesUrl & AuthorSummary from repo owner.
    CHECK_EQ(cat.items[1].GitHubRepo(), std::string("XProger/OpenLara"));
    CHECK_EQ(cat.items[1].AuthorSummary(), std::string("XProger"));

    // Fallback GitHubRepo from downloadUrl.
    CHECK_EQ(cat.items[2].GitHubRepo(), std::string("SomeOwner/SomeRepo"));

    // Unique category order preserved.
    const auto cats = cat.Categories();
    CHECK_EQ(cats.size(), size_t{2});
    CHECK_EQ(cats[0], std::string("Emulators"));
    CHECK_EQ(cats[1], std::string("Ports"));
}

TEST_CASE("Catalog", "rejects malformed JSON and missing items array") {
    Catalog cat;
    std::string err;
    CHECK_FALSE(ParseCatalog("{bad json", cat, err));
    CHECK_FALSE(err.empty());

    err.clear();
    CHECK_FALSE(ParseCatalog(R"({"schemaVersion": 1})", cat, err));
    CHECK_STR_CONTAINS(err, "items");
}

TEST_CASE("Catalog", "defaults malformed schema versions without throwing") {
    for (const char* json : {R"({"schemaVersion": "1", "items": []})",
                             R"({"schemaVersion": null, "items": []})"}) {
        Catalog cat;
        std::string err;
        CHECK_TRUE(ParseCatalog(json, cat, err));
        CHECK_EQ(cat.schemaVersion, 0);
    }
}
