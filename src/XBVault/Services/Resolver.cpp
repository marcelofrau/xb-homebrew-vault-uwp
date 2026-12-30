#include "pch.h"
#include "Services/Resolver.h"
#include "Platform/Http.h"
#include "Platform/Log.h"

#include "nlohmann/json.hpp"

namespace xbv::svc {

namespace {

struct GitHubRef {
    std::string owner, repo, tag;  // tag empty = latest
};

// github.com/{o}/{r}[/releases[/latest|/tag/{tag}]] (UrlResolverService.cs:88-150).
std::optional<GitHubRef> ParseGitHubReleaseUrl(const std::string& url) {
    constexpr std::string_view host = "github.com/";
    const size_t at = url.find(host);
    if (at == std::string::npos || url.find("api.github.com") != std::string::npos) return std::nullopt;
    std::string rest = url.substr(at + host.size());
    rest = rest.substr(0, rest.find_first_of("?#"));
    std::vector<std::string> seg;
    size_t pos = 0;
    while (pos < rest.size()) {
        const size_t slash = rest.find('/', pos);
        seg.push_back(rest.substr(pos, slash == std::string::npos ? std::string::npos : slash - pos));
        if (slash == std::string::npos) break;
        pos = slash + 1;
    }
    while (!seg.empty() && seg.back().empty()) seg.pop_back();
    if (seg.size() < 2) return std::nullopt;
    GitHubRef ref{seg[0], seg[1], {}};
    if (seg.size() == 2) return ref;
    if (seg[2] != "releases") return std::nullopt;  // tree/, blob/, issues/ ...: not a release
    if (seg.size() >= 5 && seg[3] == "tag") ref.tag = seg[4];
    return ref;
}

Resolved FromGitHub(const GitHubRef& ref) {
    Resolved r;
    const std::string api = "https://api.github.com/repos/" + ref.owner + "/" + ref.repo +
                            (ref.tag.empty() ? "/releases/latest" : "/releases/tags/" + ref.tag);
    // Headers as on desktop (UrlResolverService.cs:241-247). Unauthenticated limit: 60 req/h per IP.
    const net::Response resp = net::GetString(api, {{"Accept", "application/vnd.github+json"}});
    if (!resp.ok) {
        // TODO(M2): on 404 try /releases?per_page=1; on 403/429 fall back to scraping
        // github.com/{o}/{r}/releases/expanded_assets/{tag} (UrlResolverService.cs:199-239).
        r.error = "GitHub API: " + resp.error;
        return r;
    }
    const auto doc = nlohmann::json::parse(resp.body, nullptr, false);
    std::vector<core::ReleaseAsset> assets;
    if (doc.is_object() && doc.contains("assets") && doc["assets"].is_array()) {
        for (const auto& a : doc["assets"]) {
            core::ReleaseAsset ra;
            ra.name = a.value("name", "");
            ra.url = a.value("browser_download_url", "");
            ra.size = a.value("size", 0ull);
            if (!ra.name.empty() && !ra.url.empty()) assets.push_back(std::move(ra));
        }
    }
    auto best = core::SelectBestAsset(assets);
    if (!best) {
        r.error = "no Xbox package in release " + ref.owner + "/" + ref.repo;
        return r;
    }
    r.ok = true;
    r.main = *best;
    for (auto& dep : core::SelectDependencies(assets))
        if (dep.url != r.main.url) r.dependencies.push_back(std::move(dep));
    return r;
}

}  // namespace

std::string FileNameFromUrl(const std::string& url) {
    std::string path = url.substr(0, url.find_first_of("?#"));
    const size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

Resolved ResolveUrl(const std::string& url) {
    Resolved r;
    const std::string name = FileNameFromUrl(url);
    if (core::IsSupportedAssetExtension(name)) {  // direct link (incl. github.com/.../releases/download/...)
        r.ok = true;
        r.main = {name, url, 0};
        return r;
    }
    if (auto gh = ParseGitHubReleaseUrl(url)) return FromGitHub(*gh);

    // TODO(M2): GoFile (api.gofile.io), Google Drive (uc?export=download&id=),
    // OneDrive (download=1), generic HTML scrape. Spec in docs/catalog.md#resolvers.
    r.error = "download host not supported yet: " + url;
    return r;
}

Resolved ResolveItem(const core::CatalogItem& item) {
    std::vector<std::string> urls;
    for (const auto& d : item.downloads)
        if (!d.url.empty()) urls.push_back(d.url);
    if (urls.empty() && !item.downloadUrl.empty()) urls.push_back(item.downloadUrl);
    if (urls.empty()) return Resolved{false, "catalog entry has no download link", {}, {}};

    // One link: resolve it as-is. Several: resolve each, then pick main/deps by score
    // (the desktop app treats the first non-dependency link as primary, CatalogApiService.cs:253).
    if (urls.size() == 1) return ResolveUrl(urls.front());

    std::vector<core::ReleaseAsset> all;
    std::string lastError;
    for (const auto& u : urls) {
        Resolved one = ResolveUrl(u);
        if (!one.ok) {
            lastError = one.error;
            continue;
        }
        all.push_back(one.main);
        for (auto& d : one.dependencies) all.push_back(std::move(d));
    }
    Resolved r;
    auto best = core::SelectBestAsset(all);
    if (!best) {
        r.error = lastError.empty() ? "no installable package among the download links" : lastError;
        return r;
    }
    r.ok = true;
    r.main = *best;
    for (auto& dep : core::SelectDependencies(all))
        if (dep.url != r.main.url) r.dependencies.push_back(std::move(dep));
    return r;
}

}  // namespace xbv::svc
