#include "pch.h"
#include "Platform/RestProbe.h"
#include "Platform/Log.h"
#include "Platform/PackageService.h"
#include "Platform/Paths.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Management.Deployment.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.System.Profile.h>

#include "nlohmann/json.hpp"

#include <cctype>
#include <cstdio>
#include <cstring>

using json = nlohmann::json;
using Microsoft::WRL::ComPtr;

namespace xbv::probe {

namespace {

const char* StatusText(int code) {
    switch (code) {
        case 200: return "OK";
        case 400: return "Bad Request";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 503: return "Service Unavailable";
        default: return "Internal Server Error";
    }
}

std::string UrlDecode(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '+') {
            out.push_back(' ');
        } else if (s[i] == '%' && i + 2 < s.size() && std::isxdigit(static_cast<unsigned char>(s[i + 1])) &&
                   std::isxdigit(static_cast<unsigned char>(s[i + 2]))) {
            char hex[3] = {s[i + 1], s[i + 2], 0};
            out.push_back(static_cast<char>(strtol(hex, nullptr, 16)));
            i += 2;
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

std::string QueryParam(std::string_view query, std::string_view key) {
    size_t pos = 0;
    while (pos < query.size()) {
        size_t amp = query.find('&', pos);
        if (amp == std::string_view::npos) amp = query.size();
        const std::string_view pair = query.substr(pos, amp - pos);
        const size_t eq = pair.find('=');
        if (eq != std::string_view::npos && pair.substr(0, eq) == key) {
            return UrlDecode(pair.substr(eq + 1));
        }
        pos = amp + 1;
    }
    return {};
}

// Reads a parameter from query string first, then optional JSON body.
std::string Param(const std::string& query, const json& bodyJson, const char* key) {
    std::string v = QueryParam(query, key);
    if (!v.empty()) return v;
    if (bodyJson.is_object() && bodyJson.contains(key)) {
        const auto& f = bodyJson[key];
        if (f.is_string()) return f.get<std::string>();
        if (f.is_number_integer()) return std::to_string(f.get<int64_t>());
        if (f.is_boolean()) return f.get<bool>() ? "1" : "0";
    }
    return {};
}

json ParseBodyJson(const std::string& body) {
    if (body.empty()) return json::object();
    try {
        auto j = json::parse(body);
        return j.is_object() ? j : json::object();
    } catch (...) {
        return json::object();
    }
}

std::string ToLower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool ContainsNoCase(std::string_view hay, std::string_view needle) {
    if (needle.empty()) return true;
    const std::string h = ToLower(std::string(hay));
    const std::string n = ToLower(std::string(needle));
    return h.find(n) != std::string::npos;
}

const char* CatalogStatusName(svc::CatalogStatus s) {
    switch (s) {
        case svc::CatalogStatus::Loading: return "loading";
        case svc::CatalogStatus::Ready: return "ready";
        case svc::CatalogStatus::Offline: return "offline";
        case svc::CatalogStatus::Error: return "error";
    }
    return "unknown";
}

const char* JobStageName(svc::JobStage s) {
    switch (s) {
        case svc::JobStage::Queued: return "queued";
        case svc::JobStage::Resolving: return "resolving";
        case svc::JobStage::Downloading: return "downloading";
        case svc::JobStage::Extracting: return "extracting";
        case svc::JobStage::Installing: return "installing";
        case svc::JobStage::Done: return "done";
        case svc::JobStage::Failed: return "failed";
        case svc::JobStage::Cancelled: return "cancelled";
    }
    return "unknown";
}

const char* SelfStateName(svc::SelfUpdate::State s) {
    switch (s) {
        case svc::SelfUpdate::State::Unknown: return "unknown";
        case svc::SelfUpdate::State::Checking: return "checking";
        case svc::SelfUpdate::State::UpToDate: return "up_to_date";
        case svc::SelfUpdate::State::Available: return "available";
        case svc::SelfUpdate::State::Installing: return "installing";
        case svc::SelfUpdate::State::ReadyToRestart: return "ready_to_restart";
        case svc::SelfUpdate::State::Failed: return "failed";
    }
    return "unknown";
}

const char* InstallStateName(core::InstallState s) {
    switch (s) {
        case core::InstallState::NotInstalled: return "not_installed";
        case core::InstallState::Installed: return "installed";
        case core::InstallState::UpdateAvailable: return "update_available";
    }
    return "unknown";
}

const char* SignatureName(core::SignatureKind k) {
    switch (k) {
        case core::SignatureKind::None: return "none";
        case core::SignatureKind::Developer: return "developer";
        case core::SignatureKind::Enterprise: return "enterprise";
        case core::SignatureKind::Store: return "store";
        case core::SignatureKind::System: return "system";
        case core::SignatureKind::Unknown: return "unknown";
    }
    return "unknown";
}

std::optional<input::Action> ParseActionToken(std::string tok) {
    tok = ToLower(std::move(tok));
    if (tok == "up") return input::Action::Up;
    if (tok == "down") return input::Action::Down;
    if (tok == "left") return input::Action::Left;
    if (tok == "right") return input::Action::Right;
    if (tok == "a" || tok == "accept") return input::Action::Accept;
    if (tok == "b" || tok == "back") return input::Action::Back;
    if (tok == "x" || tok == "secondary") return input::Action::Secondary;
    if (tok == "y" || tok == "search") return input::Action::Search;
    if (tok == "lb" || tok == "prev_blade") return input::Action::PrevBlade;
    if (tok == "rb" || tok == "next_blade") return input::Action::NextBlade;
    if (tok == "lt" || tok == "prev_tab") return input::Action::PrevTab;
    if (tok == "rt" || tok == "next_tab") return input::Action::NextTab;
    if (tok == "menu" || tok == "start") return input::Action::Menu;
    if (tok == "view" || tok == "select") return input::Action::View;
    return std::nullopt;
}

int ParseBladeName(std::string name) {
    name = ToLower(std::move(name));
    if (name == "browse" || name == "0") return 0;
    if (name == "installed" || name == "1") return 1;
    if (name == "downloads" || name == "2") return 2;
    if (name == "settings" || name == "3") return 3;
    if (name == "about" || name == "4") return 4;
    return -1;
}

// Encodes opaque 32bpp BGRA pixels into a PNG byte buffer using WIC (worker thread).
bool EncodeBgraToPng(const std::vector<uint8_t>& bgra, UINT w, UINT h, std::string& outPng) {
    if (bgra.size() < static_cast<size_t>(w) * h * 4 || w == 0 || h == 0) return false;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IStream> memStream;
    ComPtr<IWICBitmapEncoder> enc;
    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) ||
        FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &memStream)) ||
        FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) ||
        FAILED(enc->Initialize(memStream.Get(), WICBitmapEncoderNoCache)) ||
        FAILED(enc->CreateNewFrame(&frame, nullptr)) || FAILED(frame->Initialize(nullptr)) ||
        FAILED(frame->SetSize(w, h)))
        return false;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(frame->SetPixelFormat(&fmt))) return false;
    if (FAILED(frame->WritePixels(h, w * 4, static_cast<UINT>(bgra.size()), const_cast<BYTE*>(bgra.data()))))
        return false;
    if (FAILED(frame->Commit()) || FAILED(enc->Commit())) return false;

    STATSTG st{};
    if (FAILED(memStream->Stat(&st, STATFLAG_NONAME)) || st.cbSize.QuadPart == 0) return false;
    const size_t sz = static_cast<size_t>(st.cbSize.QuadPart);
    LARGE_INTEGER zero{};
    memStream->Seek(zero, STREAM_SEEK_SET, nullptr);
    outPng.resize(sz);
    ULONG read = 0;
    return SUCCEEDED(memStream->Read(outPng.data(), static_cast<ULONG>(sz), &read)) && read == sz;
}

// Tests whether the Xbox OS WIC runtime has a working WebP decoder (M1 open risk).
bool ProbeWicWebpDecode(std::string& outDetail) {
    // Minimal valid 1x1 lossless WebP (26 bytes).
    static constexpr uint8_t kWebp1x1[] = {
        'R', 'I', 'F', 'F', 0x1A, 0x00, 0x00, 0x00, 'W', 'E', 'B', 'P', 'V', 'P', '8', 'L',
        0x0D, 0x00, 0x00, 0x00, 0x2F, 0x00, 0x00, 0x00, 0x00, 0x88, 0x88, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
    };
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> dec;
    ComPtr<IWICBitmapFrameDecode> frame;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
    if (FAILED(hr)) {
        outDetail = "WIC factory failed";
        return false;
    }
    hr = wic->CreateStream(&stream);
    if (SUCCEEDED(hr))
        hr = stream->InitializeFromMemory(const_cast<BYTE*>(kWebp1x1), static_cast<DWORD>(sizeof(kWebp1x1)));
    if (SUCCEEDED(hr)) hr = wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &dec);
    if (SUCCEEDED(hr)) hr = dec->GetFrame(0, &frame);
    if (FAILED(hr)) {
        char buf[64];
        snprintf(buf, sizeof(buf), "0x%08X", static_cast<unsigned>(hr));
        outDetail = buf;
        return false;
    }
    UINT w = 0, h = 0;
    frame->GetSize(&w, &h);
    outDetail = "ok (" + std::to_string(w) + "x" + std::to_string(h) + ")";
    return true;
}

bool SendAll(SOCKET s, const char* data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        const int chunk = static_cast<int>((std::min)(len - sent, static_cast<size_t>(65536)));
        const int n = send(s, data + sent, chunk, 0);
        if (n <= 0) return false;
        sent += static_cast<size_t>(n);
    }
    return true;
}

std::string DeviceFamily() {
    try {
        return paths::ToUtf8(winrt::Windows::System::Profile::AnalyticsInfo::VersionInfo().DeviceFamily());
    } catch (...) {
        return "unknown";
    }
}

void QueryAppMemory(double& usedMb, double& limitMb) {
    usedMb = 0.0;
    limitMb = 0.0;
    try {
        using winrt::Windows::System::MemoryManager;
        usedMb = static_cast<double>(MemoryManager::AppMemoryUsage()) / (1024.0 * 1024.0);
        limitMb = static_cast<double>(MemoryManager::AppMemoryUsageLimit()) / (1024.0 * 1024.0);
    } catch (...) {
    }
}

// Finds a catalog item by exact id, exact title, or unique substring match.
const core::CatalogItem* FindCatalogItem(const core::Catalog& cat, const std::string& q, std::string& err) {
    if (q.empty()) {
        err = "missing 'id' parameter";
        return nullptr;
    }
    for (const auto& it : cat.items)
        if (_stricmp(it.id.c_str(), q.c_str()) == 0 || _stricmp(it.title.c_str(), q.c_str()) == 0) return &it;
    const core::CatalogItem* match = nullptr;
    int hits = 0;
    for (const auto& it : cat.items) {
        if (ContainsNoCase(it.id, q) || ContainsNoCase(it.title, q)) {
            match = &it;
            ++hits;
        }
    }
    if (hits == 1) return match;
    err = hits == 0 ? ("catalog item not found: " + q) : ("ambiguous catalog query: " + q);
    return nullptr;
}

// Finds an installed homebrew package by fullName, familyName, catalog id, name, or displayName.
const core::InstalledPackage* FindInstalledPkg(const svc::StoreSnapshot& snap, const std::string& q, std::string& err) {
    if (q.empty()) {
        err = "missing package identifier";
        return nullptr;
    }
    for (size_t i = 0; i < snap.installed.size(); ++i) {
        const auto& p = snap.installed[i];
        if (_stricmp(p.fullName.c_str(), q.c_str()) == 0 || _stricmp(p.familyName.c_str(), q.c_str()) == 0 ||
            _stricmp(p.name.c_str(), q.c_str()) == 0 || _stricmp(p.displayName.c_str(), q.c_str()) == 0)
            return &p;
        const int ci = i < snap.installedToItem.size() ? snap.installedToItem[i] : -1;
        if (ci >= 0 && static_cast<size_t>(ci) < snap.catalog.items.size()) {
            const auto& it = snap.catalog.items[static_cast<size_t>(ci)];
            if (_stricmp(it.id.c_str(), q.c_str()) == 0 || _stricmp(it.title.c_str(), q.c_str()) == 0) return &p;
        }
    }
    const core::InstalledPackage* match = nullptr;
    int hits = 0;
    for (const auto& p : snap.installed) {
        if (ContainsNoCase(p.displayName, q) || ContainsNoCase(p.name, q) || ContainsNoCase(p.familyName, q)) {
            match = &p;
            ++hits;
        }
    }
    if (hits == 1) return match;
    err = hits == 0 ? ("installed package not found: " + q) : ("ambiguous installed package query: " + q);
    return nullptr;
}

}  // namespace

RestProbe::RestProbe() = default;
RestProbe::~RestProbe() { Stop(); }

bool RestProbe::Start(const Config& cfg) {
    if (m_thread.joinable()) return true;
    m_cfg = cfg;
    m_stop.store(false, std::memory_order_release);
    m_startTime = std::chrono::steady_clock::now();
    m_thread = std::thread([this] { ServerMain(); });
    return true;
}

void RestProbe::Stop() {
    m_stop.store(true, std::memory_order_release);
    const SOCKET s = static_cast<SOCKET>(m_listenSock);
    if (s != INVALID_SOCKET) {
        closesocket(s);
        m_listenSock = static_cast<uintptr_t>(INVALID_SOCKET);
    }
    if (m_thread.joinable()) m_thread.join();
    m_boundPort.store(0, std::memory_order_relaxed);
}

void RestProbe::PumpBeforeFrame(ui::Shell& shell, input::Actions& actions, double nowSec, bool gamepadConnected) {
    m_gamepadConnected.store(gamepadConnected, std::memory_order_relaxed);
    const uint64_t f = m_frameCount.fetch_add(1, std::memory_order_relaxed) + 1;
    if (m_lastFpsTime <= 0.0) {
        m_lastFpsTime = nowSec;
        m_lastFpsFrame = f;
    } else if (nowSec - m_lastFpsTime >= 0.5) {
        const float fps = static_cast<float>(f - m_lastFpsFrame) / static_cast<float>(nowSec - m_lastFpsTime);
        m_fps.store(fps, std::memory_order_relaxed);
        m_lastFpsTime = nowSec;
        m_lastFpsFrame = f;
    }

    std::lock_guard lock(m_uiMutex);
    if (m_pendingNav) {
        shell.RemoteNavigate(m_pendingNav->blade, m_pendingNav->tab, m_pendingNav->detailsId,
                             m_pendingNav->openKeyboard, m_pendingNav->openUsb);
        m_pendingNav.reset();
    }
    if (!m_inputQueue.empty() && nowSec >= m_nextInputAt) {
        const InputStep step = m_inputQueue.front();
        m_inputQueue.pop_front();
        actions.pressed[static_cast<int>(step.action)] = true;
        m_nextInputAt = nowSec + step.delaySec;
    }
}

void RestProbe::PumpAfterRender(gfx::D3D11Context& gfx, const ui::Shell& shell) {
    {
        std::lock_guard lock(m_uiMutex);
        m_uiState = shell.GetUiState();
    }
    if (!m_shotPending.load(std::memory_order_acquire)) return;
    std::shared_ptr<ScreenshotReq> req;
    {
        std::lock_guard lock(m_shotMutex);
        req = std::move(m_shotReq);
        m_shotPending.store(false, std::memory_order_release);
    }
    if (!req) return;
    std::vector<uint8_t> bgra;
    UINT w = 0, h = 0;
    if (gfx.CaptureBackBufferBgra(bgra, w, h)) {
        req->width = w;
        req->height = h;
        req->promise.set_value(std::move(bgra));
    } else {
        req->promise.set_value({});
    }
}

void RestProbe::ServerMain() {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);

    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        XBV_LOG_ERROR("RestProbe: WSAStartup failed");
        winrt::uninit_apartment();
        return;
    }

    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ls == INVALID_SOCKET) {
        XBV_LOG_ERROR("RestProbe: socket() failed (%d)", WSAGetLastError());
        WSACleanup();
        winrt::uninit_apartment();
        return;
    }
    const int yes = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes), sizeof(yes));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(m_cfg.port);
    if (bind(ls, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR || listen(ls, 8) == SOCKET_ERROR) {
        XBV_LOG_ERROR("RestProbe: bind/listen on port %u failed (%d)", m_cfg.port, WSAGetLastError());
        closesocket(ls);
        WSACleanup();
        winrt::uninit_apartment();
        return;
    }

    m_listenSock = static_cast<uintptr_t>(ls);
    m_boundPort.store(m_cfg.port, std::memory_order_relaxed);
    XBV_LOG_INFO("RestProbe listening on port %u", m_cfg.port);

    while (!m_stop.load(std::memory_order_acquire)) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(ls, &rfds);
        timeval tv{};
        tv.tv_usec = 150000;  // 150 ms
        const int r = select(0, &rfds, nullptr, nullptr, &tv);
        if (r <= 0) continue;
        SOCKET cs = accept(ls, nullptr, nullptr);
        if (cs == INVALID_SOCKET) continue;
        DWORD timeoutMs = 4000;
        setsockopt(cs, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));
        setsockopt(cs, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));
        HandleClient(static_cast<uintptr_t>(cs));
        closesocket(cs);
    }

    if (m_listenSock != static_cast<uintptr_t>(INVALID_SOCKET)) {
        closesocket(static_cast<SOCKET>(m_listenSock));
        m_listenSock = static_cast<uintptr_t>(INVALID_SOCKET);
    }
    WSACleanup();
    winrt::uninit_apartment();
}

void RestProbe::HandleClient(uintptr_t sockVal) {
    SOCKET cs = static_cast<SOCKET>(sockVal);
    std::string req;
    req.reserve(4096);
    char buf[4096];
    size_t headerEnd = std::string::npos;
    size_t contentLen = 0;

    while (req.size() < 256 * 1024) {
        const int n = recv(cs, buf, sizeof(buf), 0);
        if (n <= 0) break;
        req.append(buf, static_cast<size_t>(n));
        if (headerEnd == std::string::npos) {
            headerEnd = req.find("\r\n\r\n");
            if (headerEnd != std::string::npos) {
                const std::string headersLower = ToLower(req.substr(0, headerEnd));
                const size_t cl = headersLower.find("content-length:");
                if (cl != std::string::npos) contentLen = static_cast<size_t>(std::strtoull(headersLower.c_str() + cl + 15, nullptr, 10));
            }
        }
        if (headerEnd != std::string::npos && req.size() >= headerEnd + 4 + contentLen) break;
    }
    if (headerEnd == std::string::npos) return;

    const size_t lineEnd = req.find("\r\n");
    const std::string reqLine = req.substr(0, lineEnd);
    const size_t sp1 = reqLine.find(' ');
    const size_t sp2 = sp1 == std::string::npos ? std::string::npos : reqLine.find(' ', sp1 + 1);
    if (sp1 == std::string::npos || sp2 == std::string::npos) return;

    const std::string method = reqLine.substr(0, sp1);
    const std::string target = reqLine.substr(sp1 + 1, sp2 - sp1 - 1);
    const size_t qm = target.find('?');
    const std::string path = qm == std::string::npos ? target : target.substr(0, qm);
    const std::string query = qm == std::string::npos ? std::string() : target.substr(qm + 1);
    const std::string body = req.substr(headerEnd + 4, (std::min)(contentLen, req.size() - (headerEnd + 4)));

    HttpReply reply;
    if (method == "OPTIONS") {
        reply = {200, "text/plain", ""};
    } else {
        try {
            reply = Dispatch(method, path, query, body);
        } catch (const std::exception& e) {
            reply = {500, "application/json", json({{"error", e.what()}}).dump()};
        } catch (...) {
            reply = {500, "application/json", R"({"error":"unhandled exception"})"};
        }
    }

    char hdr[512];
    const int n = snprintf(
        hdr, sizeof(hdr),
        "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\n"
        "Access-Control-Allow-Origin: *\r\nAccess-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
        "Access-Control-Allow-Headers: Content-Type\r\nConnection: close\r\n\r\n",
        reply.code, StatusText(reply.code), reply.contentType.c_str(), reply.body.size());
    if (n > 0) SendAll(cs, hdr, static_cast<size_t>(n));
    if (!reply.body.empty()) SendAll(cs, reply.body.data(), reply.body.size());
}

RestProbe::HttpReply RestProbe::Dispatch(const std::string& method, const std::string& path,
                                         const std::string& query, const std::string& body) {
    if (method == "GET") {
        if (path == "/" || path == "/api" || path == "/api/health") return HandleHealth();
        if (path == "/api/state") return HandleState();
        if (path == "/api/catalog") return HandleCatalog(query);
        if (path == "/api/installed") return HandleInstalled();
        if (path == "/api/jobs") return HandleJobs();
        if (path == "/api/usb") return HandleUsb();
        if (path == "/api/textures") return HandleTextures();
        if (path == "/api/logs") return HandleLogs(query);
        if (path == "/api/screenshot") return HandleScreenshot();
        if (path == "/api/relay") return HandleRelayStatus();
        return {404, "application/json", json({{"error", "unknown endpoint"}, {"path", path}}).dump()};
    }
    if (method == "POST") {
        XBV_LOG_INFO("probe: POST %s%s%s", path.c_str(), query.empty() ? "" : "?", query.c_str());
        if (path == "/api/input") return HandleInput(query, body);
        if (path == "/api/navigate") return HandleNavigate(query, body);
        if (path == "/api/install" || path == "/api/update") return HandleInstall(query, body);
        if (path == "/api/install-url") return HandleInstallUrl(query, body);
        if (path == "/api/install-file") return HandleInstallFile(query, body);
        if (path == "/api/update-all") {
            if (m_cfg.store) m_cfg.store->UpdateAll();
            return {200, "application/json", json({{"ok", true}, {"action", "update_all"}}).dump()};
        }
        if (path == "/api/uninstall") return HandleUninstall(query, body);
        if (path == "/api/launch") return HandleLaunch(query, body);
        if (path == "/api/open-uri") return HandleOpenUri(query, body);
        if (path == "/api/cancel") return HandleCancel(query, body);
        if (path == "/api/clear-finished") {
            if (m_cfg.store) m_cfg.store->ClearFinished();
            return {200, "application/json", json({{"ok", true}, {"action", "clear_finished"}}).dump()};
        }
        if (path == "/api/refresh") return HandleRefresh(query, body);
        if (path == "/api/scan-usb") {
            if (m_cfg.store) m_cfg.store->ScanLocalPackages();
            return {200, "application/json", json({{"ok", true}, {"action", "scan_usb"}}).dump()};
        }
        if (path == "/api/clear-cache") {
            if (m_cfg.store) m_cfg.store->ClearStagingCache();
            return {200, "application/json", json({{"ok", true}, {"action", "clear_cache"}}).dump()};
        }
        if (path == "/api/self-update") return HandleSelfUpdate(query, body);
        if (path == "/api/probe/capabilities") return HandleCapabilitiesProbe();
        if (path == "/api/probe/deploy-matrix") return HandleDeployMatrixProbe(query, body);
        if (path == "/api/relay/register") return HandleRelayRegister(body);
        if (path == "/api/relay/unregister") return HandleRelayUnregister(body);
        return {404, "application/json", json({{"error", "unknown endpoint"}, {"path", path}}).dump()};
    }
    return {405, "application/json", R"({"error":"method not allowed"})"};
}

RestProbe::HttpReply RestProbe::HandleHealth() {
    const auto uptimeMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - m_startTime).count();
    double memUsed = 0.0, memLimit = 0.0;
    QueryAppMemory(memUsed, memLimit);
    gfx::TextureCache::CacheStats texStats;
    if (m_cfg.textures) texStats = m_cfg.textures->Stats(10);

    json j = {
        {"status", "ok"},
        {"app", "XB Homebrew Vault (UWP)"},
        {"version", m_cfg.appVersion},
        {"config", m_cfg.buildConfig},
        {"port", Port()},
        {"uptimeMs", uptimeMs},
        {"deviceFamily", DeviceFamily()},
        {"frames", m_frameCount.load(std::memory_order_relaxed)},
        {"fps", m_fps.load(std::memory_order_relaxed)},
        {"gamepadConnected", m_gamepadConnected.load(std::memory_order_relaxed)},
        {"memory", {{"usedMb", memUsed}, {"limitMb", memLimit}}},
        {"storage",
         {{"summary", paths::StorageSummary()},
          {"usingExternal", paths::HasExternalStorage()},
          {"externalRoot", paths::ToUtf8(paths::ExternalRoot())},
          {"installDir", paths::ToUtf8(paths::ExternalInstallDir())},
          {"configPath", paths::ToUtf8(paths::ActiveConfigPath())},
          {"logsDir", paths::ToUtf8(log::CurrentLogDir())},
          {"logFile", paths::ToUtf8(log::CurrentLogFile())}}},
        {"relay", [&] {
             if (!m_cfg.store) return json({{"connected", false}});
             const auto r = m_cfg.store->Snapshot()->relay;
             return json({{"connected", r.connected},
                          {"relayUrl", r.relayUrl},
                          {"hostName", r.hostName},
                          {"platform", r.platform},
                          {"version", r.version},
                          {"source", r.source}});
         }()},
        {"gfx",
         {
             {"adapter", m_cfg.gfx ? m_cfg.gfx->AdapterName() : ""},
             {"width", m_cfg.gfx ? m_cfg.gfx->Width() : 0},
             {"height", m_cfg.gfx ? m_cfg.gfx->Height() : 0},
             {"featureLevel", m_cfg.gfx ? static_cast<unsigned>(m_cfg.gfx->FeatureLevel()) : 0},
         }},
        {"textures",
         {
             {"total", texStats.total},
             {"ready", texStats.ready},
             {"failed", texStats.failed},
             {"queued", texStats.queued},
         }},
        {"endpoints",
         {"GET /api/health", "GET /api/state", "GET /api/catalog", "GET /api/installed", "GET /api/jobs",
          "GET /api/usb", "GET /api/textures", "GET /api/logs", "GET /api/screenshot", "POST /api/input",
          "POST /api/navigate", "POST /api/install", "POST /api/install-url", "POST /api/install-file",
          "POST /api/update", "POST /api/update-all", "POST /api/uninstall", "POST /api/launch",
          "POST /api/open-uri", "POST /api/cancel", "POST /api/clear-finished", "POST /api/refresh",
          "POST /api/scan-usb", "POST /api/clear-cache", "POST /api/self-update", "POST /api/probe/capabilities"}},
    };
    return {200, "application/json", j.dump(2)};
}

RestProbe::HttpReply RestProbe::HandleState() {
    ui::Shell::UiState ui;
    {
        std::lock_guard lock(m_uiMutex);
        ui = m_uiState;
    }
    const auto snap = m_cfg.store ? m_cfg.store->Snapshot() : std::make_shared<svc::StoreSnapshot>();
    size_t activeJobs = 0;
    for (const auto& j : snap->jobs)
        if (!svc::IsFinished(j.stage)) ++activeJobs;

    json out = {
        {"ui",
         {
             {"blade", ui.blade},
             {"bladeName", ui.bladeName},
             {"browseTab", ui.browseTab},
             {"homeRow", ui.homeRow},
             {"homeCol", ui.homeCol},
             {"browseIndex", ui.browseIndex},
             {"installedIndex", ui.installedIndex},
             {"downloadsIndex", ui.downloadsIndex},
             {"settingsIndex", ui.settingsIndex},
             {"detailsOpen", ui.detailsItem >= 0},
             {"detailsItemId", ui.detailsItemId},
             {"keyboardOpen", ui.keyboardOpen},
             {"keyboardText", ui.keyboardText},
             {"usbOpen", ui.usbOpen},
             {"usbIndex", ui.usbIndex},
             {"armedUninstall", ui.armedUninstall},
         }},
        {"store",
         {
             {"catalogStatus", CatalogStatusName(snap->catalogStatus)},
             {"catalogFromCache", snap->catalogFromCache},
             {"catalogMessage", snap->catalogMessage},
             {"catalogCount", snap->catalog.items.size()},
             {"installedCount", snap->installed.size()},
             {"updatableCount", snap->UpdatableItems().size()},
             {"jobsTotal", snap->jobs.size()},
             {"jobsActive", activeJobs},
             {"scanningLocal", snap->scanningLocal},
             {"scannedLocal", snap->scannedLocal},
             {"localPackagesCount", snap->localPackages.size()},
             {"stagingFreeMb", static_cast<double>(snap->stagingFreeBytes) / (1024.0 * 1024.0)},
             {"toast", snap->toast},
             {"toastSerial", snap->toastSerial},
             {"selfUpdate",
              {
                  {"state", SelfStateName(snap->self.state)},
                  {"current", snap->self.current},
                  {"latest", snap->self.latest},
                  {"message", snap->self.message},
              }},
         }},
    };
    return {200, "application/json", out.dump(2)};
}

RestProbe::HttpReply RestProbe::HandleCatalog(const std::string& query) {
    const auto snap = m_cfg.store ? m_cfg.store->Snapshot() : std::make_shared<svc::StoreSnapshot>();
    const std::string q = QueryParam(query, "q");
    const std::string catFilter = QueryParam(query, "category");
    const std::string limStr = QueryParam(query, "limit");
    const size_t limit = limStr.empty() ? 200 : static_cast<size_t>(std::strtoull(limStr.c_str(), nullptr, 10));

    json items = json::array();
    for (size_t i = 0; i < snap->catalog.items.size(); ++i) {
        const auto& it = snap->catalog.items[i];
        if (!catFilter.empty() && _stricmp(it.category.c_str(), catFilter.c_str()) != 0) continue;
        if (!q.empty() && !ContainsNoCase(it.title, q) && !ContainsNoCase(it.id, q) && !ContainsNoCase(it.description, q))
            continue;
        if (items.size() >= limit) break;
        const auto* inst = snap->InstalledFor(i);
        items.push_back({
            {"id", it.id},
            {"appId", it.appId},
            {"title", it.title},
            {"version", it.version},
            {"category", it.category},
            {"releaseDate", it.releaseDate},
            {"repo", it.GitHubRepo()},
            {"downloadUrl", it.downloadUrl},
            {"imageUrl", it.imageUrl},
            {"state", InstallStateName(snap->StateOf(i))},
            {"installedVersion", inst ? inst->version.ToString() : ""},
        });
    }
    json out = {
        {"status", CatalogStatusName(snap->catalogStatus)},
        {"fromCache", snap->catalogFromCache},
        {"schemaVersion", snap->catalog.schemaVersion},
        {"total", snap->catalog.items.size()},
        {"categories", snap->catalog.Categories()},
        {"returned", items.size()},
        {"items", std::move(items)},
    };
    return {200, "application/json", out.dump(2)};
}

RestProbe::HttpReply RestProbe::HandleInstalled() {
    const auto snap = m_cfg.store ? m_cfg.store->Snapshot() : std::make_shared<svc::StoreSnapshot>();
    json arr = json::array();
    for (size_t i = 0; i < snap->installed.size(); ++i) {
        const auto& p = snap->installed[i];
        const int ci = i < snap->installedToItem.size() ? snap->installedToItem[i] : -1;
        std::string catId, catVer;
        bool upd = false;
        if (ci >= 0 && static_cast<size_t>(ci) < snap->catalog.items.size()) {
            catId = snap->catalog.items[static_cast<size_t>(ci)].id;
            catVer = snap->catalog.items[static_cast<size_t>(ci)].version;
            upd = snap->StateOf(static_cast<size_t>(ci)) == core::InstallState::UpdateAvailable;
        }
        arr.push_back({
            {"name", p.name},
            {"displayName", p.displayName},
            {"familyName", p.familyName},
            {"fullName", p.fullName},
            {"version", p.version.ToString()},
            {"signature", SignatureName(p.signature)},
            {"matchedCatalogId", catId},
            {"catalogVersion", catVer},
            {"updateAvailable", upd},
        });
    }
    return {200, "application/json", json({{"count", arr.size()}, {"installed", std::move(arr)}}).dump(2)};
}

RestProbe::HttpReply RestProbe::HandleJobs() {
    const auto snap = m_cfg.store ? m_cfg.store->Snapshot() : std::make_shared<svc::StoreSnapshot>();
    json arr = json::array();
    for (const auto& j : snap->jobs) {
        arr.push_back({
            {"id", j.id},
            {"itemId", j.itemId},
            {"title", j.title},
            {"stage", JobStageName(j.stage)},
            {"finished", svc::IsFinished(j.stage)},
            {"progress", j.progress},
            {"overallProgress", j.overallProgress},
            {"hasExtractStep", j.hasExtractStep},
            {"bytesDone", j.bytesDone},
            {"bytesTotal", j.bytesTotal},
            {"speedBytesPerSec", j.speedBytesPerSec},
            {"message", j.message},
            {"selfUpdate", j.selfUpdate},
        });
    }
    return {200, "application/json", json({{"count", arr.size()}, {"jobs", std::move(arr)}}).dump(2)};
}

RestProbe::HttpReply RestProbe::HandleUsb() {
    const auto snap = m_cfg.store ? m_cfg.store->Snapshot() : std::make_shared<svc::StoreSnapshot>();
    json arr = json::array();
    for (const auto& f : snap->localPackages) {
        arr.push_back({
            {"name", f.name},
            {"where", f.where},
            {"path", paths::ToUtf8(f.path)},
            {"size", f.size},
        });
    }
    json out = {
        {"scanning", snap->scanningLocal},
        {"scanned", snap->scannedLocal},
        {"count", arr.size()},
        {"packages", std::move(arr)},
    };
    return {200, "application/json", out.dump(2)};
}

RestProbe::HttpReply RestProbe::HandleTextures() {
    gfx::TextureCache::CacheStats s;
    if (m_cfg.textures) s = m_cfg.textures->Stats(40);
    json out = {
        {"total", s.total},
        {"ready", s.ready},
        {"failed", s.failed},
        {"queued", s.queued},
        {"failedUrls", s.failedUrls},
    };
    return {200, "application/json", out.dump(2)};
}

RestProbe::HttpReply RestProbe::HandleLogs(const std::string& query) {
    const std::string limStr = QueryParam(query, "lines");
    const size_t maxLines = limStr.empty() ? 200 : static_cast<size_t>(std::strtoull(limStr.c_str(), nullptr, 10));
    const auto lines = log::Tail(maxLines);
    if (QueryParam(query, "format") == "text") {
        std::string txt;
        for (const auto& l : lines) txt += l;
        return {200, "text/plain; charset=utf-8", std::move(txt)};
    }
    return {200, "application/json", json({{"count", lines.size()}, {"lines", lines}}).dump(2)};
}

RestProbe::HttpReply RestProbe::HandleScreenshot() {
    auto req = std::make_shared<ScreenshotReq>();
    auto fut = req->promise.get_future();
    {
        std::lock_guard lock(m_shotMutex);
        if (m_shotPending.load(std::memory_order_acquire))
            return {503, "application/json", R"({"error":"screenshot already in flight"})"};
        m_shotReq = req;
        m_shotPending.store(true, std::memory_order_release);
    }
    if (fut.wait_for(std::chrono::seconds(4)) != std::future_status::ready) {
        std::lock_guard lock(m_shotMutex);
        m_shotReq.reset();
        m_shotPending.store(false, std::memory_order_release);
        return {503, "application/json", R"json({"error":"screenshot timed out (is app visible?)"})json"};
    }
    const auto bgra = fut.get();
    std::string png;
    if (bgra.empty() || !EncodeBgraToPng(bgra, req->width, req->height, png))
        return {500, "application/json", R"({"error":"failed to capture or encode screenshot"})"};
    return {200, "image/png", std::move(png)};
}

RestProbe::HttpReply RestProbe::HandleInput(const std::string& query, const std::string& body) {
    const json bj = ParseBodyJson(body);
    std::string seq = Param(query, bj, "actions");
    if (seq.empty()) seq = Param(query, bj, "action");
    if (seq.empty()) return {400, "application/json", R"json({"error":"missing 'actions' (e.g. rb,down,a)"})json"};

    const std::string delayStr = Param(query, bj, "delay_ms");
    const double delaySec = delayStr.empty() ? 0.14 : (std::max)(0.02, std::strtod(delayStr.c_str(), nullptr) / 1000.0);

    std::vector<InputStep> parsed;
    size_t pos = 0;
    while (pos < seq.size()) {
        size_t sep = seq.find_first_of(",; ", pos);
        if (sep == std::string::npos) sep = seq.size();
        const std::string tok = seq.substr(pos, sep - pos);
        pos = sep + 1;
        if (tok.empty()) continue;
        const auto act = ParseActionToken(tok);
        if (!act) return {400, "application/json", json({{"error", "unknown action: " + tok}}).dump()};
        parsed.push_back({*act, delaySec});
    }
    if (parsed.empty()) return {400, "application/json", R"({"error":"no valid actions"})"};

    {
        std::lock_guard lock(m_uiMutex);
        for (const auto& s : parsed) m_inputQueue.push_back(s);
    }
    XBV_LOG_INFO("RestProbe: queued %zu remote input actions (%s)", parsed.size(), seq.c_str());
    return {200, "application/json", json({{"ok", true}, {"queued", parsed.size()}, {"actions", seq}}).dump()};
}

RestProbe::HttpReply RestProbe::HandleNavigate(const std::string& query, const std::string& body) {
    const json bj = ParseBodyJson(body);
    PendingNav nav;
    const std::string b = Param(query, bj, "blade");
    if (!b.empty()) {
        nav.blade = ParseBladeName(b);
        if (nav.blade < 0) return {400, "application/json", json({{"error", "unknown blade: " + b}}).dump()};
    }
    const std::string t = Param(query, bj, "tab");
    if (!t.empty()) nav.tab = std::atoi(t.c_str());
    nav.detailsId = Param(query, bj, "details");
    nav.openKeyboard = Param(query, bj, "keyboard") == "1";
    nav.openUsb = Param(query, bj, "usb") == "1";

    {
        std::lock_guard lock(m_uiMutex);
        m_pendingNav = nav;
    }
    return {200, "application/json", json({{"ok", true}, {"blade", nav.blade}, {"tab", nav.tab}, {"details", nav.detailsId}}).dump()};
}

RestProbe::HttpReply RestProbe::HandleInstall(const std::string& query, const std::string& body) {
    if (!m_cfg.store) return {503, "application/json", R"({"error":"store unavailable"})"};
    const json bj = ParseBodyJson(body);
    const std::string q = Param(query, bj, "id");
    const auto snap = m_cfg.store->Snapshot();
    std::string err;
    const auto* item = FindCatalogItem(snap->catalog, q, err);
    if (!item) return {404, "application/json", json({{"error", err}}).dump()};
    m_cfg.store->Install(item->id);
    XBV_LOG_INFO("RestProbe: install %s (%s)", item->id.c_str(), item->title.c_str());
    return {200, "application/json", json({{"ok", true}, {"id", item->id}, {"title", item->title}}).dump()};
}

RestProbe::HttpReply RestProbe::HandleInstallUrl(const std::string& query, const std::string& body) {
    if (!m_cfg.store) return {503, "application/json", R"({"error":"store unavailable"})"};
    const json bj = ParseBodyJson(body);
    const std::string url = Param(query, bj, "url");
    if (url.empty()) return {400, "application/json", R"({"error":"missing 'url'"})"};
    m_cfg.store->InstallFromUrl(url);
    XBV_LOG_INFO("RestProbe: install-url %s", url.c_str());
    return {200, "application/json", json({{"ok", true}, {"url", url}}).dump()};
}

RestProbe::HttpReply RestProbe::HandleInstallFile(const std::string& query, const std::string& body) {
    if (!m_cfg.store) return {503, "application/json", R"({"error":"store unavailable"})"};
    const json bj = ParseBodyJson(body);
    const std::string path = Param(query, bj, "path");
    if (path.empty()) return {400, "application/json", R"({"error":"missing 'path'"})"};
    m_cfg.store->InstallFromFile(paths::ToWide(path));
    XBV_LOG_INFO("RestProbe: install-file %s", path.c_str());
    return {200, "application/json", json({{"ok", true}, {"path", path}}).dump()};
}

RestProbe::HttpReply RestProbe::HandleUninstall(const std::string& query, const std::string& body) {
    if (!m_cfg.store) return {503, "application/json", R"({"error":"store unavailable"})"};
    const json bj = ParseBodyJson(body);
    std::string fullName = Param(query, bj, "fullName");
    if (fullName.empty()) {
        std::string q = Param(query, bj, "id");
        if (q.empty()) q = Param(query, bj, "name");
        const auto snap = m_cfg.store->Snapshot();
        std::string err;
        const auto* pkg = FindInstalledPkg(*snap, q, err);
        if (!pkg) return {404, "application/json", json({{"error", err}}).dump()};
        fullName = pkg->fullName;
    }
    m_cfg.store->Uninstall(fullName);
    XBV_LOG_INFO("RestProbe: uninstall %s", fullName.c_str());
    return {200, "application/json", json({{"ok", true}, {"fullName", fullName}}).dump()};
}

RestProbe::HttpReply RestProbe::HandleLaunch(const std::string& query, const std::string& body) {
    if (!m_cfg.store) return {503, "application/json", R"({"error":"store unavailable"})"};
    const json bj = ParseBodyJson(body);
    std::string family = Param(query, bj, "familyName");
    if (family.empty()) {
        std::string q = Param(query, bj, "id");
        if (q.empty()) q = Param(query, bj, "name");
        const auto snap = m_cfg.store->Snapshot();
        std::string err;
        const auto* pkg = FindInstalledPkg(*snap, q, err);
        if (!pkg) return {404, "application/json", json({{"error", err}}).dump()};
        family = pkg->familyName;
    }
    m_cfg.store->Launch(family);
    XBV_LOG_INFO("RestProbe: launch %s", family.c_str());
    return {200, "application/json", json({{"ok", true}, {"familyName", family}}).dump()};
}

RestProbe::HttpReply RestProbe::HandleOpenUri(const std::string& query, const std::string& body) {
    const json bj = ParseBodyJson(body);
    const std::string url = Param(query, bj, "url");
    if (url.empty()) return {400, "application/json", R"({"error":"missing 'url'"})"};
    pkg::OpenUri(url);
    XBV_LOG_INFO("RestProbe: open-uri %s", url.c_str());
    return {200, "application/json", json({{"ok", true}, {"url", url}}).dump()};
}

RestProbe::HttpReply RestProbe::HandleCancel(const std::string& query, const std::string& body) {
    if (!m_cfg.store) return {503, "application/json", R"({"error":"store unavailable"})"};
    const json bj = ParseBodyJson(body);
    const std::string idStr = Param(query, bj, "jobId");
    if (idStr.empty()) return {400, "application/json", R"({"error":"missing 'jobId'"})"};
    const int id = std::atoi(idStr.c_str());
    m_cfg.store->Cancel(id);
    return {200, "application/json", json({{"ok", true}, {"jobId", id}}).dump()};
}

RestProbe::HttpReply RestProbe::HandleRefresh(const std::string& query, const std::string& body) {
    if (!m_cfg.store) return {503, "application/json", R"({"error":"store unavailable"})"};
    const json bj = ParseBodyJson(body);
    const bool force = Param(query, bj, "force") != "0";
    m_cfg.store->RefreshCatalog(force);
    m_cfg.store->RefreshInstalled();
    if (Param(query, bj, "self") == "1") m_cfg.store->CheckSelfUpdate();
    return {200, "application/json", json({{"ok", true}, {"force", force}}).dump()};
}

RestProbe::HttpReply RestProbe::HandleSelfUpdate(const std::string& query, const std::string& body) {
    if (!m_cfg.store) return {503, "application/json", R"({"error":"store unavailable"})"};
    const json bj = ParseBodyJson(body);
    const std::string action = ToLower(Param(query, bj, "action"));
    if (action.empty() || action == "check") {
        m_cfg.store->CheckSelfUpdate();
        return {200, "application/json", json({{"ok", true}, {"action", "check"}}).dump()};
    }
    if (action == "install") {
        m_cfg.store->InstallSelfUpdate();
        return {200, "application/json", json({{"ok", true}, {"action", "install"}}).dump()};
    }
    if (action == "restart") {
        pkg::RestartApp();
        return {200, "application/json", json({{"ok", true}, {"action", "restart"}}).dump()};
    }
    return {400, "application/json", R"({"error":"action must be check|install|restart"})"};
}

RestProbe::HttpReply RestProbe::HandleCapabilitiesProbe() {
    // Runs the M1 console verification checklist safely and returns structured evidence.
    std::string webpDetail;
    const bool webpOk = ProbeWicWebpDecode(webpDetail);

    const auto t0 = std::chrono::steady_clock::now();
    std::string listErr;
    const auto allPkgs = pkg::ListInstalled(listErr);
    const auto listMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    size_t hbCount = 0;
    for (const auto& p : allPkgs)
        if (p.IsHomebrew()) ++hbCount;

    const auto id = pkg::CurrentIdentity();
    const uint64_t freeBytes = paths::FreeBytes(paths::TempState());
    double memUsed = 0.0, memLimit = 0.0;
    QueryAppMemory(memUsed, memLimit);
    gfx::TextureCache::CacheStats texStats;
    if (m_cfg.textures) texStats = m_cfg.textures->Stats(10);

    json out = {
        {"deviceFamily", DeviceFamily()},
        {"packageIdentity",
         {
             {"name", id.name},
             {"publisher", id.publisher},
             {"familyName", pkg::CurrentFamilyName()},
             {"version", id.version.ToString()},
         }},
        {"wicWebp", {{"supported", webpOk}, {"detail", webpDetail}}},
        {"packageManager",
         {
             {"ok", listErr.empty()},
             {"error", listErr},
             {"totalPackages", allPkgs.size()},
             {"homebrewPackages", hbCount},
             {"elapsedMs", listMs},
         }},
        {"storage",
         {
             {"localState", paths::ToUtf8(paths::LocalState())},
             {"tempState", paths::ToUtf8(paths::TempState())},
             {"freeMb", static_cast<double>(freeBytes) / (1024.0 * 1024.0)},
         }},
        {"memory", {{"usedMb", memUsed}, {"limitMb", memLimit}}},
        {"gfx",
         {
             {"adapter", m_cfg.gfx ? m_cfg.gfx->AdapterName() : ""},
             {"featureLevel", m_cfg.gfx ? static_cast<unsigned>(m_cfg.gfx->FeatureLevel()) : 0},
             {"width", m_cfg.gfx ? m_cfg.gfx->Width() : 0},
             {"height", m_cfg.gfx ? m_cfg.gfx->Height() : 0},
         }},
        {"textures",
         {
             {"total", texStats.total},
             {"ready", texStats.ready},
             {"failed", texStats.failed},
             {"queued", texStats.queued},
             {"sampleFailedUrls", texStats.failedUrls},
         }},
    };
    return {200, "application/json", out.dump(2)};
}

RestProbe::HttpReply RestProbe::HandleDeployMatrixProbe(const std::string& query, const std::string& body) {
    using namespace winrt;
    using namespace winrt::Windows::ApplicationModel;
    using namespace winrt::Windows::Foundation;
    using namespace winrt::Windows::Foundation::Collections;
    using namespace winrt::Windows::Management::Deployment;
    using namespace winrt::Windows::System;

    const json bj = ParseBodyJson(body);
    const std::string targetFamily =
        Param(query, bj, "family").empty() ? std::string("Gen1RecompUWP_hbddzpzx5cgwg") : Param(query, bj, "family");
    const std::string defaultSid = Param(query, bj, "defaultSid");
    const std::string testUriStr = Param(query, bj, "uri");
    const std::string action = ToLower(Param(query, bj, "action"));

    auto hexHr = [](int32_t hr) {
        char b[16];
        snprintf(b, sizeof(b), "0x%08X", static_cast<unsigned>(hr));
        return std::string(b);
    };
    auto catchJson = [&](const hresult_error& e) -> json {
        return {{"ok", false}, {"hr", hexHr(static_cast<int32_t>(e.code()))}, {"error", paths::ToUtf8(e.message())}};
    };
    auto deployJson = [&](const DeploymentResult& res) -> json {
        const int32_t ext = static_cast<int32_t>(res.ExtendedErrorCode());
        return {{"ok", ext >= 0},
                {"extHr", hexHr(ext)},
                {"errorText", paths::ToUtf8(res.ErrorText())},
                {"isRegistered", [&] {
                     try {
                         return res.IsRegistered();
                     } catch (...) {
                         return false;
                     }
                 }()}};
    };

    PackageManager pm;
    json out = json::object();
    out["targetFamily"] = targetFamily;

    // 1) Package volumes
    try {
        json vols = json::array();
        std::string defaultVolName;
        try {
            if (auto dv = pm.GetDefaultPackageVolume()) defaultVolName = paths::ToUtf8(dv.Name());
        } catch (const hresult_error& e) {
            out["defaultVolumeError"] = catchJson(e);
        }
        out["defaultVolume"] = defaultVolName;
        for (const PackageVolume& v : pm.FindPackageVolumes()) {
            vols.push_back({
                {"name", paths::ToUtf8(v.Name())},
                {"mountPoint", paths::ToUtf8(v.MountPoint())},
                {"packageStorePath", paths::ToUtf8(v.PackageStorePath())},
                {"isSystemVolume", v.IsSystemVolume()},
                {"isOffline", v.IsOffline()},
                {"isAppxInstallSupported", v.IsAppxInstallSupported()},
                {"isFullTrustPackageSupported", v.IsFullTrustPackageSupported()},
                {"supportsHardLinks", v.SupportsHardLinks()},
            });
        }
        out["volumes"] = vols;
    } catch (const hresult_error& e) {
        out["volumes"] = catchJson(e);
    }

    // 2) Active Windows.System.User enumeration
    try {
        json users = json::array();
        for (const User& u : User::FindAllAsync().get()) {
            users.push_back({
                {"nonRoamableId", paths::ToUtf8(u.NonRoamableId())},
                {"auth", static_cast<int>(u.AuthenticationStatus())},
                {"type", static_cast<int>(u.Type())},
            });
        }
        out["users"] = users;
    } catch (const hresult_error& e) {
        out["users"] = catchJson(e);
    }

    // 3) Deep inspection of target package + Vault + ScummVM side by side
    std::string targetFullName;
    json inspect = json::array();
    auto inspectFam = [&](const std::string& fam) {
        json entry = {{"queryFamily", fam}};
        try {
            Package found{nullptr};
            for (const Package& p : pm.FindPackagesForUser(L"")) {
                if (_stricmp(paths::ToUtf8(p.Id().FamilyName()).c_str(), fam.c_str()) == 0) {
                    found = p;
                    break;
                }
            }
            if (!found) {
                entry["found"] = false;
                inspect.push_back(entry);
                return;
            }
            entry["found"] = true;
            const std::string full = paths::ToUtf8(found.Id().FullName());
            if (_stricmp(fam.c_str(), targetFamily.c_str()) == 0) targetFullName = full;
            entry["fullName"] = full;
            entry["isDevelopmentMode"] = found.IsDevelopmentMode();
            entry["signatureKind"] = static_cast<int>(found.SignatureKind());
            try {
                entry["installedLocation"] = paths::ToUtf8(found.InstalledLocation().Path());
            } catch (const hresult_error& e) {
                entry["installedLocationError"] = catchJson(e);
            }
            try {
                entry["effectiveLocation"] = paths::ToUtf8(found.EffectiveLocation().Path());
            } catch (const hresult_error& e) {
                entry["effectiveLocationError"] = catchJson(e);
            }
            try {
                const auto st = found.Status();
                entry["status"] = {
                    {"verifyIsOK", st.VerifyIsOK()},
                    {"licenseIssue", st.LicenseIssue()},
                    {"tampered", st.Tampered()},
                    {"needsRemediation", st.NeedsRemediation()},
                    {"disabled", st.Disabled()},
                    {"notAvailable", st.NotAvailable()},
                    {"packageOffline", st.PackageOffline()},
                    {"servicing", st.Servicing()},
                    {"dependencyIssue", st.DependencyIssue()},
                    {"dataOffline", st.DataOffline()},
                };
            } catch (const hresult_error& e) {
                entry["status"] = catchJson(e);
            }
            try {
                json deps = json::array();
                for (const Package& d : found.Dependencies()) {
                    deps.push_back({{"fullName", paths::ToUtf8(d.Id().FullName())}, {"isFramework", d.IsFramework()}});
                }
                entry["dependencies"] = deps;
            } catch (const hresult_error& e) {
                entry["dependencies"] = catchJson(e);
            }
            try {
                json apps = json::array();
                for (const auto& a : found.GetAppListEntriesAsync().get()) {
                    apps.push_back({{"aumid", paths::ToUtf8(a.AppUserModelId())},
                                    {"displayName", paths::ToUtf8(a.DisplayInfo().DisplayName())}});
                }
                entry["appListEntries"] = apps;
            } catch (const hresult_error& e) {
                entry["appListEntries"] = catchJson(e);
            }
            try {
                json fu = json::array();
                for (const auto& u : pm.FindUsers(found.Id().FullName())) {
                    fu.push_back({{"sid", paths::ToUtf8(u.UserSecurityId())},
                                  {"installState", static_cast<int>(u.InstallState())}});
                }
                entry["findUsers"] = fu;
            } catch (const hresult_error& e) {
                entry["findUsers"] = catchJson(e);
            }
        } catch (const hresult_error& e) {
            entry["error"] = catchJson(e);
        }
        inspect.push_back(entry);
    };
    inspectFam(targetFamily);
    inspectFam(pkg::CurrentFamilyName());
    inspectFam("ScummVMLauncher_atgxky5qxrpe0");
    out["inspect"] = inspect;

    // 4) Probe cross-user / provisioning / registration APIs
    json apis = json::object();
    try {
        size_t cnt = 0;
        for (const auto& p : pm.FindPackages()) { (void)p; ++cnt; }
        apis["findPackagesAll"] = {{"ok", true}, {"count", cnt}};
    } catch (const hresult_error& e) {
        apis["findPackagesAll"] = catchJson(e);
    }
    try {
        size_t cnt = 0;
        for (const auto& p : pm.FindProvisionedPackages()) { (void)p; ++cnt; }
        apis["findProvisionedPackages"] = {{"ok", true}, {"count", cnt}};
    } catch (const hresult_error& e) {
        apis["findProvisionedPackages"] = catchJson(e);
    }
    if (!defaultSid.empty()) {
        try {
            size_t cnt = 0;
            for (const auto& p : pm.FindPackagesForUser(paths::ToWide(defaultSid))) { (void)p; ++cnt; }
            apis["findPackagesForDefaultSid"] = {{"ok", true}, {"count", cnt}};
        } catch (const hresult_error& e) {
            apis["findPackagesForDefaultSid"] = catchJson(e);
        }
    }

    if (action == "provision" || action == "all") {
        try {
            apis["provisionForAllUsers"] = deployJson(pm.ProvisionPackageForAllUsersAsync(paths::ToWide(targetFamily)).get());
        } catch (const hresult_error& e) {
            apis["provisionForAllUsers"] = catchJson(e);
        }
        try {
            PackageAllUserProvisioningOptions opts;
            apis["provisionForAllUsersOpts"] =
                deployJson(pm.ProvisionPackageForAllUsersAsync(paths::ToWide(targetFamily), opts).get());
        } catch (const hresult_error& e) {
            apis["provisionForAllUsersOpts"] = catchJson(e);
        }
    }

    if ((action == "register" || action == "all") && !targetFullName.empty()) {
        try {
            apis["registerByFullName"] = deployJson(
                pm.RegisterPackageByFullNameAsync(paths::ToWide(targetFullName), nullptr, DeploymentOptions::None).get());
        } catch (const hresult_error& e) {
            apis["registerByFullName"] = catchJson(e);
        }
        try {
            RegisterPackageOptions ropts;
            IVector<hstring> names = single_threaded_vector<hstring>();
            names.Append(paths::ToWide(targetFullName));
            apis["registerByFullNameOpts"] = deployJson(pm.RegisterPackagesByFullNameAsync(names, ropts).get());
        } catch (const hresult_error& e) {
            apis["registerByFullNameOpts"] = catchJson(e);
        }
    }

    if (!testUriStr.empty()) {
        Uri uri(paths::ToWide(testUriStr));
        if (action == "request-add") {
            try {
                apis["requestAddPackage"] = deployJson(
                    pm.RequestAddPackageAsync(uri, nullptr, DeploymentOptions::None, nullptr, nullptr, nullptr).get());
            } catch (const hresult_error& e) {
                apis["requestAddPackage"] = catchJson(e);
            }
        } else if (action == "add-classic") {
            try {
                apis["addPackageClassic"] =
                    deployJson(pm.AddPackageAsync(uri, nullptr, DeploymentOptions::ForceApplicationShutdown).get());
            } catch (const hresult_error& e) {
                apis["addPackageClassic"] = catchJson(e);
            }
        } else if (action == "stage") {
            try {
                StagePackageOptions sopts;
                apis["stageByUri"] = deployJson(pm.StagePackageByUriAsync(uri, sopts).get());
            } catch (const hresult_error& e) {
                apis["stageByUri"] = catchJson(e);
            }
        }
    }

    out["apis"] = apis;
    XBV_LOG_INFO("RestProbe: deploy-matrix completed (target=%s, action=%s)", targetFamily.c_str(), action.c_str());
    return {200, "application/json", out.dump(2)};
}

RestProbe::HttpReply RestProbe::HandleRelayStatus() {
    if (!m_cfg.store) return {503, "application/json", R"({"error":"store unavailable"})"};
    const auto snap = m_cfg.store->Snapshot();
    const auto& r = snap->relay;
    json j = {
        {"connected", r.connected},
        {"scanning", snap->relayScanning},
        {"relayUrl", r.relayUrl},
        {"hostName", r.hostName},
        {"displayLabel", r.DisplayLabel()},
        {"platform", r.platform},
        {"version", r.version},
        {"xboxIp", r.xboxIp},
        {"source", r.source},
    };
    return {200, "application/json", j.dump(2)};
}

RestProbe::HttpReply RestProbe::HandleRelayRegister(const std::string& body) {
    if (!m_cfg.store) return {503, "application/json", R"({"error":"store unavailable"})"};
    core::RelayInfo info;
    if (!core::ParseRelayOfferJson(body, info)) {
        XBV_LOG_WARN("relay: rejected invalid /api/relay/register payload");
        return {400, "application/json", R"({"ok":false,"error":"invalid relayUrl or JSON"})"};
    }
    info.source = "push";
    m_cfg.store->SetRelay(info);
    return {200, "application/json",
            json({{"ok", true}, {"paired", true}, {"relayUrl", info.relayUrl}, {"hostName", info.hostName}}).dump()};
}

RestProbe::HttpReply RestProbe::HandleRelayUnregister(const std::string& body) {
    if (!m_cfg.store) return {503, "application/json", R"({"error":"store unavailable"})"};
    const json bj = ParseBodyJson(body);
    const std::string token = bj.is_object() && bj.contains("token") && bj["token"].is_string()
                                  ? bj["token"].get<std::string>()
                                  : std::string{};
    m_cfg.store->ClearRelay(token);
    return {200, "application/json", R"({"ok":true,"connected":false})"};
}

}  // namespace xbv::probe
