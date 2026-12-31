// Lightweight embedded HTTP REST diagnostic & remote-control probe server for
// Xbox Dev Mode / PC bring-up and automated testing (same pattern as Ymir / Gopher64).
//
// Listens on TCP port 8765 (requires internetClientServer + privateNetworkClientServer).
// All blocking socket I/O and WIC PNG encoding run on the probe worker thread;
// the UI thread only services lock-free / fast hooks via PumpBeforeFrame & CaptureIfRequested.
#pragma once

#include "Gfx/D3D11Context.h"
#include "Gfx/TextureCache.h"
#include "Input/Gamepad.h"
#include "Services/Store.h"
#include "Ui/Shell.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace xbv::probe {

struct Config {
    uint16_t port = 8765;
    std::string appVersion;
    std::string buildConfig;
    svc::Store* store = nullptr;
    gfx::TextureCache* textures = nullptr;
    gfx::D3D11Context* gfx = nullptr;
};

class RestProbe {
public:
    RestProbe();
    ~RestProbe();

    bool Start(const Config& cfg);
    void Stop();

    uint16_t Port() const { return m_boundPort.load(std::memory_order_relaxed); }

    // Called once per frame on the UI thread BEFORE Shell::Frame:
    // merges any due remote gamepad actions and applies pending remote navigation.
    void PumpBeforeFrame(ui::Shell& shell, input::Actions& actions, double nowSec, bool gamepadConnected);

    // Called once per frame on the UI thread AFTER ImGui render and BEFORE Present:
    // snapshots UI state and fulfills any pending /api/screenshot capture.
    void PumpAfterRender(gfx::D3D11Context& gfx, const ui::Shell& shell);

private:
    struct PendingNav {
        int blade = -1;
        int tab = -1;
        std::string detailsId;
        bool openKeyboard = false;
        bool openUsb = false;
    };

    struct InputStep {
        input::Action action = input::Action::Accept;
        double delaySec = 0.12;
    };

    struct ScreenshotReq {
        std::promise<std::vector<uint8_t>> promise;
        UINT width = 0;
        UINT height = 0;
    };

    void ServerMain();
    void HandleClient(uintptr_t sock);

    // Endpoint handlers returning (httpStatus, contentType, bodyBytes).
    struct HttpReply {
        int code = 200;
        std::string contentType = "application/json";
        std::string body;
    };
    HttpReply Dispatch(const std::string& method, const std::string& path, const std::string& query,
                       const std::string& body);

    HttpReply HandleHealth();
    HttpReply HandleState();
    HttpReply HandleCatalog(const std::string& query);
    HttpReply HandleInstalled();
    HttpReply HandleJobs();
    HttpReply HandleUsb();
    HttpReply HandleTextures();
    HttpReply HandleLogs(const std::string& query);
    HttpReply HandleScreenshot();
    HttpReply HandleInput(const std::string& query, const std::string& body);
    HttpReply HandleNavigate(const std::string& query, const std::string& body);
    HttpReply HandleInstall(const std::string& query, const std::string& body);
    HttpReply HandleInstallUrl(const std::string& query, const std::string& body);
    HttpReply HandleInstallFile(const std::string& query, const std::string& body);
    HttpReply HandleUninstall(const std::string& query, const std::string& body);
    HttpReply HandleLaunch(const std::string& query, const std::string& body);
    HttpReply HandleOpenUri(const std::string& query, const std::string& body);
    HttpReply HandleCancel(const std::string& query, const std::string& body);
    HttpReply HandleRefresh(const std::string& query, const std::string& body);
    HttpReply HandleSelfUpdate(const std::string& query, const std::string& body);
    HttpReply HandleCapabilitiesProbe();
    HttpReply HandleDeployMatrixProbe(const std::string& query, const std::string& body);
    HttpReply HandleRelayStatus();
    HttpReply HandleRelayRegister(const std::string& body);
    HttpReply HandleRelayUnregister(const std::string& body);

    Config m_cfg;
    std::atomic<bool> m_stop{false};
    std::atomic<uint16_t> m_boundPort{0};
    std::thread m_thread;
    uintptr_t m_listenSock = ~static_cast<uintptr_t>(0);
    std::chrono::steady_clock::time_point m_startTime{};

    // Frame / UI telemetry updated on UI thread
    std::atomic<uint64_t> m_frameCount{0};
    std::atomic<float> m_fps{0.0f};
    std::atomic<bool> m_gamepadConnected{false};
    double m_lastFpsTime = 0.0;
    uint64_t m_lastFpsFrame = 0;

    mutable std::mutex m_uiMutex;
    ui::Shell::UiState m_uiState;
    std::optional<PendingNav> m_pendingNav;
    std::deque<InputStep> m_inputQueue;
    double m_nextInputAt = 0.0;

    // Screenshot handoff (HTTP worker -> UI thread -> HTTP worker)
    std::mutex m_shotMutex;
    std::atomic<bool> m_shotPending{false};
    std::shared_ptr<ScreenshotReq> m_shotReq;
};

}  // namespace xbv::probe
