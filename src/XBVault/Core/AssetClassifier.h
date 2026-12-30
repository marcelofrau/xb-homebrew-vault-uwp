// Picks the installable asset out of a release and tells packages from dependencies.
//
// Straight port of xb-homebrew-vault XBVault/Services/UrlResolverService.cs:320-395
// (SelectBestGitHubAsset / ScoreGitHubAsset) and the regexes at :582-598. Keep the
// two in sync: when the desktop app changes a rule, change it here and add a test
// case to tests/ (see docs/catalog.md#asset-selection).
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace xbv::core {

struct ReleaseAsset {
    std::string name;  // file name, e.g. "Ymir_0.4.4.1440_x64.msix"
    std::string url;   // browser_download_url
    uint64_t size = 0;
};

enum class PackageKind { NotPackage, Bundle, Package, Zip };

PackageKind KindFromFileName(std::string_view fileName);

bool IsSupportedAssetExtension(std::string_view fileName);
bool IsDependencyName(std::string_view fileName);  // VCLibs, UI.Xaml, .NET, WindowsAppRuntime, ...

int ScoreAsset(std::string_view fileName, bool releaseHasStandaloneDependency);

// Returns the best main-package asset, or nullopt when nothing scores >= 0.
std::optional<ReleaseAsset> SelectBestAsset(const std::vector<ReleaseAsset>& assets);

// Dependencies that ship next to the main asset (x64 / neutral only).
std::vector<ReleaseAsset> SelectDependencies(const std::vector<ReleaseAsset>& assets);

}  // namespace xbv::core
