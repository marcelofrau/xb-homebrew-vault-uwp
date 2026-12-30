#include "pch.h"
#include "Core/PackageIdentity.h"

#include <regex>

namespace xbv::core {

namespace {

std::string Attr(const std::string& element, const char* name) {
    const std::regex re(std::string("\\b") + name + "\\s*=\\s*\"([^\"]*)\"");
    std::smatch m;
    return std::regex_search(element, m, re) ? m[1].str() : std::string();
}

}  // namespace

std::optional<PackageIdentity> ParseManifestIdentity(std::string_view xml, bool bundle) {
    const std::string text(xml);
    // <Identity .../> possibly with a namespace prefix; first occurrence wins
    // (in bundles the first Identity is the bundle's own, before <Packages>).
    static const std::regex identityRe(R"(<(?:\w+:)?Identity\b[^>]*>)");
    std::smatch m;
    if (!std::regex_search(text, m, identityRe)) return std::nullopt;
    const std::string el = m[0].str();

    PackageIdentity id;
    id.bundle = bundle;
    id.name = Attr(el, "Name");
    id.publisher = Attr(el, "Publisher");
    id.architecture = Attr(el, "ProcessorArchitecture");
    if (auto v = Version::Parse(Attr(el, "Version"))) id.version = *v;
    if (id.name.empty()) return std::nullopt;

    static const std::regex displayRe(R"(<(?:\w+:)?DisplayName>([^<]*)</(?:\w+:)?DisplayName>)");
    if (std::regex_search(text, m, displayRe)) id.displayName = m[1].str();
    return id;
}

}  // namespace xbv::core
