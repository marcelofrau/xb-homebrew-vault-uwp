// package-overrides.json: maps installed packages to catalog entries and
// reconciles catalog versions with the version the package really reports.
//
// Port of xb-homebrew-vault XBVault/Services/PackageOverrideService.cs (parse + lookups).
// Pure C++, no WinRT. Loading (embedded copy / download) is done by Services/Store.
#pragma once

#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace xbv::core {

inline constexpr const char* kOverridesUrl =
    "https://raw.githubusercontent.com/marcelofrau/xb-homebrew-vault/main/XBVault/Assets/package-overrides.json";

struct IdentityAlias {
    std::string catalogId;
    std::string packageFamilyName;  // may be empty
    std::string packageName;        // may be empty
    bool current = false;           // alias marks the identity the catalog currently ships
};

// All keys are stored lowercased (the desktop dictionaries are OrdinalIgnoreCase).
struct Overrides {
    std::unordered_map<std::string, std::string> byFamilyName;  // PFN (no _publisherId) -> catalogId
    std::unordered_map<std::string, std::string> byName;        // package name -> catalogId
    std::unordered_map<std::string, std::string> imageByFamilyName;  // PFN (no _publisherId) -> imageUrl
    std::unordered_map<std::string, std::string> imageByName;        // package name -> imageUrl
    // key: lower(catalogId) + '\n' + catalogVersion  ->  packageVersion
    std::unordered_map<std::string, std::string> versions;
    std::unordered_map<std::string, IdentityAlias> aliasByFamilyName;
    std::unordered_map<std::string, IdentityAlias> aliasByName;
    std::unordered_set<std::string> ambiguousFamilyNames;
    std::unordered_set<std::string> ambiguousNames;

    // Each returns nullptr / empty when there is no entry. Inputs are matched case-insensitively.
    const std::string* CatalogIdForFamilyName(std::string_view pfnWithoutPublisher) const;
    const std::string* CatalogIdForName(std::string_view packageName) const;
    const std::string* ImageUrlForFamilyName(std::string_view pfnWithoutPublisher) const;
    const std::string* ImageUrlForName(std::string_view packageName) const;
    const IdentityAlias* FindAlias(std::string_view familyName, std::string_view packageName) const;
    const std::string* PackageVersionFor(std::string_view catalogId, std::string_view catalogVersion) const;
};

// Parses and MERGES into `out` (later calls override earlier keys, like ParseAndMerge on desktop).
// Returns false with `error` set only for invalid JSON; unknown or malformed entries are skipped.
bool ParseOverrides(std::string_view json, Overrides& out, std::string& error);

}  // namespace xbv::core
