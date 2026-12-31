// Turns catalog download links into concrete files to fetch.
//
// Port target: xb-homebrew-vault XBVault/Services/UrlResolverService.cs
// (dispatch :65-79, GitHub :88-282, GoFile :401-449, Google Drive :455-486,
// OneDrive :492-527, generic :533-576). All ported; never throws, failures come
// back as Resolved{ok=false, error}. See docs/catalog.md.
#pragma once

#include "Core/AssetClassifier.h"
#include "Core/Catalog.h"

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace xbv::svc {

struct Resolved {
    bool ok = false;
    std::string error;
    core::ReleaseAsset main;
    std::vector<core::ReleaseAsset> dependencies;
};

Resolved ResolveItem(const core::CatalogItem& item);
Resolved ResolveUrl(const std::string& url);

// Resolves a GitHub repo or release URL while skipping any asset URLs already
// tried (for example when a catalog points to a setup/helper .zip while the
// same GitHub release ships the real .msix/.appx).
Resolved ResolveGitHubRelease(const std::string& releaseOrRepoUrl, const std::set<std::string>& excludeUrls = {});

// If `url` is a GitHub release asset link (github.com/<o>/<r>/releases/download/<tag>/<file>),
// returns the parent release URL (https://github.com/<o>/<r>/releases/tag/<tag>).
std::optional<std::string> GitHubReleaseUrlFromAsset(const std::string& url);

// File name from the URL path (no query/fragment), percent-decoding not applied.
std::string FileNameFromUrl(const std::string& url);

}  // namespace xbv::svc
