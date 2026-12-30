#include "pch.h"
#include "Core/Installed.h"
#include "Core/Overrides.h"

namespace xbv::core {

namespace {

// Lowercase alphanumerics only: "Ymir.Uwp" -> "ymiruwp", "DuckStation Xbox" -> "duckstationxbox".
std::string Normalize(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s)
        if (isalnum(c)) out.push_back(static_cast<char>(tolower(c)));
    return out;
}

// Strip common suffixes that ports add to their identity names.
std::string StripPortSuffix(std::string s) {
    for (const char* suffix : {"uwp", "xbox", "port"}) {
        const size_t n = strlen(suffix);
        if (s.size() > n + 2 && s.compare(s.size() - n, n, suffix) == 0) s.resize(s.size() - n);
    }
    return s;
}

bool EqualsNoCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (tolower(static_cast<unsigned char>(a[i])) != tolower(static_cast<unsigned char>(b[i]))) return false;
    return true;
}

std::optional<size_t> FindById(const Catalog& catalog, std::string_view id) {
    for (size_t i = 0; i < catalog.items.size(); ++i)
        if (EqualsNoCase(catalog.items[i].id, id)) return i;
    return std::nullopt;
}

// PackageFamilyName "Name_publisherId" -> "Name" (VersionCheckerService.cs:StripPackageFamilyName).
std::string StripFamilyName(const std::string& family) {
    const size_t idx = family.rfind('_');
    return idx != std::string::npos && idx > 0 ? family.substr(0, idx) : family;
}

}  // namespace

bool InstalledPackage::IsHomebrew() const {
    if (isFramework || isResource) return false;
    return signature != SignatureKind::Store && signature != SignatureKind::System;
}

std::optional<size_t> MatchCatalogItem(const InstalledPackage& pkg, const Catalog& catalog, const Overrides* ov) {
    if (ov) {
        // port of VersionCheckerService.cs:65-89 step 1: exact catalog name wins over aliases.
        if (!pkg.name.empty())
            for (size_t i = 0; i < catalog.items.size(); ++i)
                if (EqualsNoCase(catalog.items[i].appId, pkg.name) || EqualsNoCase(catalog.items[i].id, pkg.name)) return i;

        // step 2 (:115-135): identity aliases, never for Store/System packages.
        if (pkg.signature != SignatureKind::Store && pkg.signature != SignatureKind::System)
            if (const IdentityAlias* alias = ov->FindAlias(pkg.familyName, pkg.name))
                if (auto i = FindById(catalog, alias->catalogId)) return i;

        // step 3 (:268-312, FindOverrideMatch): family name (publisher id stripped), then package name.
        if (!pkg.familyName.empty())
            if (const std::string* id = ov->CatalogIdForFamilyName(StripFamilyName(pkg.familyName)))
                if (auto i = FindById(catalog, *id)) return i;
        if (const std::string* id = ov->CatalogIdForName(pkg.name))
            if (auto i = FindById(catalog, *id)) return i;
    }

    // step 4: heuristics.
    const std::string name = Normalize(pkg.name);
    const std::string display = Normalize(pkg.displayName);
    const std::string nameBase = StripPortSuffix(name);

    // 1) exact id/appId against identity name; 2) title against display name;
    // 3) suffix-stripped identity name. First hit wins.
    for (int pass = 0; pass < 3; ++pass) {
        for (size_t i = 0; i < catalog.items.size(); ++i) {
            const CatalogItem& it = catalog.items[i];
            switch (pass) {
                case 0:
                    if (name == Normalize(it.appId) || name == Normalize(it.id)) return i;
                    break;
                case 1:
                    if (!display.empty() && display == Normalize(it.title)) return i;
                    break;
                case 2:
                    if (nameBase.size() >= 3 &&
                        (nameBase == StripPortSuffix(Normalize(it.appId)) || nameBase == StripPortSuffix(Normalize(it.id))))
                        return i;
                    break;
            }
        }
    }
    return std::nullopt;
}

InstallState StateFor(const CatalogItem& item, const InstalledPackage* installed, const Overrides* ov) {
    if (!installed) return InstallState::NotInstalled;
    // port of VersionCheckerService.cs:226-241 (GetEffectiveVersion)
    const std::string* mapped = ov ? ov->PackageVersionFor(item.id, item.version) : nullptr;
    const auto available = Version::Parse(mapped ? *mapped : item.version);
    if (available && installed->version < *available) return InstallState::UpdateAvailable;
    return InstallState::Installed;
}

}  // namespace xbv::core
