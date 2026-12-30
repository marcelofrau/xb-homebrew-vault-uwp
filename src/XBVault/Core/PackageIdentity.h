// Identity read from a package's own manifest (AppxManifest.xml inside an
// .msix/.appx, or AppxMetadata/AppxBundleManifest.xml inside a bundle).
// Used to recognise self-updates and to label install-from-file packages.
#pragma once

#include "Core/Version.h"

#include <optional>
#include <string>
#include <string_view>

namespace xbv::core {

struct PackageIdentity {
    std::string name;       // Identity Name, e.g. "XBHomebrewVault.Uwp"
    std::string publisher;  // Identity Publisher, e.g. "CN=XBHomebrewVault Dev"
    Version version;
    std::string architecture;  // "x64", "neutral", ... (empty for bundles)
    std::string displayName;   // <DisplayName> when present
    bool bundle = false;
};

// Parses the first <Identity .../> element (and <DisplayName>) of a package or
// bundle manifest. Tolerant: attribute order and namespaces do not matter.
std::optional<PackageIdentity> ParseManifestIdentity(std::string_view xml, bool bundle);

}  // namespace xbv::core
