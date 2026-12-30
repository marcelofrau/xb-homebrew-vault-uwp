// Installed package snapshot (platform-neutral) and catalog matching.
#pragma once

#include "Core/Catalog.h"
#include "Core/Version.h"

#include <optional>
#include <string>
#include <vector>

namespace xbv::core {

enum class SignatureKind { None, Developer, Enterprise, Store, System, Unknown };

struct InstalledPackage {
    std::string name;         // Package.Id.Name
    std::string familyName;   // Package.Id.FamilyName
    std::string fullName;     // Package.Id.FullName
    std::string displayName;  // Package.DisplayName
    std::string publisher;
    Version version;
    SignatureKind signature = SignatureKind::Unknown;
    bool isFramework = false;
    bool isResource = false;
    bool isDevelopmentMode = false;
    std::wstring installedPath;

    // Homebrew = sideloaded, not a framework/resource, not Store/System signed.
    bool IsHomebrew() const;
};

enum class InstallState { NotInstalled, Installed, UpdateAvailable };

// Finds the catalog item for an installed package.
//
// TODO(M1): load package-overrides.json (same file as the desktop app:
// raw.githubusercontent.com/marcelofrau/xb-homebrew-vault/main/XBVault/Assets/package-overrides.json,
// AppUrls.cs:21-22) and apply packageFamilyNameOverrides / packageIdentityAliases
// before this name heuristic. Match order on desktop: VersionCheckerService.cs:65-89.
std::optional<size_t> MatchCatalogItem(const InstalledPackage& pkg, const Catalog& catalog);

InstallState StateFor(const CatalogItem& item, const InstalledPackage* installed);

}  // namespace xbv::core
