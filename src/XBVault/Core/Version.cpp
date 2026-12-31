#include "pch.h"
#include "Core/Version.h"

#include <charconv>

namespace xbv::core {

std::optional<Version> Version::Parse(std::string_view text) {
    // Tolerate a leading "v" ("v1.2.0") as GitHub tags often carry one.
    if (!text.empty() && (text.front() == 'v' || text.front() == 'V')) text.remove_prefix(1);
    if (text.empty()) return std::nullopt;

    unsigned parts[4]{};
    int count = 0;
    size_t pos = 0;
    while (pos <= text.size() && count < 4) {
        const size_t dot = text.find('.', pos);
        const std::string_view piece = text.substr(pos, dot == std::string_view::npos ? std::string_view::npos : dot - pos);
        if (piece.empty()) return std::nullopt;
        unsigned value = 0;
        const auto [end, ec] = std::from_chars(piece.data(), piece.data() + piece.size(), value);
        if (ec != std::errc{} || end != piece.data() + piece.size()) return std::nullopt;
        parts[count++] = value;
        if (dot == std::string_view::npos) break;
        if (count == 4) return std::nullopt;
        pos = dot + 1;
    }
    if (count == 0) return std::nullopt;
    return Version{parts[0], parts[1], parts[2], parts[3]};
}

std::string Version::ToString() const {
    char buf[64];
    snprintf(buf, sizeof(buf), "%u.%u.%u.%u", major, minor, build, revision);
    return buf;
}

}  // namespace xbv::core
