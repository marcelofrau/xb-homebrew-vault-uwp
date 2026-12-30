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

struct Overrides;  // Core/Overrides.h

// Finds the catalog item for an installed package. Order as on desktop
// (VersionCheckerService.cs:65-89): exact name, identity alias, family-name / name
// overrides, then the name heuristics. `overrides` may be null (heuristics only).
std::optional<size_t> MatchCatalogItem(const InstalledPackage& pkg, const Catalog& catalog,
                                       const Overrides* overrides = nullptr);

// With `overrides`, the catalog version is first mapped through versionOverrides
// (VersionCheckerService.cs:226-241) before the comparison.
InstallState StateFor(const CatalogItem& item, const InstalledPackage* installed, const Overrides* overrides = nullptr);

}  // namespace xbv::core
