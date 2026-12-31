#include "pch.h"
#include "Platform/RelayClient.h"
#include "Core/PackageDiagnostics.h"
#include "Platform/Log.h"
#include "Platform/Paths.h"

#include <fileapifromapp.h>
#include <winsock2.h>
#include <ws2tcpip.h>

#include <chrono>
#include <cstdio>
#include <thread>

namespace xbv::relay {

namespace {

struct WsaGuard {
    bool ok = false;
    WsaGuard() {
        WSADATA wsa{};
        ok = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
    }
    ~WsaGuard() {
        if (ok) WSACleanup();
    }
};

bool SendAll(SOCKET s, const char* data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        const int chunk = static_cast<int>((std::min)(len - sent, size_t{65536}));
        const int n = send(s, data + sent, chunk, 0);
        if (n <= 0) return false;
        sent += static_cast<size_t>(n);
    }
    return true;
}

SOCKET ConnectTcp(const std::string& host, uint16_t port, int timeoutMs, std::string& error) {
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    addrinfo* res = nullptr;
    const std::string portStr = std::to_string(port);
    if (getaddrinfo(host.c_str(), portStr.c_str(), &hints, &res) != 0 || !res) {
        error = "could not resolve relay host " + host;
        return INVALID_SOCKET;
    }

    SOCKET s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (s == INVALID_SOCKET) {
        freeaddrinfo(res);
        error = "socket creation failed";
        return INVALID_SOCKET;
    }

    // Non-blocking connect with explicit timeout so offline relays fail fast.
    u_long nonBlock = 1;
    ioctlsocket(s, FIONBIO, &nonBlock);
    int r = connect(s, res->ai_addr, static_cast<int>(res->ai_addrlen));
    freeaddrinfo(res);
    if (r == SOCKET_ERROR) {
        const int werr = WSAGetLastError();
        if (werr != WSAEWOULDBLOCK) {
            closesocket(s);
            error = "connect failed (" + std::to_string(werr) + ")";
            return INVALID_SOCKET;
        }
        fd_set wfds, efds;
        FD_ZERO(&wfds);
        FD_ZERO(&efds);
        FD_SET(s, &wfds);
        FD_SET(s, &efds);
        timeval tv{};
        tv.tv_sec = timeoutMs / 1000;
        tv.tv_usec = (timeoutMs % 1000) * 1000;
        const int sr = select(0, nullptr, &wfds, &efds, &tv);
        if (sr <= 0 || FD_ISSET(s, &efds)) {
            closesocket(s);
            error = "connection timed out";
            return INVALID_SOCKET;
        }
        int soErr = 0;
        int soLen = sizeof(soErr);
        if (getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&soErr), &soLen) != 0 || soErr != 0) {
            closesocket(s);
            error = "connect refused (" + std::to_string(soErr) + ")";
            return INVALID_SOCKET;
        }
    }

    nonBlock = 0;
    ioctlsocket(s, FIONBIO, &nonBlock);
    DWORD ioTimeout = static_cast<DWORD>(timeoutMs);
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&ioTimeout), sizeof(ioTimeout));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&ioTimeout), sizeof(ioTimeout));
    return s;
}

struct HttpResp {
    int status = 0;
    std::string body;
    std::string error;
};

HttpResp ReadHttpResponse(SOCKET s) {
    HttpResp out;
    std::string raw;
    raw.reserve(4096);
    char buf[8192];
    size_t hdrEnd = std::string::npos;
    size_t contentLen = std::string::npos;
    bool chunked = false;

    for (;;) {
        const int n = recv(s, buf, sizeof(buf), 0);
        if (n <= 0) break;
        raw.append(buf, static_cast<size_t>(n));
        if (hdrEnd == std::string::npos) {
            hdrEnd = raw.find("\r\n\r\n");
            if (hdrEnd != std::string::npos) {
                std::string hdr = raw.substr(0, hdrEnd);
                const size_t sp1 = hdr.find(' ');
                if (sp1 != std::string::npos) out.status = std::atoi(hdr.c_str() + sp1 + 1);
                std::string lower = hdr;
                for (char& c : lower) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
                if (const size_t cl = lower.find("content-length:"); cl != std::string::npos)
                    contentLen = static_cast<size_t>(std::strtoull(lower.c_str() + cl + 15, nullptr, 10));
                if (lower.find("transfer-encoding: chunked") != std::string::npos) chunked = true;
            }
        }
        if (hdrEnd != std::string::npos && contentLen != std::string::npos && raw.size() >= hdrEnd + 4 + contentLen)
            break;
    }

    if (hdrEnd == std::string::npos) {
        out.error = "empty or invalid HTTP response from relay";
        return out;
    }
    std::string body = raw.substr(hdrEnd + 4);
    if (contentLen != std::string::npos && body.size() > contentLen) body.resize(contentLen);
    if (chunked) {
        std::string decoded;
        size_t pos = 0;
        while (pos < body.size()) {
            const size_t crlf = body.find("\r\n", pos);
            if (crlf == std::string::npos) break;
            const size_t len = static_cast<size_t>(std::strtoull(body.substr(pos, crlf - pos).c_str(), nullptr, 16));
            pos = crlf + 2;
            if (len == 0 || pos + len > body.size()) break;
            decoded.append(body, pos, len);
            pos += len + 2;
        }
        body = std::move(decoded);
    }
    out.body = std::move(body);
    return out;
}

HttpResp SimpleRequest(const core::RelayInfo& info, const char* method, const std::string& pathAndQuery,
                       int timeoutMs = 10000) {
    HttpResp out;
    std::string host, base;
    uint16_t port = 0;
    if (!core::SplitHttpUrl(info.relayUrl, host, port, base)) {
        out.error = "invalid relay URL";
        return out;
    }
    WsaGuard wsa;
    if (!wsa.ok) {
        out.error = "WSAStartup failed";
        return out;
    }
    SOCKET s = ConnectTcp(host, port, timeoutMs, out.error);
    if (s == INVALID_SOCKET) return out;

    std::string req = std::string(method) + " " + base + pathAndQuery + " HTTP/1.1\r\n" + "Host: " + host + ":" +
                      std::to_string(port) + "\r\n" + "X-Relay-Token: " + info.token + "\r\n" +
                      "Content-Length: 0\r\nConnection: close\r\n\r\n";
    if (!SendAll(s, req.data(), req.size())) {
        closesocket(s);
        out.error = "failed to send request to relay";
        return out;
    }
    out = ReadHttpResponse(s);
    closesocket(s);
    return out;
}

std::string FileNameOf(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return paths::ToUtf8(slash == std::wstring::npos ? path : path.substr(slash + 1));
}

}  // namespace

bool DiscoverOnce(uint16_t xboxPort, std::string_view appVersion, core::RelayInfo& out, int timeoutMs) {
    WsaGuard wsa;
    if (!wsa.ok) return false;

    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return false;

    BOOL bcast = TRUE;
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&bcast), sizeof(bcast));

    sockaddr_in dest{};
    dest.sin_family = AF_INET;
    dest.sin_port = htons(core::kRelayDiscoveryUdpPort);
    dest.sin_addr.s_addr = INADDR_BROADCAST;

    const std::string payload = core::BuildDiscoverPacket(xboxPort, appVersion);
    if (sendto(s, payload.data(), static_cast<int>(payload.size()), 0, reinterpret_cast<const sockaddr*>(&dest),
               sizeof(dest)) == SOCKET_ERROR) {
        closesocket(s);
        return false;
    }

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    for (;;) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) break;
        const auto remMs = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(s, &rfds);
        timeval tv{};
        tv.tv_sec = static_cast<long>(remMs / 1000);
        tv.tv_usec = static_cast<long>((remMs % 1000) * 1000);
        if (select(0, &rfds, nullptr, nullptr, &tv) <= 0) break;

        char buf[2048];
        sockaddr_in from{};
        int fromLen = sizeof(from);
        const int n = recvfrom(s, buf, sizeof(buf) - 1, 0, reinterpret_cast<sockaddr*>(&from), &fromLen);
        if (n <= 0) continue;
        buf[n] = '\0';
        core::RelayInfo candidate;
        if (core::ParseRelayOfferJson(std::string_view(buf, static_cast<size_t>(n)), candidate)) {
            candidate.source = "udp";
            out = std::move(candidate);
            XBV_LOG_INFO("relay: UDP discovery found '%s' (%s) at %s", out.DisplayLabel().c_str(),
                         out.platform.c_str(), out.relayUrl.c_str());
            closesocket(s);
            return true;
        }
    }
    closesocket(s);
    return false;
}

bool Ping(const core::RelayInfo& info, core::RelayInfo& updated, std::string& error) {
    const HttpResp r = SimpleRequest(info, "GET", "/relay/ping", 4000);
    if (!r.error.empty()) {
        error = r.error;
        return false;
    }
    if (r.status == 401) {
        error = "relay token rejected (reconnect Companion)";
        return false;
    }
    if (r.status != 200) {
        error = "relay returned HTTP " + std::to_string(r.status);
        return false;
    }
    updated = info;
    if (!core::ParsePingResponseJson(r.body, updated)) {
        error = "companion is not connected to Xbox Device Portal";
        return false;
    }
    return true;
}

std::vector<core::InstalledPackage> ListInstalled(const core::RelayInfo& info, std::string& error) {
    const HttpResp r = SimpleRequest(info, "GET", "/relay/wdp/api/app/packagemanager/packages", 10000);
    if (!r.error.empty()) {
        error = r.error;
        return {};
    }
    if (r.status != 200) {
        error = "relay packages HTTP " + std::to_string(r.status);
        return {};
    }
    return core::ParseWdpPackagesJson(r.body);
}

pkg::Result InstallPackage(const core::RelayInfo& info, const std::wstring& mainPath,
                           const std::vector<std::wstring>& depPaths,
                           const std::function<void(double)>& progress01,
                           const std::function<bool()>& isCancelled) {
    pkg::Result res;
    std::string host, base;
    uint16_t port = 0;
    if (!core::SplitHttpUrl(info.relayUrl, host, port, base)) {
        res.error = "invalid relay URL";
        return res;
    }

    struct FilePart {
        std::wstring path;
        std::string name;
        uint64_t size = 0;
        std::string header;
    };
    const std::string boundary = "----XBVaultRelayBoundary9f3c7e2a";
    std::vector<FilePart> parts;
    auto addPart = [&](const std::wstring& p) -> bool {
        const uint64_t sz = paths::FileSize(p);
        if (sz == 0) return false;
        FilePart fp;
        fp.path = p;
        fp.name = FileNameOf(p);
        fp.size = sz;
        fp.header = "--" + boundary + "\r\nContent-Disposition: form-data; name=\"" + fp.name + "\"; filename=\"" +
                    fp.name + "\"\r\nContent-Type: application/octet-stream\r\n\r\n";
        parts.push_back(std::move(fp));
        return true;
    };
    if (!addPart(mainPath)) {
        res.error = "package file is missing or empty";
        return res;
    }
    for (const auto& d : depPaths) addPart(d);

    const std::string closing = "--" + boundary + "--\r\n";
    uint64_t totalBodyBytes = closing.size();
    uint64_t totalFileBytes = 0;
    for (const auto& fp : parts) {
        totalBodyBytes += fp.header.size() + fp.size + 2;  // + "\r\n"
        totalFileBytes += fp.size;
    }

    WsaGuard wsa;
    if (!wsa.ok) {
        res.error = "WSAStartup failed";
        return res;
    }

    std::string connErr;
    // Allow generous socket timeout for large package uploads (up to 10 min per write/read).
    SOCKET s = ConnectTcp(host, port, 15000, connErr);
    if (s == INVALID_SOCKET) {
        res.error = "relay unreachable: " + connErr;
        return res;
    }
    DWORD rwTimeout = 600000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&rwTimeout), sizeof(rwTimeout));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&rwTimeout), sizeof(rwTimeout));

    const std::string targetPath = base + "/relay/wdp/api/app/packagemanager/package?package=" +
                                   core::UrlEncode(parts.front().name);
    const std::string reqHdr = "POST " + targetPath + " HTTP/1.1\r\n" + "Host: " + host + ":" + std::to_string(port) +
                               "\r\n" + "X-Relay-Token: " + info.token + "\r\n" +
                               "Content-Type: multipart/form-data; boundary=" + boundary + "\r\n" +
                               "Content-Length: " + std::to_string(totalBodyBytes) + "\r\n" +
                               "Connection: close\r\n\r\n";

    XBV_LOG_INFO("relay: uploading %s (+%zu deps, %.2f MB) via %s", parts.front().name.c_str(),
                 parts.size() - 1, static_cast<double>(totalFileBytes) / (1024.0 * 1024.0), info.relayUrl.c_str());

    if (!SendAll(s, reqHdr.data(), reqHdr.size())) {
        closesocket(s);
        res.error = "failed sending upload headers to relay";
        return res;
    }

    std::vector<char> chunkBuf(256 * 1024);
    uint64_t uploadedBytes = 0;
    for (const auto& fp : parts) {
        if (!SendAll(s, fp.header.data(), fp.header.size())) {
            closesocket(s);
            res.error = "relay connection lost during upload";
            return res;
        }
        HANDLE h = CreateFile2FromAppW(fp.path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                       OPEN_EXISTING, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            closesocket(s);
            res.error = "cannot open staged package " + fp.name;
            return res;
        }
        bool ioOk = true;
        for (;;) {
            if (isCancelled && isCancelled()) {
                CloseHandle(h);
                closesocket(s);
                res.error = "Cancelled";
                return res;
            }
            DWORD got = 0;
            if (!ReadFile(h, chunkBuf.data(), static_cast<DWORD>(chunkBuf.size()), &got, nullptr)) {
                ioOk = false;
                break;
            }
            if (got == 0) break;
            if (!SendAll(s, chunkBuf.data(), got)) {
                ioOk = false;
                break;
            }
            uploadedBytes += got;
            if (progress01 && totalFileBytes > 0) {
                progress01(0.55 * (static_cast<double>(uploadedBytes) / static_cast<double>(totalFileBytes)));
            }
        }
        CloseHandle(h);
        if (!ioOk || !SendAll(s, "\r\n", 2)) {
            closesocket(s);
            res.error = "failed streaming " + fp.name + " to relay";
            return res;
        }
    }
    if (!SendAll(s, closing.data(), closing.size())) {
        closesocket(s);
        res.error = "failed finishing upload to relay";
        return res;
    }

    const HttpResp upResp = ReadHttpResponse(s);
    closesocket(s);
    if (!upResp.error.empty()) {
        res.error = upResp.error;
        return res;
    }
    if (upResp.status < 200 || upResp.status >= 300) {
        res.error = "Device Portal upload failed (HTTP " + std::to_string(upResp.status) + ")";
        if (!upResp.body.empty() && upResp.body.size() < 240) res.error += ": " + upResp.body;
        XBV_LOG_ERROR("relay: upload failed HTTP %d body='%s'", upResp.status, upResp.body.c_str());
        return res;
    }

    // Poll Device Portal /api/app/packagemanager/state until installation finishes.
    XBV_LOG_INFO("relay: upload accepted (HTTP %d); polling Device Portal install state...", upResp.status);
    double fakePct = 0.58;
    if (progress01) progress01(fakePct);

    const auto pollDeadline = std::chrono::steady_clock::now() + std::chrono::minutes(10);
    while (std::chrono::steady_clock::now() < pollDeadline) {
        if (isCancelled && isCancelled()) {
            res.error = "Cancelled";
            return res;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(900));
        const HttpResp stResp = SimpleRequest(info, "GET", "/relay/wdp/api/app/packagemanager/state", 8000);
        if (!stResp.error.empty()) {
            XBV_LOG_WARN("relay: state poll transient error: %s", stResp.error.c_str());
            continue;
        }
        const core::WdpInstallState st = core::ParseWdpInstallState(stResp.status, stResp.body);
        if (st.pending) {
            fakePct = (std::min)(0.95, fakePct + 0.04);
            if (progress01) progress01(fakePct);
            continue;
        }
        res.ok = st.ok;
        res.hr = st.code;
        res.error = st.reason;
        if (progress01 && st.ok) progress01(1.0);
        XBV_LOG_INFO("relay: Device Portal install finished ok=%d code=0x%08X reason='%s'", res.ok ? 1 : 0,
                     static_cast<unsigned>(res.hr), res.error.c_str());
        return res;
    }

    res.error = "timed out waiting for Xbox Device Portal install";
    return res;
}

pkg::Result UninstallPackage(const core::RelayInfo& info, const std::string& fullName) {
    pkg::Result res;
    XBV_LOG_INFO("relay: uninstalling '%s' via %s", fullName.c_str(), info.relayUrl.c_str());
    const HttpResp r = SimpleRequest(
        info, "DELETE", "/relay/wdp/api/app/packagemanager/package?package=" + core::UrlEncode(fullName), 30000);
    if (!r.error.empty()) {
        res.error = "relay error: " + r.error;
        return res;
    }
    res.ok = (r.status >= 200 && r.status < 300);
    if (!res.ok) {
        res.error = "Device Portal uninstall failed (HTTP " + std::to_string(r.status) + ")";
        if (!r.body.empty() && r.body.size() < 240) res.error += ": " + r.body;
    }
    XBV_LOG_INFO("relay: uninstall '%s' -> HTTP %d ok=%d", fullName.c_str(), r.status, res.ok ? 1 : 0);
    return res;
}

pkg::Result LaunchApp(const core::RelayInfo& info, const std::string& aumid, const std::string& fullName) {
    pkg::Result res;
    const std::string q = "/relay/wdp/api/taskmanager/app?appid=" + core::UrlEncode(core::Base64Encode(aumid)) +
                          "&package=" + core::UrlEncode(core::Base64Encode(fullName));
    const HttpResp r = SimpleRequest(info, "POST", q, 10000);
    if (!r.error.empty()) {
        res.error = r.error;
        return res;
    }
    res.ok = (r.status >= 200 && r.status < 300);
    if (!res.ok) res.error = "Device Portal launch HTTP " + std::to_string(r.status);
    return res;
}

}  // namespace xbv::relay
