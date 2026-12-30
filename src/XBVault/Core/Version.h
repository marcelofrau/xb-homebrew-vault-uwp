// Four-part package versions ("1.2.3.4").
//
// Mirrors xb-homebrew-vault XBVault/Helpers/VersionComparison.cs:15-31: missing
// parts count as 0; strings that do not parse ("latest", dates) never produce
// an update prompt.
#pragma once

#include <compare>
#include <optional>
#include <string>
#include <string_view>

namespace xbv::core {

struct Version {
    unsigned major = 0, minor = 0, build = 0, revision = 0;

    static std::optional<Version> Parse(std::string_view text);
    std::string ToString() const;

    friend bool operator==(const Version&, const Version&) = default;
    friend auto operator<=>(const Version&, const Version&) = default;
};

}  // namespace xbv::core
