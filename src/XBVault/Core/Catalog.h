// EmulationRevival catalog model (schemaVersion 1).
//
// Source of truth: https://emulationrevival.github.io/api/catalog.json, the
// same feed the desktop app reads (xb-homebrew-vault XBVault/Configuration/AppUrls.cs:12-13,
// model in XBVault/Models/CatalogApi.cs:14-93). Field reference: docs/catalog.md.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace xbv::core {

inline constexpr const char* kCatalogUrl = "https://emulationrevival.github.io/api/catalog.json";
inline constexpr int kExpectedSchemaVersion = 1;

struct Donation {
    std::string type;  // "kofi", "buymeacoffee", "patreon", ...
    std::string url;
};

struct Contributor {
    std::string role;  // developers | porters | maintainers | mod_authors | prebuilt_by
    std::string name;
    std::string github;
    std::vector<Donation> donations;
};

struct DownloadLink {
    std::string label;
    std::string url;
    std::string assetId;
};

struct CatalogItem {
    std::string id;
    std::string appId;
    std::string title;
    std::string description;
    std::string category;      // "Emulators", "Ports", "Frontends", "Apps", ...
    std::string categorySlug;  // "emulators", "ports", ...
    std::string version;
    std::string releaseTag;
    std::string releaseDate;       // ISO yyyy-mm-dd
    std::string firstReleaseDate;  // ISO yyyy-mm-dd
    std::string compatibility;     // "Xbox Series S|X", "Xbox One & Series S|X"
    bool isExperimental = false;
    bool isGzdoomMod = false;
    std::string imageUrl;  // .webp on the live feed
    std::string imageAlt;
    std::string pageUrl;
    std::string previewUrl;
    std::string downloadUrl;
    std::string sourceCodeUrl;
    std::string setupGuideUrl;
    std::string tutorialUrl;
    std::string releaseNotesUrl;
    std::vector<std::string> requirements;
    std::vector<std::string> features;
    std::vector<Contributor> contributors;
    std::vector<DownloadLink> downloads;

    // "owner/repo" derived from sourceCodeUrl / releaseNotesUrl (empty if not GitHub).
    std::string GitHubRepo() const;
    // True only for catalog compatibility values explicitly identifying a desktop app.
    bool IsPcOnly() const;
    // Friendly author/porter credit for Browse cards (e.g. "by DanP142, Cemu Team"),
    // falling back to the GitHub owner when contributors[] is empty.
    std::string AuthorSummary() const;
};

struct Catalog {
    int schemaVersion = 0;
    std::string generatedAt;
    std::string site;
    std::vector<CatalogItem> items;

    // Distinct categories in feed order, for the Browse tabs.
    std::vector<std::string> Categories() const;
};

// Parses the raw JSON. Unknown fields are ignored, missing fields default.
// Returns false (and fills `error`) only when the document is not usable.
bool ParseCatalog(std::string_view json, Catalog& out, std::string& error);

// Extracts "owner/repo" from any github.com URL.
std::string GitHubRepoFromUrl(std::string_view url);

}  // namespace xbv::core
