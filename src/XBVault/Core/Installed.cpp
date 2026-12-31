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

// Strip common suffixes that ports add to their identity/display names (repeatedly).
std::string StripPortSuffix(std::string s) {
    bool changed = true;
    while (changed) {
        changed = false;
        for (const char* suffix : {"launcher", "frontend", "uwp", "xbox", "port", "pc"}) {
            const size_t n = strlen(suffix);
            if (s.size() > n + 2 && s.compare(s.size() - n, n, suffix) == 0) {
                s.resize(s.size() - n);
                changed = true;
                break;
            }
        }
    }
    return s;
}

bool EqualsNoCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (tolower(static_cast<unsigned char>(a[i])) != tolower(static_cast<unsigned char>(b[i]))) return false;
    return true;
}

bool StartsWithNoCase(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() && EqualsNoCase(text.substr(0, prefix.size()), prefix);
}

bool ContainsNoCase(std::string_view text, std::string_view sub) {
    if (sub.empty() || sub.size() > text.size()) return false;
    auto it = std::search(text.begin(), text.end(), sub.begin(), sub.end(), [](char a, char b) {
        return tolower(static_cast<unsigned char>(a)) == tolower(static_cast<unsigned char>(b));
    });
    return it != text.end();
}

// port of VersionCheckerService.cs:635-650 (ContainsAsWord)
bool ContainsAsWord(std::string_view text, std::string_view word) {
    if (text.empty() || word.empty() || word.size() > text.size()) return false;
    for (size_t i = 0; i + word.size() <= text.size(); ++i) {
        if (!EqualsNoCase(text.substr(i, word.size()), word)) continue;
        const bool startOk = i == 0 || !isalnum(static_cast<unsigned char>(text[i - 1]));
        const size_t end = i + word.size();
        const bool endOk = end >= text.size() || !isalnum(static_cast<unsigned char>(text[end]));
        if (startOk && endOk) return true;
    }
    return false;
}

// port of VersionCheckerService.cs:587-594 (HasSubtitleSuffix)
bool HasSubtitleSuffix(std::string_view catalogTitle, std::string_view pkgName) {
    if (catalogTitle.size() <= pkgName.size() || !StartsWithNoCase(catalogTitle, pkgName)) return false;
    const std::string_view rest = catalogTitle.substr(pkgName.size());
    return StartsWithNoCase(rest, ":") || StartsWithNoCase(rest, " (");
}

std::string UrlFileStem(std::string_view url) {
    const size_t end = url.find_first_of("?#");
    std::string_view path = end == std::string_view::npos ? url : url.substr(0, end);
    const size_t slash = path.find_last_of('/');
    if (slash != std::string_view::npos) path = path.substr(slash + 1);
    const size_t dot = path.find_last_of('.');
    if (dot != std::string_view::npos) path = path.substr(0, dot);
    return std::string(path);
}

bool IsPackageArtifactUrl(std::string_view url) {
    const size_t end = url.find_first_of("?#");
    const std::string_view path = end == std::string_view::npos ? url : url.substr(0, end);
    for (const char* ext : {".appx", ".msix", ".appxbundle", ".msixbundle", ".zip"}) {
        const size_t n = strlen(ext);
        if (path.size() >= n && EqualsNoCase(path.substr(path.size() - n), ext)) return true;
    }
    return false;
}

std::vector<std::string_view> ItemDownloadUrls(const CatalogItem& it) {
    std::vector<std::string_view> urls;
    if (!it.downloadUrl.empty()) urls.push_back(it.downloadUrl);
    for (const auto& d : it.downloads)
        if (!d.url.empty()) urls.push_back(d.url);
    return urls;
}

// port of VersionCheckerService.cs:607-633 (DownloadUrlContains)
bool DownloadUrlContains(std::string_view value, const CatalogItem& it) {
    if (value.size() < 3) return false;
    for (std::string_view u : ItemDownloadUrls(it)) {
        const std::string stem = UrlFileStem(u);
        if (stem.size() < 3 || !ContainsAsWord(stem, value)) continue;
        if (value.size() <= 5) return true;
        const size_t shorter = (std::min)(value.size(), stem.size());
        const size_t longer = (std::max)(value.size(), stem.size());
        if (shorter * 2 >= longer) return true;
    }
    return false;
}

// port of VersionCheckerService.cs:652-699 (DownloadFilenameTokenStartsWith + DownloadTokenPrefixMatch)
bool DownloadTokenMatches(std::string_view pkgName, std::string_view pfn, const CatalogItem& it) {
    for (std::string_view u : ItemDownloadUrls(it)) {
        if (!IsPackageArtifactUrl(u)) continue;
        const std::string stem = UrlFileStem(u);
        if (stem.empty()) continue;
        const size_t us = stem.find('_');
        const std::string_view token = us == std::string_view::npos ? std::string_view(stem) : std::string_view(stem).substr(0, us);
        if (pkgName.size() >= 3 && token.size() >= pkgName.size() && StartsWithNoCase(token, pkgName)) return true;
        if (pfn.size() >= 4 && token.size() >= 4 &&
            (StartsWithNoCase(pfn, token) || StartsWithNoCase(token, pfn))) {
            const size_t shorter = (std::min)(token.size(), pfn.size());
            const size_t longer = (std::max)(token.size(), pfn.size());
            if (shorter * 2 >= longer) return true;
        }
    }
    return false;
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

std::string FullNameBase(const std::string& fullName) {
    const size_t idx = fullName.find('_');
    return idx != std::string::npos && idx > 0 ? fullName.substr(0, idx) : fullName;
}

// port of VersionCheckerService.cs:261-277 (IsExactIdentityMatch)
bool IsExactIdentityMatch(const CatalogItem& it, const InstalledPackage& pkg, const std::string& pfn,
                          const std::string& fullBase) {
    if (!pkg.name.empty() &&
        (EqualsNoCase(it.title, pkg.name) || EqualsNoCase(it.appId, pkg.name) || EqualsNoCase(it.id, pkg.name)))
        return true;
    if (!pkg.displayName.empty() && EqualsNoCase(it.title, pkg.displayName)) return true;
    if (!pfn.empty() && EqualsNoCase(it.title, pfn)) return true;
    if (!fullBase.empty() && EqualsNoCase(it.title, fullBase)) return true;
    return false;
}

// port of VersionCheckerService.cs:314-440 (IsPackageMatch heuristics)
bool IsHeuristicMatch(const CatalogItem& it, const InstalledPackage& pkg, const std::string& pfn,
                      const std::string& fullBase) {
    if (IsExactIdentityMatch(it, pkg, pfn, fullBase)) return true;

    // E0d: AppId/Id word-contains inside pkg.name with >=50% length ratio guard
    if (!it.appId.empty() && it.appId.size() < pkg.name.size() && it.appId.size() * 2 >= pkg.name.size() &&
        ContainsAsWord(pkg.name, it.appId))
        return true;
    if (!it.id.empty() && it.id.size() < pkg.name.size() && it.id.size() * 2 >= pkg.name.size() &&
        ContainsAsWord(pkg.name, it.id))
        return true;

    // E1: Alphanumeric normalization
    const std::string catNorm = Normalize(it.title);
    const std::string catIdNorm = Normalize(it.id);
    const std::string catAppNorm = Normalize(it.appId);
    const std::string pkgNameNorm = Normalize(pkg.name);
    const std::string pkgDisplayNorm = Normalize(pkg.displayName);
    const std::string pfnNorm = Normalize(pfn);
    const std::string fullBaseNorm = Normalize(fullBase);

    if (!pkgNameNorm.empty() && (pkgNameNorm == catNorm || pkgNameNorm == catIdNorm || pkgNameNorm == catAppNorm))
        return true;
    if (!pkgDisplayNorm.empty() && pkgDisplayNorm == catNorm) return true;
    if (!pfnNorm.empty() && pfnNorm == catNorm) return true;

    // E1.1: Safe prefix / containment (catNorm >= 6 prevents short names like DOOM/HeXen matching unrelated apps)
    if (catNorm.size() >= 6) {
        if (pkgNameNorm.size() >= 6 && StartsWithNoCase(pkgNameNorm, catNorm)) return true;
        if (pkgDisplayNorm.size() >= 6) {
            if (StartsWithNoCase(pkgDisplayNorm, catNorm)) return true;
            if (ContainsNoCase(pkgDisplayNorm, catNorm) && catNorm.size() * 100 >= pkgDisplayNorm.size() * 55)
                return true;
        }
        if (pfnNorm.size() >= 6 && (StartsWithNoCase(catNorm, pfnNorm) || StartsWithNoCase(pfnNorm, catNorm)))
            return true;
    }

    // E1.1c: Catalog title extends installed name with ":" or " (" subtitle
    if (pkg.name.size() >= 6 && HasSubtitleSuffix(it.title, pkg.name)) return true;

    // E1.1f: FullName base prefix
    if (catNorm.size() >= 4 && fullBaseNorm.size() >= 4 && StartsWithNoCase(fullBaseNorm, catNorm)) return true;

    // E1.2: Strip common port suffixes (uwp/xbox/port/frontend/launcher/pc) on both sides
    const std::string catTitleBase = StripPortSuffix(catNorm);
    const std::string catIdBase = StripPortSuffix(catIdNorm);
    const std::string catAppBase = StripPortSuffix(catAppNorm);
    const std::string nameBase = StripPortSuffix(pkgNameNorm);
    const std::string displayBase = StripPortSuffix(pkgDisplayNorm);
    const std::string pfnBase = StripPortSuffix(pfnNorm);

    if (nameBase.size() >= 3 &&
        (nameBase == catTitleBase || nameBase == catAppBase || nameBase == catIdBase))
        return true;
    if (displayBase.size() >= 3 &&
        (displayBase == catTitleBase || displayBase == catAppBase || displayBase == catIdBase))
        return true;
    if (pfnBase.size() >= 3 &&
        (pfnBase == catTitleBase || pfnBase == catAppBase || pfnBase == catIdBase))
        return true;

    // E2: Download URL filename contains package Name or DisplayName
    if (DownloadUrlContains(pkg.name, it) ||
        (pkg.displayName.size() >= 5 && DownloadUrlContains(pkg.displayName, it)))
        return true;

    // E2.1 + E4: Download filename token prefix match
    if (DownloadTokenMatches(pkg.name, pfn, it)) return true;

    // E3: Reverse — catalog.appId word-contains PFN
    if (!it.appId.empty() && !pfn.empty() && pfn.size() * 2 >= it.appId.size() && ContainsAsWord(it.appId, pfn))
        return true;

    return false;
}

}  // namespace

bool InstalledPackage::IsHomebrew() const {
    if (isFramework || isResource) return false;
    return signature != SignatureKind::Store && signature != SignatureKind::System;
}

std::optional<size_t> MatchCatalogItem(const InstalledPackage& pkg, const Catalog& catalog, const Overrides* ov) {
    // This UWP app ("XBHomebrewVault.Uwp") uses its own self-update channel and must never
    // match the desktop "xb-homebrew-vault" catalog entry (which ships PC builds v2.x).
    if (EqualsNoCase(pkg.name, "XBHomebrewVault.Uwp")) return std::nullopt;

    const std::string pfn = pkg.familyName.empty() ? std::string() : StripFamilyName(pkg.familyName);
    const std::string fullBase = pkg.fullName.empty() ? std::string() : FullNameBase(pkg.fullName);

    if (ov) {
        // port of VersionCheckerService.cs:65-89 step 1: exact catalog name wins over aliases.
        if (!pkg.name.empty())
            for (size_t i = 0; i < catalog.items.size(); ++i)
                if (EqualsNoCase(catalog.items[i].title, pkg.name) || EqualsNoCase(catalog.items[i].appId, pkg.name) ||
                    EqualsNoCase(catalog.items[i].id, pkg.name))
                    return i;

        // step 2 (:115-135): identity aliases, never for Store/System packages.
        if (pkg.signature != SignatureKind::Store && pkg.signature != SignatureKind::System)
            if (const IdentityAlias* alias = ov->FindAlias(pkg.familyName, pkg.name))
                if (auto i = FindById(catalog, alias->catalogId)) return i;

        // step 3 (:268-312, FindOverrideMatch): family name (publisher id stripped), then package name.
        if (!pfn.empty())
            if (const std::string* id = ov->CatalogIdForFamilyName(pfn))
                if (auto i = FindById(catalog, *id)) return i;
        if (const std::string* id = ov->CatalogIdForName(pkg.name))
            if (auto i = FindById(catalog, *id)) return i;
    }

    // step 4 (:248-260, FindHeuristicMatch): exact identity match always beats looser matches.
    std::optional<size_t> first;
    for (size_t i = 0; i < catalog.items.size(); ++i) {
        const CatalogItem& it = catalog.items[i];
        if (!IsHeuristicMatch(it, pkg, pfn, fullBase)) continue;
        if (IsExactIdentityMatch(it, pkg, pfn, fullBase)) return i;
        if (!first) first = i;
    }
    return first;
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
