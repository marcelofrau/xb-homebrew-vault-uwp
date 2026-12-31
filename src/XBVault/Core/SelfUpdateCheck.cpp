#include "pch.h"
#include "Core/SelfUpdateCheck.h"

#include <nlohmann/json.hpp>

#include <regex>

namespace xbv::core {

SelfUpdateRelease ParseSelfUpdateRelease(std::string_view jsonBody, const Version& runningVersion) {
    SelfUpdateRelease out;
    const auto doc = nlohmann::json::parse(jsonBody.begin(), jsonBody.end(), nullptr, /*allow_exceptions=*/false);
    if (doc.is_discarded() || !doc.is_object()) {
        out.error = "unexpected GitHub response";
        return out;
    }

    out.ok = true;
    out.tagName = doc.value("tag_name", std::string{});
    out.releaseUrl = doc.value("html_url", std::string{});

    auto latest = Version::Parse(out.tagName);
    // CI names the asset XBHomebrewVault-UWP_<a.b.c.d>_x64.zip; its 4-part version is
    // more precise than a 3-part or pre-release tag, so prefer the highest version found.
    if (doc.contains("assets") && doc["assets"].is_array()) {
        static const std::regex verRe(R"(_(\d+\.\d+\.\d+\.\d+)_)");
        for (const auto& asset : doc["assets"]) {
            if (!asset.is_object()) continue;
            const std::string name = asset.value("name", std::string{});
            std::smatch m;
            if (std::regex_search(name, m, verRe)) {
                if (auto v = Version::Parse(m[1].str()); v && (!latest || *latest < *v)) latest = v;
            }
        }
    }

    out.parsedVersion = latest;
    out.latestVersion = latest ? latest->ToString() : out.tagName;
    out.updateAvailable = latest.has_value() && runningVersion < *latest;
    return out;
}

}  // namespace xbv::core
