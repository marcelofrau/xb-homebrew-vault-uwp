#include "pch.h"
#include "Core/Catalog.h"

#include "nlohmann/json.hpp"

using nlohmann::json;

namespace xbv::core {

namespace {

std::string Str(const json& j, const char* key) {
    auto it = j.find(key);
    if (it == j.end() || !it->is_string()) return {};
    return it->get<std::string>();
}

bool Bool(const json& j, const char* key) {
    auto it = j.find(key);
    return it != j.end() && it->is_boolean() && it->get<bool>();
}

std::vector<std::string> StrList(const json& j, const char* key) {
    std::vector<std::string> out;
    auto it = j.find(key);
    if (it == j.end() || !it->is_array()) return out;
    for (const auto& v : *it)
        if (v.is_string()) out.push_back(v.get<std::string>());
    return out;
}

}  // namespace

std::string GitHubRepoFromUrl(std::string_view url) {
    constexpr std::string_view host = "github.com/";
    const size_t at = url.find(host);
    if (at == std::string_view::npos) return {};
    std::string_view rest = url.substr(at + host.size());
    const size_t slash1 = rest.find('/');
    if (slash1 == std::string_view::npos || slash1 == 0) return {};
    const size_t slash2 = rest.find_first_of("/?#", slash1 + 1);
    std::string_view repo = rest.substr(0, slash2);
    if (repo.size() <= slash1 + 1) return {};
    return std::string(repo);
}

std::string CatalogItem::GitHubRepo() const {
    std::string repo = GitHubRepoFromUrl(sourceCodeUrl);
    if (repo.empty()) repo = GitHubRepoFromUrl(releaseNotesUrl);
    if (repo.empty()) repo = GitHubRepoFromUrl(downloadUrl);
    return repo;
}

std::vector<std::string> Catalog::Categories() const {
    std::vector<std::string> out;
    for (const auto& item : items)
        if (!item.category.empty() && std::find(out.begin(), out.end(), item.category) == out.end())
            out.push_back(item.category);
    return out;
}

bool ParseCatalog(std::string_view text, Catalog& out, std::string& error) {
    json root = json::parse(text.begin(), text.end(), nullptr, /*allow_exceptions=*/false);
    if (root.is_discarded() || !root.is_object()) {
        error = "catalog is not a JSON object";
        return false;
    }

    Catalog cat;
    cat.schemaVersion = root.value("schemaVersion", 0);
    cat.generatedAt = Str(root, "generatedAt");
    cat.site = Str(root, "site");
    // Like the desktop app (CatalogApiService.cs:148-150) a schema mismatch is a
    // warning, not a failure: the caller logs it and keeps going.

    auto items = root.find("items");
    if (items == root.end() || !items->is_array()) {
        error = "catalog has no items[]";
        return false;
    }

    for (const auto& j : *items) {
        if (!j.is_object()) continue;
        CatalogItem it;
        it.id = Str(j, "id");
        it.appId = Str(j, "appId");
        it.title = Str(j, "title");
        it.description = Str(j, "description");
        it.category = Str(j, "category");
        it.categorySlug = Str(j, "categorySlug");
        it.version = Str(j, "version");
        it.releaseTag = Str(j, "releaseTag");
        it.releaseDate = Str(j, "releaseDate");
        it.firstReleaseDate = Str(j, "firstReleaseDate");
        it.compatibility = Str(j, "compatibility");
        it.isExperimental = Bool(j, "isExperimental");
        it.isGzdoomMod = Bool(j, "isGzdoomMod");
        it.imageUrl = Str(j, "imageUrl");
        it.imageAlt = Str(j, "imageAlt");
        it.pageUrl = Str(j, "pageUrl");
        it.previewUrl = Str(j, "previewUrl");
        it.downloadUrl = Str(j, "downloadUrl");
        it.sourceCodeUrl = Str(j, "sourceCodeUrl");
        it.setupGuideUrl = Str(j, "setupGuideUrl");
        it.tutorialUrl = Str(j, "tutorialUrl");
        it.releaseNotesUrl = Str(j, "releaseNotesUrl");
        it.requirements = StrList(j, "requirements");
        it.features = StrList(j, "features");

        if (auto c = j.find("contributors"); c != j.end() && c->is_object()) {
            for (auto role = c->begin(); role != c->end(); ++role) {
                if (!role->is_array()) continue;
                for (const auto& p : *role) {
                    if (!p.is_object()) continue;
                    Contributor person;
                    person.role = role.key();
                    person.name = Str(p, "name");
                    person.github = Str(p, "github");
                    if (auto d = p.find("donations"); d != p.end() && d->is_array())
                        for (const auto& don : *d)
                            if (don.is_object()) person.donations.push_back({Str(don, "type"), Str(don, "url")});
                    it.contributors.push_back(std::move(person));
                }
            }
        }

        if (auto d = j.find("downloads"); d != j.end() && d->is_array())
            for (const auto& dl : *d)
                if (dl.is_object()) it.downloads.push_back({Str(dl, "label"), Str(dl, "url"), Str(dl, "assetId")});

        if (!it.id.empty() && !it.title.empty()) cat.items.push_back(std::move(it));
    }

    out = std::move(cat);
    return true;
}

}  // namespace xbv::core
