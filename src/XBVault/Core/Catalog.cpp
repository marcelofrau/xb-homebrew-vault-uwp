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

bool CatalogItem::IsPcOnly() const {
    std::string value = compatibility;
    for (char& ch : value) ch = static_cast<char>(tolower(static_cast<unsigned char>(ch)));
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return false;
    const auto last = value.find_last_not_of(" \t\r\n");
    value = value.substr(first, last - first + 1);
    return value == "desktop" || value == "windows os";
}

std::string CatalogItem::AuthorSummary() const {
    // Prefer Xbox porters & developers first, deduplicated case-insensitively.
    static constexpr const char* kRoleOrder[] = {"porters", "developers", "maintainers", "mod_authors", "prebuilt_by"};
    std::vector<std::string> names;
    std::vector<std::string> seenLower;
    auto add = [&](const std::string& raw) {
        if (raw.empty() || names.size() >= 3) return;
        std::string low = raw;
        for (char& ch : low) ch = static_cast<char>(tolower(static_cast<unsigned char>(ch)));
        if (std::find(seenLower.begin(), seenLower.end(), low) != seenLower.end()) return;
        seenLower.push_back(std::move(low));
        names.push_back(raw);
    };
    for (const char* role : kRoleOrder)
        for (const auto& c : contributors)
            if (c.role == role) add(c.name);
    for (const auto& c : contributors) add(c.name);

    if (!names.empty()) {
        std::string out;
        for (size_t i = 0; i < names.size(); ++i) {
            if (i > 0) out += ", ";
            out += names[i];
        }
        return out;
    }
    const std::string repo = GitHubRepo();
    const size_t slash = repo.find('/');
    if (slash != std::string::npos && slash > 0) return repo.substr(0, slash);
    return {};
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
    if (auto v = root.find("schemaVersion"); v != root.end()) {
        if (v->is_number_unsigned()) {
            const auto number = v->get<uint64_t>();
            if (number <= static_cast<uint64_t>(std::numeric_limits<int>::max()))
                cat.schemaVersion = static_cast<int>(number);
        } else if (v->is_number_integer()) {
            const auto number = v->get<int64_t>();
            if (number >= std::numeric_limits<int>::min() && number <= std::numeric_limits<int>::max())
                cat.schemaVersion = static_cast<int>(number);
        }
    }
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
