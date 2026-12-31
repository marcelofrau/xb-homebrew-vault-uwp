#include "pch.h"
#include "Core/RelayProtocol.h"

#include "nlohmann/json.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace xbv::core {

namespace {

using json = nlohmann::json;

std::string Trim(std::string_view s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return std::string(s.substr(a, b - a));
}

std::string StrField(const json& obj, const char* key) {
    if (!obj.is_object() || !obj.contains(key) || !obj[key].is_string()) return {};
    return obj[key].get<std::string>();
}

uint16_t U16Field(const json& obj, const char* key) {
    if (!obj.is_object() || !obj.contains(key) || !obj[key].is_number()) return 0;
    const int64_t v = obj[key].get<int64_t>();
    return v >= 0 && v <= 65535 ? static_cast<uint16_t>(v) : uint16_t{0};
}

}  // namespace

std::string RelayInfo::DisplayLabel() const {
    if (!hostName.empty()) return hostName;
    std::string host, base;
    uint16_t port = 0;
    if (SplitHttpUrl(relayUrl, host, port, base) && !host.empty()) return host;
    return relayUrl;
}

std::string NormalizeRelayUrl(std::string_view raw) {
    std::string s = Trim(raw);
    if (s.empty()) return {};
    if (s.find("://") == std::string::npos) s = "http://" + s;
    while (!s.empty() && s.back() == '/') s.pop_back();
    return s;
}

std::string BuildDiscoverPacket(uint16_t xboxPort, std::string_view appVersion) {
    json j = {
        {"type", "xbv-discover"},
        {"xboxPort", xboxPort},
        {"version", std::string(appVersion)},
    };
    return j.dump();
}

bool ParseRelayOfferJson(std::string_view jsonStr, RelayInfo& out) {
    const auto doc = json::parse(jsonStr.begin(), jsonStr.end(), nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) return false;
    if (doc.contains("type") && doc["type"].is_string()) {
        const std::string t = doc["type"].get<std::string>();
        if (t != "xbv-relay-offer" && t != "xbv-relay-register") return false;
    }
    const std::string url = NormalizeRelayUrl(StrField(doc, "relayUrl"));
    const std::string token = StrField(doc, "token");
    std::string host, base;
    uint16_t port = 0;
    if (url.empty() || token.empty() || !SplitHttpUrl(url, host, port, base)) return false;

    out.connected = true;
    out.relayUrl = url;
    out.token = token;
    out.hostName = StrField(doc, "hostName");
    out.platform = StrField(doc, "platform");
    out.version = StrField(doc, "version");
    out.xboxIp = StrField(doc, "xboxIp");
    return true;
}

bool ParsePingResponseJson(std::string_view jsonStr, RelayInfo& ioInfo) {
    const auto doc = json::parse(jsonStr.begin(), jsonStr.end(), nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) return false;
    if (!doc.contains("ok") || !doc["ok"].is_boolean() || !doc["ok"].get<bool>()) return false;
    if (doc.contains("xboxConnected") && doc["xboxConnected"].is_boolean() && !doc["xboxConnected"].get<bool>())
        return false;
    const std::string h = StrField(doc, "hostName");
    if (!h.empty()) ioInfo.hostName = h;
    const std::string pl = StrField(doc, "platform");
    if (!pl.empty()) ioInfo.platform = pl;
    const std::string v = StrField(doc, "version");
    if (!v.empty()) ioInfo.version = v;
    const std::string xip = StrField(doc, "xboxIp");
    if (!xip.empty()) ioInfo.xboxIp = xip;
    ioInfo.connected = true;
    return true;
}

WdpInstallState ParseWdpInstallState(int httpStatus, std::string_view body) {
    WdpInstallState st;
    if (httpStatus == 204) {
        st.pending = true;
        return st;
    }
    const auto doc = json::parse(body.begin(), body.end(), nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) {
        if (httpStatus >= 200 && httpStatus < 300) {
            st.pending = true;
            return st;
        }
        st.done = true;
        st.ok = false;
        st.reason = "HTTP " + std::to_string(httpStatus);
        return st;
    }
    if (doc.contains("Code") && doc["Code"].is_number_integer()) {
        st.code = static_cast<int32_t>(doc["Code"].get<int64_t>());
    }
    if (doc.contains("Success") && doc["Success"].is_boolean()) {
        st.done = true;
        st.ok = doc["Success"].get<bool>();
        const std::string reason = StrField(doc, "Reason");
        const std::string codeText = Trim(StrField(doc, "CodeText"));
        if (!reason.empty() && !codeText.empty() && reason != codeText) st.reason = reason + " — " + codeText;
        else st.reason = !reason.empty() ? reason : codeText;
        return st;
    }
    // Missing "Success" with 200 means still registering.
    st.pending = (httpStatus >= 200 && httpStatus < 300);
    st.done = !st.pending;
    if (st.done) st.reason = "HTTP " + std::to_string(httpStatus);
    return st;
}

std::vector<InstalledPackage> ParseWdpPackagesJson(std::string_view body) {
    std::vector<InstalledPackage> out;
    const auto doc = json::parse(body.begin(), body.end(), nullptr, false);
    if (doc.is_discarded() || !doc.is_object() || !doc.contains("InstalledPackages") ||
        !doc["InstalledPackages"].is_array())
        return out;

    for (const auto& p : doc["InstalledPackages"]) {
        if (!p.is_object()) continue;
        InstalledPackage ip;
        ip.fullName = StrField(p, "PackageFullName");
        if (ip.fullName.empty()) continue;

        // Device Portal's "PackageFamilyName" omits the publisher suffix; extract full family
        // name from PackageRelativeId ("<familyName>!<appId>") or PackageFullName.
        const std::string relId = StrField(p, "PackageRelativeId");
        const size_t bang = relId.find('!');
        if (bang != std::string::npos && bang > 0) {
            ip.familyName = relId.substr(0, bang);
        } else {
            const size_t u1 = ip.fullName.find('_');
            const size_t uu = ip.fullName.rfind("__");
            if (u1 != std::string::npos && uu != std::string::npos && uu > u1)
                ip.familyName = ip.fullName.substr(0, u1) + "_" + ip.fullName.substr(uu + 2);
            else
                ip.familyName = StrField(p, "PackageFamilyName");
        }
        const size_t firstUnder = ip.fullName.find('_');
        ip.name = firstUnder != std::string::npos ? ip.fullName.substr(0, firstUnder) : StrField(p, "PackageFamilyName");
        ip.publisher = StrField(p, "Publisher");
        ip.displayName = StrField(p, "PackageDisplayName");
        if (ip.displayName.empty()) ip.displayName = StrField(p, "Name");

        if (p.contains("Version") && p["Version"].is_object()) {
            const auto& v = p["Version"];
            ip.version = {U16Field(v, "Major"), U16Field(v, "Minor"), U16Field(v, "Build"), U16Field(v, "Revision")};
        }

        // PackageOrigin: 5 = DeveloperUnsigned/Sideloaded, 3 = Store, 2 = System, 1 = Inbox.
        const int origin = (p.contains("PackageOrigin") && p["PackageOrigin"].is_number_integer())
                               ? p["PackageOrigin"].get<int>()
                               : 0;
        const bool canUninstall =
            p.contains("CanUninstall") && p["CanUninstall"].is_boolean() && p["CanUninstall"].get<bool>();
        if (origin == 5 && canUninstall) ip.signature = SignatureKind::Developer;
        else if (origin == 3) ip.signature = SignatureKind::Store;
        else if (origin == 1 || origin == 2) ip.signature = SignatureKind::System;
        else ip.signature = canUninstall ? SignatureKind::Developer : SignatureKind::System;

        out.push_back(std::move(ip));
    }
    return out;
}

bool SplitHttpUrl(std::string_view url, std::string& host, uint16_t& port, std::string& basePath) {
    host.clear();
    basePath.clear();
    port = 80;
    std::string_view rest = url;
    if (rest.rfind("http://", 0) == 0) {
        rest.remove_prefix(7);
        port = 80;
    } else if (rest.rfind("https://", 0) == 0) {
        rest.remove_prefix(8);
        port = 443;
    } else {
        return false;
    }
    const size_t slash = rest.find('/');
    const std::string_view hostPort = slash == std::string_view::npos ? rest : rest.substr(0, slash);
    basePath = slash == std::string_view::npos ? std::string{} : std::string(rest.substr(slash));
    while (!basePath.empty() && basePath.back() == '/') basePath.pop_back();

    if (hostPort.empty()) return false;
    const size_t colon = hostPort.rfind(':');
    if (colon != std::string_view::npos && hostPort.find(']') == std::string_view::npos) {
        host = std::string(hostPort.substr(0, colon));
        const std::string_view pStr = hostPort.substr(colon + 1);
        if (pStr.empty()) return false;
        unsigned long pVal = 0;
        for (char c : pStr) {
            if (!std::isdigit(static_cast<unsigned char>(c))) return false;
            pVal = pVal * 10 + static_cast<unsigned long>(c - '0');
            if (pVal > 65535) return false;
        }
        if (pVal == 0) return false;
        port = static_cast<uint16_t>(pVal);
    } else {
        host = std::string(hostPort);
    }
    return !host.empty();
}

std::string UrlEncode(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 16);
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            char hex[4];
            snprintf(hex, sizeof(hex), "%%%02X", static_cast<unsigned>(c));
            out.append(hex);
        }
    }
    return out;
}

std::string Base64Encode(std::string_view s) {
    static constexpr char kTab[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((s.size() + 2) / 3) * 4);
    size_t i = 0;
    while (i + 3 <= s.size()) {
        const uint32_t n = (static_cast<uint32_t>(static_cast<unsigned char>(s[i])) << 16) |
                           (static_cast<uint32_t>(static_cast<unsigned char>(s[i + 1])) << 8) |
                           static_cast<uint32_t>(static_cast<unsigned char>(s[i + 2]));
        out.push_back(kTab[(n >> 18) & 63]);
        out.push_back(kTab[(n >> 12) & 63]);
        out.push_back(kTab[(n >> 6) & 63]);
        out.push_back(kTab[n & 63]);
        i += 3;
    }
    if (i < s.size()) {
        uint32_t n = static_cast<uint32_t>(static_cast<unsigned char>(s[i])) << 16;
        if (i + 1 < s.size()) n |= static_cast<uint32_t>(static_cast<unsigned char>(s[i + 1])) << 8;
        out.push_back(kTab[(n >> 18) & 63]);
        out.push_back(kTab[(n >> 12) & 63]);
        out.push_back(i + 1 < s.size() ? kTab[(n >> 6) & 63] : '=');
        out.push_back('=');
    }
    return out;
}

}  // namespace xbv::core
