#include "pch.h"
#include "Core/Installed.h"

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

}  // namespace

bool InstalledPackage::IsHomebrew() const {
    if (isFramework || isResource) return false;
    return signature != SignatureKind::Store && signature != SignatureKind::System;
}

std::optional<size_t> MatchCatalogItem(const InstalledPackage& pkg, const Catalog& catalog) {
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

InstallState StateFor(const CatalogItem& item, const InstalledPackage* installed) {
    if (!installed) return InstallState::NotInstalled;
    const auto available = Version::Parse(item.version);
    if (available && installed->version < *available) return InstallState::UpdateAvailable;
    return InstallState::Installed;
}

}  // namespace xbv::core
