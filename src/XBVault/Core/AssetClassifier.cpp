#include "pch.h"
#include "Core/AssetClassifier.h"

#include <regex>

namespace xbv::core {

namespace {

using std::regex;
constexpr auto kFlags = regex::ECMAScript | regex::icase | regex::optimize;

// Verbatim from UrlResolverService.cs:582-598 (.NET and ECMAScript agree on this subset).
const regex& XboxOrUwp() {
    static const regex r(R"((?:^|[._\-])(xbox|uwp)(?:$|[._\-]))", kFlags);
    return r;
}
const regex& X64Arch() {
    static const regex r(R"((?:^|[._\-])(x64|amd64|x86_64)(?:$|[._\-]))", kFlags);
    return r;
}
const regex& NonX64Arch() {
    static const regex r(R"((?:^|[._\-])(arm64|arm32|armv7|arm|win32|x86)(?:$|[._\-]))", kFlags);
    return r;
}
const regex& Dependency() {
    static const regex r(
        R"((microsoft\.(vclibs|net\.|ui\.xaml|services\.store|windowsappruntime|directx|webview2)|vclibs|\.net\.native|\.net\.core|ui\.xaml|windowsappsdk|directx|webview2|(?:^|[._\-])(dependencies|deps)(?:$|[._\-])))",
        kFlags);
    return r;
}
const regex& NonXboxOs() {
    static const regex r(
        R"((?:^|[._\-])(linux|macos|osx|darwin|android|ios|flatpak|appimage|freebsd|switch|vita|ps4|ps5|wiiu|steamdeck|ubuntu|debian|fedora)(?:$|[._\-]))",
        kFlags);
    return r;
}
const regex& Nintendo3ds() {
    static const regex r(R"((?:^|[._\-])3ds(?:$|[._\-]))", kFlags);
    return r;
}
const regex& NonPackageZipContent() {
    static const regex r(
        R"((?:^|[._\-])(symbols|pdb|debug|source|src|assets|shaders|overlays|cheats|bios|docs|checksums?)(?:$|[._\-]))",
        kFlags);
    return r;
}

bool Search(const regex& r, std::string_view s) { return std::regex_search(s.begin(), s.end(), r); }

std::string LowerExt(std::string_view fileName) {
    const size_t dot = fileName.find_last_of('.');
    if (dot == std::string_view::npos) return {};
    std::string ext(fileName.substr(dot));
    for (char& c : ext) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    return ext;
}

bool ContainsNoCase(std::string_view hay, std::string_view needle) {
    auto it = std::search(hay.begin(), hay.end(), needle.begin(), needle.end(), [](char a, char b) {
        return tolower(static_cast<unsigned char>(a)) == tolower(static_cast<unsigned char>(b));
    });
    return it != hay.end();
}

}  // namespace

PackageKind KindFromFileName(std::string_view fileName) {
    const std::string ext = LowerExt(fileName);
    if (ext == ".msixbundle" || ext == ".appxbundle" || ext == ".emsixbundle" || ext == ".eappxbundle")
        return PackageKind::Bundle;
    if (ext == ".msix" || ext == ".appx" || ext == ".emsix" || ext == ".eappx" || ext == ".xvc")
        return PackageKind::Package;
    if (ext == ".zip") return PackageKind::Zip;
    return PackageKind::NotPackage;
}

bool IsSupportedAssetExtension(std::string_view fileName) {
    return KindFromFileName(fileName) != PackageKind::NotPackage;
}

bool IsDependencyName(std::string_view fileName) { return Search(Dependency(), fileName); }

int ScoreAsset(std::string_view fileName, bool hasStandaloneDep) {
    const PackageKind kind = KindFromFileName(fileName);
    const bool isXboxOrUwp = Search(XboxOrUwp(), fileName);

    int score = -1000;
    switch (kind) {
        case PackageKind::Bundle: score = 100; break;
        case PackageKind::Package: score = 95; break;
        case PackageKind::Zip: score = 60; break;
        case PackageKind::NotPackage: break;
    }

    if (isXboxOrUwp) score += 40;
    // A release that ships an Xbox/UWP zip *and* loose dependency appx files
    // usually bundles main package + Dependencies\ inside the zip.
    if (kind == PackageKind::Zip && isXboxOrUwp && hasStandaloneDep) score += 60;

    const bool x64 = Search(X64Arch(), fileName);
    if (x64) score += 15;
    else if (ContainsNoCase(fileName, "neutral")) score += 10;

    if (IsDependencyName(fileName)) score -= 150;
    if (Search(NonXboxOs(), fileName)) score -= 200;
    // "3ds" may describe the emulated system rather than the target platform.
    if (!isXboxOrUwp && Search(Nintendo3ds(), fileName)) score -= 200;
    if (Search(NonPackageZipContent(), fileName)) score -= 100;
    if (Search(NonX64Arch(), fileName) && !x64) score -= 40;
    return score;
}

std::optional<ReleaseAsset> SelectBestAsset(const std::vector<ReleaseAsset>& assets) {
    std::vector<const ReleaseAsset*> candidates;
    for (const auto& a : assets)
        if (IsSupportedAssetExtension(a.name)) candidates.push_back(&a);
    if (candidates.empty()) return std::nullopt;

    const bool hasDep = std::any_of(candidates.begin(), candidates.end(),
                                    [](const ReleaseAsset* a) { return IsDependencyName(a->name); });
    const ReleaseAsset* best = nullptr;
    int bestScore = std::numeric_limits<int>::min();
    for (const ReleaseAsset* a : candidates) {
        const int s = ScoreAsset(a->name, hasDep);
        if (s > bestScore) {
            bestScore = s;
            best = a;
        }
    }
    if (!best || bestScore < 0) return std::nullopt;
    return *best;
}

std::vector<ReleaseAsset> SelectDependencies(const std::vector<ReleaseAsset>& assets) {
    std::vector<ReleaseAsset> deps;
    for (const auto& a : assets) {
        const PackageKind k = KindFromFileName(a.name);
        if (k != PackageKind::Package && k != PackageKind::Bundle) continue;
        if (!IsDependencyName(a.name)) continue;
        if (Search(NonX64Arch(), a.name) && !Search(X64Arch(), a.name)) continue;  // drop arm/x86 deps
        deps.push_back(a);
    }
    return deps;
}

}  // namespace xbv::core
