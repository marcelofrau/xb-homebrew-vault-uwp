#include "pch.h"
#include "Core/Overrides.h"

#include "nlohmann/json.hpp"

#include <algorithm>

namespace xbv::core {

namespace {

std::string Lower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
    return out;
}

std::string Trim(std::string_view s) {
    size_t b = 0, e = s.size();
    while (b < e && isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return std::string(s.substr(b, e - b));
}

std::string Str(const nlohmann::json& o, const char* key) {
    auto it = o.find(key);
    return (it != o.end() && it->is_string()) ? Trim(it->get<std::string>()) : std::string();
}

std::string VersionKey(std::string_view catalogId, std::string_view catalogVersion) {
    return Lower(catalogId) + '\n' + std::string(catalogVersion);
}

// port of PackageOverrideService.cs:212-237 (RegisterAliasKey): a key claimed by two
// different catalog ids becomes ambiguous and is rejected for good.
void RegisterAlias(std::unordered_map<std::string, IdentityAlias>& map, std::unordered_set<std::string>& ambiguous,
                   const std::string& key, const IdentityAlias& alias) {
    const std::string k = Lower(key);
    if (ambiguous.count(k)) return;
    auto it = map.find(k);
    if (it != map.end() && Lower(it->second.catalogId) != Lower(alias.catalogId)) {
        map.erase(it);
        ambiguous.insert(k);
        return;
    }
    map[k] = alias;
}

const std::string* Find(const std::unordered_map<std::string, std::string>& m, std::string_view key) {
    auto it = m.find(Lower(key));
    return it == m.end() ? nullptr : &it->second;
}

}  // namespace

const std::string* Overrides::CatalogIdForFamilyName(std::string_view pfn) const { return Find(byFamilyName, pfn); }
const std::string* Overrides::CatalogIdForName(std::string_view name) const { return Find(byName, name); }
const std::string* Overrides::ImageUrlForFamilyName(std::string_view pfn) const { return Find(imageByFamilyName, pfn); }
const std::string* Overrides::ImageUrlForName(std::string_view name) const { return Find(imageByName, name); }

const std::string* Overrides::PackageVersionFor(std::string_view catalogId, std::string_view catalogVersion) const {
    auto it = versions.find(VersionKey(catalogId, catalogVersion));
    return it == versions.end() ? nullptr : &it->second;
}

// port of PackageOverrideService.cs:250-280 (TryGetIdentityAlias)
const IdentityAlias* Overrides::FindAlias(std::string_view familyName, std::string_view packageName) const {
    const std::string pfn = Lower(Trim(familyName));
    if (!pfn.empty()) {
        if (ambiguousFamilyNames.count(pfn)) return nullptr;
        if (auto it = aliasByFamilyName.find(pfn); it != aliasByFamilyName.end()) return &it->second;
    }
    const std::string name = Lower(Trim(packageName));
    if (!name.empty()) {
        if (ambiguousNames.count(name)) return nullptr;
        if (auto it = aliasByName.find(name); it != aliasByName.end()) return &it->second;
    }
    return nullptr;
}

// port of PackageOverrideService.cs:118-205 (ParseAndMerge)
bool ParseOverrides(std::string_view json, Overrides& out, std::string& error) {
    nlohmann::json doc = nlohmann::json::parse(json.begin(), json.end(), nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) {
        error = "invalid overrides JSON";
        return false;
    }
    auto array = [&](const char* key) -> const nlohmann::json* {
        auto it = doc.find(key);
        return (it != doc.end() && it->is_array()) ? &*it : nullptr;
    };

    if (auto* a = array("packageFamilyNameOverrides")) {
        for (const auto& e : *a) {
            if (!e.is_object()) continue;
            const std::string key = Str(e, "packageFamilyName");
            if (key.empty()) continue;
            if (const std::string id = Str(e, "catalogId"); !id.empty()) out.byFamilyName[Lower(key)] = id;
            if (const std::string img = Str(e, "imageUrl"); !img.empty()) out.imageByFamilyName[Lower(key)] = img;
        }
    }
    if (auto* a = array("packageNameOverrides")) {
        for (const auto& e : *a) {
            if (!e.is_object()) continue;
            const std::string key = Str(e, "packageName");
            if (key.empty()) continue;
            if (const std::string id = Str(e, "catalogId"); !id.empty()) out.byName[Lower(key)] = id;
            if (const std::string img = Str(e, "imageUrl"); !img.empty()) out.imageByName[Lower(key)] = img;
        }
    }
    if (auto* a = array("versionOverrides")) {
        for (const auto& e : *a) {
            if (!e.is_object()) continue;
            const std::string id = Str(e, "catalogId"), cv = Str(e, "catalogVersion"), pv = Str(e, "packageVersion");
            if (id.empty() || cv.empty() || pv.empty()) continue;
            out.versions[VersionKey(id, cv)] = pv;
        }
    }
    if (auto* a = array("packageIdentityAliases")) {
        for (const auto& e : *a) {
            if (!e.is_object()) continue;
            IdentityAlias al;
            al.catalogId = Str(e, "catalogId");
            al.packageFamilyName = Str(e, "packageFamilyName");
            al.packageName = Str(e, "packageName");
            if (auto it = e.find("current"); it != e.end() && it->is_boolean()) al.current = it->get<bool>();
            if (al.catalogId.empty() || (al.packageFamilyName.empty() && al.packageName.empty())) continue;
            if (!al.packageFamilyName.empty())
                RegisterAlias(out.aliasByFamilyName, out.ambiguousFamilyNames, al.packageFamilyName, al);
            if (!al.packageName.empty()) RegisterAlias(out.aliasByName, out.ambiguousNames, al.packageName, al);
        }
    }
    return true;
}

}  // namespace xbv::core
