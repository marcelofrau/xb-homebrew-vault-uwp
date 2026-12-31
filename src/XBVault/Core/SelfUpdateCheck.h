// Pure C++ parser for GitHub /releases/latest JSON used by in-app self-update.
#pragma once

#include "Core/Version.h"

#include <optional>
#include <string>
#include <string_view>

namespace xbv::core {

struct SelfUpdateRelease {
    bool ok = false;
    bool updateAvailable = false;
    std::string tagName;
    std::string latestVersion;
    std::string releaseUrl;
    std::optional<Version> parsedVersion;
    std::string error;
};

// Parses a GitHub release JSON payload and determines whether `runningVersion`
// should prompt an update. Prefers a 4-part `_a.b.c.d_` version embedded in an
// attached asset name over the release tag (e.g. `v0.9.0-pre.1` or `v0.9.0`).
SelfUpdateRelease ParseSelfUpdateRelease(std::string_view jsonBody, const Version& runningVersion);

}  // namespace xbv::core
