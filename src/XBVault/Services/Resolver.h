// Turns catalog download links into concrete files to fetch.
//
// Port target: xb-homebrew-vault XBVault/Services/UrlResolverService.cs
// (dispatch :65-79, GitHub :88-282, GoFile :401-449, Google Drive :455-486,
// OneDrive :492-527, generic :533-576). Implemented so far: direct links and
// GitHub releases (latest / tag) through the REST API. See docs/catalog.md.
#pragma once

#include "Core/AssetClassifier.h"
#include "Core/Catalog.h"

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

// File name from the URL path (no query/fragment), percent-decoding not applied.
std::string FileNameFromUrl(const std::string& url);

}  // namespace xbv::svc
