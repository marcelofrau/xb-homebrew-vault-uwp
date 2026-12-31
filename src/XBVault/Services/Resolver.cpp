#include "pch.h"
#include "Services/Resolver.h"
#include "Platform/Http.h"
#include "Platform/Log.h"

#include "nlohmann/json.hpp"

#include <algorithm>
#include <regex>
#include <unordered_set>

namespace xbv::svc {

namespace {
// Browser-like UA for generic hosts (UrlResolverService.cs:538).
const std::string kBrowserUserAgent = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36";
}  // namespace

namespace {

struct GitHubRef {
    std::string owner, repo, tag;  // tag empty = latest
};

struct SplitUrl {
    std::string scheme, host, path, query;  // host lowercased, path without query/fragment
};

SplitUrl Split(const std::string& url) {
    SplitUrl u;
    std::string rest = url;
    if (const size_t p = rest.find("://"); p != std::string::npos) {
        u.scheme = rest.substr(0, p);
        rest = rest.substr(p + 3);
    }
    rest = rest.substr(0, rest.find('#'));
    if (const size_t q = rest.find('?'); q != std::string::npos) {
        u.query = rest.substr(q + 1);
        rest.resize(q);
    }
    const size_t slash = rest.find('/');
    u.host = rest.substr(0, slash);
    u.path = slash == std::string::npos ? "/" : rest.substr(slash);
    std::transform(u.host.begin(), u.host.end(), u.host.begin(), [](unsigned char c) { return char(tolower(c)); });
    return u;
}

bool EqualsNoCase(std::string_view a, std::string_view b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](unsigned char x, unsigned char y) { return tolower(x) == tolower(y); });
}

bool StartsWithNoCase(std::string_view s, std::string_view prefix) {
    return s.size() >= prefix.size() && EqualsNoCase(s.substr(0, prefix.size()), prefix);
}

std::string Unescape(const std::string& s) {  // Uri.UnescapeDataString
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() + 0 && isxdigit(static_cast<unsigned char>(s[i + 1])) &&
            isxdigit(static_cast<unsigned char>(s[i + 2]))) {
            out.push_back(static_cast<char>(std::stoi(s.substr(i + 1, 2), nullptr, 16)));
            i += 2;
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

std::string Escape(const std::string& s) {  // Uri.EscapeDataString (RFC 3986 unreserved kept)
    std::string out;
    for (unsigned char c : s) {
        if (isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~') out.push_back(static_cast<char>(c));
        else out += log::Format("%%%02X", static_cast<unsigned>(c));
    }
    return out;
}

std::string SafeFileName(std::string name) {
    for (char& c : name)
        if (strchr("\\/:*?\"<>|", c) || static_cast<unsigned char>(c) < 0x20) c = '_';
    return name;
}

// Resolved from a plain URL + optional suggested name (the desktop (Url, FileName) tuple).
Resolved FromUrl(const std::string& url, std::string fileName) {
    Resolved r;
    std::string name = SafeFileName(fileName.empty() ? Unescape(FileNameFromUrl(url)) : fileName);
    if (name.empty()) name = "download";
    r.ok = true;
    r.main = {name, url, 0};
    return r;
}

Resolved Fail(std::string error) {
    Resolved r;
    r.error = std::move(error);
    return r;
}

// port of UrlResolverService.cs:88-150 (TryParseGitHubReleaseUrl)
std::optional<GitHubRef> ParseGitHubReleaseUrl(const std::string& url) {
    const SplitUrl u = Split(url);
    if (u.host != "github.com" && u.host != "www.github.com") return std::nullopt;
    std::vector<std::string> seg;
    size_t pos = 0;
    while (pos <= u.path.size()) {
        const size_t slash = u.path.find('/', pos);
        std::string part = u.path.substr(pos, slash == std::string::npos ? std::string::npos : slash - pos);
        if (!part.empty()) seg.push_back(Unescape(part));
        if (slash == std::string::npos) break;
        pos = slash + 1;
    }
    if (seg.size() < 2) return std::nullopt;
    GitHubRef ref{seg[0], seg[1], {}};
    if (ref.repo.size() > 4 && EqualsNoCase(std::string_view(ref.repo).substr(ref.repo.size() - 4), ".git"))
        ref.repo.resize(ref.repo.size() - 4);
    if (ref.owner.empty() || ref.repo.empty()) return std::nullopt;
    if (seg.size() == 2) return ref;
    if (!EqualsNoCase(seg[2], "releases")) return std::nullopt;  // tree/, blob/, issues/ ...
    if (seg.size() == 3) return ref;
    if (seg.size() == 4 && EqualsNoCase(seg[3], "latest")) return ref;
    if (seg.size() >= 5 && EqualsNoCase(seg[3], "tag")) {
        for (size_t i = 4; i < seg.size(); ++i) ref.tag += (i > 4 ? "/" : "") + seg[i];
        return ref;
    }
    return std::nullopt;
}

using Assets = std::vector<core::ReleaseAsset>;

// port of UrlResolverService.cs:263-276 (ParseGitHubReleaseJson)
Assets ParseReleaseJson(const nlohmann::json& rel) {
    Assets assets;
    if (!rel.is_object() || !rel.contains("assets") || !rel["assets"].is_array()) return assets;
    for (const auto& a : rel["assets"]) {
        if (!a.is_object()) continue;
        core::ReleaseAsset ra;
        if (a.contains("name") && a["name"].is_string()) ra.name = a["name"].get<std::string>();
        if (a.contains("browser_download_url") && a["browser_download_url"].is_string())
            ra.url = a["browser_download_url"].get<std::string>();
        if (a.contains("size") && a["size"].is_number_unsigned()) ra.size = a["size"].get<uint64_t>();
        if (!ra.name.empty() && !ra.url.empty()) assets.push_back(std::move(ra));
    }
    return assets;
}

// port of UrlResolverService.cs:296-316 (ParseGitHubExpandedAssetsHtml)
Assets ParseExpandedAssetsHtml(const std::string& html) {
    static const std::regex hrefRe(R"(href\s*=\s*["']([^"']*/releases/download/[^"']+)["'])", std::regex::ECMAScript | std::regex::icase);
    Assets assets;
    std::unordered_set<std::string> seen;
    for (auto it = std::sregex_iterator(html.begin(), html.end(), hrefRe); it != std::sregex_iterator(); ++it) {
        const std::string href = (*it)[1].str();
        const std::string full = StartsWithNoCase(href, "http") ? href : "https://github.com" + href;
        if (!seen.insert(Unescape(full)).second) continue;
        const size_t slash = full.rfind('/');
        if (slash == std::string::npos || slash + 1 >= full.size()) continue;
        std::string name = Unescape(full.substr(slash + 1));
        if (!name.empty()) assets.push_back({name, full, 0});
    }
    return assets;
}

const net::Headers kGitHubApiHeaders = {{"Accept", "application/vnd.github+json"}};

// port of UrlResolverService.cs:290-294 (FetchGitHubExpandedAssetsHtmlAsync)
bool FetchExpandedAssets(const std::string& owner, const std::string& repo, const std::string& tag, Assets& out,
                         std::string& error) {
    const net::Response resp =
        net::GetString("https://github.com/" + Escape(owner) + "/" + Escape(repo) + "/releases/expanded_assets/" + Escape(tag));
    if (!resp.ok) {
        error = "GitHub release assets page returned " + (resp.status ? "HTTP " + std::to_string(resp.status) : resp.error) + ".";
        return false;
    }
    out = ParseExpandedAssetsHtml(resp.body);
    return true;
}

// port of UrlResolverService.cs:181-239 (FetchGitHubReleaseAssetsAsync)
bool FetchReleaseAssets(const GitHubRef& ref, Assets& out, std::string& error) {
    const std::string o = Escape(ref.owner), r = Escape(ref.repo);
    const std::string label = ref.owner + "/" + ref.repo;
    if (!ref.tag.empty()) {
        const net::Response resp = net::GetString("https://api.github.com/repos/" + o + "/" + r + "/releases/tags/" + Escape(ref.tag), kGitHubApiHeaders);
        if (resp.ok) {
            out = ParseReleaseJson(nlohmann::json::parse(resp.body, nullptr, false));
            return true;
        }
        if (resp.status == 404) {
            error = "GitHub release '" + label + "@" + ref.tag + "' was not found.";
            return false;
        }
        if (resp.status == 0) {
            error = "GitHub API: " + resp.error;
            return false;
        }
        XBV_LOG_WARN("GitHub API returned %u, trying expanded_assets HTML fallback", resp.status);
        return FetchExpandedAssets(ref.owner, ref.repo, ref.tag, out, error);
    }

    const net::Response latest = net::GetString("https://api.github.com/repos/" + o + "/" + r + "/releases/latest", kGitHubApiHeaders);
    if (latest.ok) {
        out = ParseReleaseJson(nlohmann::json::parse(latest.body, nullptr, false));
        return true;
    }
    if (latest.status == 0) {
        error = "GitHub API: " + latest.error;
        return false;
    }
    if (latest.status == 404) {
        // Repos with only prereleases return 404 on /releases/latest: use the most recent release.
        const net::Response list = net::GetString("https://api.github.com/repos/" + o + "/" + r + "/releases?per_page=1", kGitHubApiHeaders);
        if (list.ok) {
            // port of UrlResolverService.cs:278-285 (ParseGitHubReleasesArrayJson)
            const auto doc = nlohmann::json::parse(list.body, nullptr, false);
            out = (doc.is_array() && !doc.empty()) ? ParseReleaseJson(doc[0]) : Assets{};
            return true;
        }
        error = "No releases found for GitHub repository '" + label + "'.";
        return false;
    }

    // Rate-limited (403/429): resolve the tag from the redirect of /releases/latest, then scrape expanded_assets.
    XBV_LOG_WARN("GitHub API returned %u, trying HTML redirect fallback", latest.status);
    const net::Response web = net::GetString("https://github.com/" + o + "/" + r + "/releases/latest", {}, {}, true);
    if (!web.finalUrl.empty())
        if (auto resolved = ParseGitHubReleaseUrl(web.finalUrl); resolved && !resolved->tag.empty())
            return FetchExpandedAssets(resolved->owner, resolved->repo, resolved->tag, out, error);
    error = "GitHub API returned HTTP " + std::to_string(latest.status) + " for '" + label + "'.";
    return false;
}

// port of UrlResolverService.cs:152-174 (ResolveGitHubReleaseAsync)
Resolved FromGitHub(const GitHubRef& ref, const std::set<std::string>& excludeUrls = {}) {
    const std::string label = ref.owner + "/" + ref.repo + "@" + (ref.tag.empty() ? "latest" : ref.tag);
    Assets assets;
    std::string error;
    if (!FetchReleaseAssets(ref, assets, error)) return Fail(error);
    if (assets.empty()) return Fail("GitHub release '" + label + "' has no downloadable assets.");
    Assets filtered;
    for (auto& a : assets)
        if (!excludeUrls.count(a.url)) filtered.push_back(std::move(a));
    if (filtered.empty()) return Fail("GitHub release '" + label + "' has no other downloadable assets.");
    auto best = core::SelectBestAsset(filtered);
    if (!best) {
        std::string names;
        for (size_t i = 0; i < filtered.size() && i < 5; ++i) names += (i ? ", " : "") + filtered[i].name;
        return Fail("No Xbox/UWP package (.msix, .appx, .msixbundle, .appxbundle, or .zip) found in GitHub release '" +
                    label + "' (found: " + names + ").");
    }
    Resolved r;
    r.ok = true;
    r.main = *best;
    for (auto& dep : core::SelectDependencies(filtered))
        if (dep.url != r.main.url) r.dependencies.push_back(std::move(dep));
    XBV_LOG_INFO("resolver: GitHub '%s' selected main='%s' (+%zu deps from %zu release assets)", label.c_str(),
                 r.main.name.c_str(), r.dependencies.size(), assets.size());
    return r;
}

// port of UrlResolverService.cs:401-449 (ResolveGoFileAsync)
Resolved FromGoFile(const SplitUrl& u) {
    std::string path = u.path;
    while (!path.empty() && path.front() == '/') path.erase(path.begin());
    while (!path.empty() && path.back() == '/') path.pop_back();
    std::string contentId;
    if (StartsWithNoCase(path, "d/")) contentId = path.substr(2);
    else if (StartsWithNoCase(path, "download/")) contentId = path.substr(9);
    if (contentId.empty()) return Fail("Could not extract GoFile content ID from URL");

    // Step 1: available server.
    const net::Response servers = net::GetString("https://api.gofile.io/servers");
    if (!servers.ok) return Fail("GoFile servers: " + servers.error);
    const auto sdoc = nlohmann::json::parse(servers.body, nullptr, false);
    if (!sdoc.is_object() || !sdoc.contains("data") || !sdoc["data"].is_object() || !sdoc["data"].contains("servers") ||
        !sdoc["data"]["servers"].is_array() || sdoc["data"]["servers"].empty())
        return Fail("No GoFile servers available");
    const auto& first = sdoc["data"]["servers"][0];
    if (!first.is_object() || !first.contains("name") || !first["name"].is_string()) return Fail("GoFile server has no name");
    const std::string server = first["name"].get<std::string>();

    // Step 2: content info.
    const net::Response content = net::GetString("https://" + server + ".gofile.io/contents/" + contentId);
    if (!content.ok) return Fail("GoFile contents: " + content.error);
    // ordered_json: the desktop takes the FIRST child in document order.
    const auto cdoc = nlohmann::ordered_json::parse(content.body, nullptr, false);

    // Step 3: files are nested under data.children (an object keyed by id).
    if (cdoc.is_object() && cdoc.contains("data") && cdoc["data"].is_object() && cdoc["data"].contains("children") &&
        cdoc["data"]["children"].is_object() && !cdoc["data"]["children"].empty()) {
        const auto& child = cdoc["data"]["children"].begin().value();
        const std::string name = child.is_object() && child.contains("name") && child["name"].is_string() ? child["name"].get<std::string>() : "";
        const std::string link = child.is_object() && child.contains("link") && child["link"].is_string() ? child["link"].get<std::string>() : "";
        if (!link.empty()) return FromUrl(link, name);
    }
    return Fail("Could not extract download link from GoFile response");
}

// port of UrlResolverService.cs:455-486 (ResolveGoogleDrive)
Resolved FromGoogleDrive(const SplitUrl& u) {
    static const std::regex fileIdRe(R"(/file/d/([^/]+))");
    std::string fileId;
    std::smatch m;
    if (std::regex_search(u.path, m, fileIdRe)) fileId = m[1].str();  // /file/d/{id}/...
    if (fileId.empty()) {                                              // ?id={id}
        size_t pos = 0;
        while (pos <= u.query.size()) {
            const size_t amp = u.query.find('&', pos);
            const std::string kv = u.query.substr(pos, amp == std::string::npos ? std::string::npos : amp - pos);
            if (kv.size() > 3 && kv.compare(0, 3, "id=") == 0) {
                fileId = Unescape(kv.substr(3));
                break;
            }
            if (amp == std::string::npos) break;
            pos = amp + 1;
        }
    }
    if (fileId.empty()) return Fail("Could not extract Google Drive file ID from URL");
    // The desktop returns no file name here. A text-only probe reads Content-Disposition without
    // buffering the file, so the download gets a real name.
    const std::string direct = "https://drive.google.com/uc?export=download&id=" + fileId;
    const net::Response probe = net::GetString(direct, {}, kBrowserUserAgent, true);
    return FromUrl(direct, probe.fileName.empty() ? "GoogleDrive_" + SafeFileName(fileId) + ".zip" : probe.fileName);
}

// port of UrlResolverService.cs:492-527 (ResolveOneDriveAsync)
Resolved FromOneDrive(const std::string& url) {
    const std::string downloadUrl = url + (url.find('?') != std::string::npos ? "&" : "?") + "download=1";
    const net::Response resp = net::GetString(downloadUrl, {}, "Mozilla/5.0", true);
    if (resp.status == 0) return Fail("OneDrive: " + resp.error);
    // The desktop reads the first Location header (no auto-redirect). Windows.Web.Http follows
    // redirects, so a different finalUrl serving a non-HTML body is the direct link.
    const bool html = resp.contentType.find("html") != std::string::npos;
    if (resp.ok && !html && !resp.finalUrl.empty() && resp.finalUrl != downloadUrl) return FromUrl(resp.finalUrl, resp.fileName);
    return FromUrl(downloadUrl, resp.fileName);
}

// port of UrlResolverService.cs:533-576 (ResolveGenericAsync)
Resolved FromGeneric(const std::string& url) {
    const net::Response resp = net::GetString(url, {}, kBrowserUserAgent, true);
    if (resp.status == 0) return Fail(resp.error);
    const std::string finalUrl = resp.finalUrl.empty() ? url : resp.finalUrl;
    if (resp.contentType.find("html") == std::string::npos) return FromUrl(finalUrl, resp.fileName);

    // HTML page: first href containing "download" (regex at UrlResolverService.cs:576).
    static const std::regex anchorRe(R"(href\s*=\s*["']([^"']*download[^"']*)["'])", std::regex::ECMAScript | std::regex::icase);
    std::smatch m;
    if (std::regex_search(resp.body, m, anchorRe)) {
        std::string href = m[1].str();
        if (!StartsWithNoCase(href, "http")) {  // new Uri(baseUri, href)
            const SplitUrl b = Split(finalUrl);
            const std::string origin = b.scheme + "://" + b.host;
            if (href.compare(0, 2, "//") == 0) href = b.scheme + ":" + href;
            else if (!href.empty() && href[0] == '/') href = origin + href;
            else href = origin + b.path.substr(0, b.path.rfind('/') + 1) + href;
        }
        return FromUrl(href, "");
    }
    return Fail("No download link found on " + Split(url).host);
}

}  // namespace

std::optional<std::string> GitHubReleaseUrlFromAsset(const std::string& url) {
    const SplitUrl u = Split(url);
    if (u.host != "github.com" && u.host != "www.github.com") return std::nullopt;
    std::vector<std::string> seg;
    size_t pos = 0;
    while (pos <= u.path.size()) {
        const size_t slash = u.path.find('/', pos);
        std::string part = u.path.substr(pos, slash == std::string::npos ? std::string::npos : slash - pos);
        if (!part.empty()) seg.push_back(Unescape(part));
        if (slash == std::string::npos) break;
        pos = slash + 1;
    }
    // /<owner>/<repo>/releases/download/<tag...>/<filename>
    if (seg.size() < 6 || !EqualsNoCase(seg[2], "releases") || !EqualsNoCase(seg[3], "download")) return std::nullopt;
    std::string tag;
    for (size_t i = 4; i + 1 < seg.size(); ++i) tag += (i > 4 ? "/" : "") + seg[i];
    if (tag.empty()) return std::nullopt;
    return "https://github.com/" + Escape(seg[0]) + "/" + Escape(seg[1]) + "/releases/tag/" + tag;
}

Resolved ResolveGitHubRelease(const std::string& releaseOrRepoUrl, const std::set<std::string>& excludeUrls) {
    try {
        if (auto gh = ParseGitHubReleaseUrl(releaseOrRepoUrl)) return FromGitHub(*gh, excludeUrls);
        return Fail("not a GitHub release URL");
    } catch (const std::exception& e) {
        return Fail(std::string("could not resolve GitHub release: ") + e.what());
    } catch (...) {
        return Fail("could not resolve GitHub release");
    }
}

std::string FileNameFromUrl(const std::string& url) {
    std::string path = url.substr(0, url.find_first_of("?#"));
    const size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

// port of UrlResolverService.cs:44-80 (ResolveAsync dispatch)
Resolved ResolveUrl(const std::string& rawUrl) {
    try {
        std::string url = rawUrl;
        while (!url.empty() && isspace(static_cast<unsigned char>(url.front()))) url.erase(url.begin());
        while (!url.empty() && isspace(static_cast<unsigned char>(url.back()))) url.pop_back();
        if (url.empty()) return Fail("URL is empty");
        if (url.find("://") == std::string::npos) url = "https://" + url;

        XBV_LOG_INFO("resolver: resolving URL '%s'", url.c_str());
        const std::string name = FileNameFromUrl(url);
        if (core::IsSupportedAssetExtension(name)) {  // direct link (incl. github.com/.../releases/download/...)
            Resolved r;
            r.ok = true;
            r.main = {Unescape(name), url, 0};
            XBV_LOG_INFO("resolver: direct supported asset '%s'", r.main.name.c_str());
            return r;
        }
        if (auto gh = ParseGitHubReleaseUrl(url)) {
            XBV_LOG_INFO("resolver: matched GitHub repo/release %s/%s (tag='%s')", gh->owner.c_str(), gh->repo.c_str(),
                         gh->tag.empty() ? "latest" : gh->tag.c_str());
            return FromGitHub(*gh);
        }

        const SplitUrl u = Split(url);
        if (u.host.find("gofile.io") != std::string::npos) {
            XBV_LOG_INFO("resolver: dispatching to GoFile resolver");
            return FromGoFile(u);
        }
        if (u.host.find("drive.google.com") != std::string::npos) {
            XBV_LOG_INFO("resolver: dispatching to Google Drive resolver");
            return FromGoogleDrive(u);
        }
        if (u.host.find("1drv.ms") != std::string::npos || u.host.find("onedrive.live.com") != std::string::npos ||
            u.host.find("sharepoint.com") != std::string::npos) {
            XBV_LOG_INFO("resolver: dispatching to OneDrive resolver");
            return FromOneDrive(url);
        }
        XBV_LOG_INFO("resolver: dispatching to generic HTTP/HTML resolver (host='%s')", u.host.c_str());
        return FromGeneric(url);
    } catch (const std::exception& e) {
        XBV_LOG_ERROR("resolver: exception for '%s': %s", rawUrl.c_str(), e.what());
        return Fail(std::string("could not resolve ") + rawUrl + ": " + e.what());
    } catch (...) {
        XBV_LOG_ERROR("resolver: unknown exception for '%s'", rawUrl.c_str());
        return Fail("could not resolve " + rawUrl);
    }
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
