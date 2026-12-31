// Async URL -> D3D11 texture cache for catalog art.
//
// Download (LocalCache\images\<hash>) and WIC decode run on a worker thread;
// ID3D11Device is free-threaded, so the texture is created there too. The UI
// thread only does map lookups. Images are downscaled to <= kMaxSide to keep
// the App-mode memory budget (~1 GB, docs/platform-rules.md) comfortable.
//
// OPEN: catalog art is .webp. WIC ships a WebP decoder on Windows 10 1809+,
// but it is NOT yet verified on the Xbox OS. If decode fails we draw a
// placeholder tile; fallback plan: vendor libwebp (docs/roadmap.md, M1).
#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>

#include "imgui.h"

namespace xbv::gfx {

class TextureCache {
public:
    // 640 px matches the 640x360 Featured Hero 1:1 pixel-native while keeping all ~145
    // preloaded catalog textures comfortably under ~140 MB VRAM (~200 MB total process RAM).
    static constexpr UINT kMaxSide = 640;
    static constexpr size_t kWorkerCount = 4;

    // cacheDir: where downloaded image bytes are kept (LocalCache\images in the app).
    void Init(ID3D11Device* device, const std::wstring& cacheDir);
    void Shutdown();

    // `url` is http(s) or "file:<absolute path>" (packaged assets).
    // Returns a texture id when ready (and its size), or ImTextureID_Invalid while
    // loading/failed. First call for a URL queues it at high priority; if it was
    // waiting in the background prefetch queue, promotes it to high priority.
    ImTextureID Get(const std::string& url, ImVec2* size = nullptr);
    // Queues URLs to be downloaded to disk cache and decoded in the background at
    // lower priority than on-screen Get() requests.
    void Prefetch(const std::vector<std::string>& urls);
    // Purges remote HTTP/HTTPS textures from memory and deletes disk cache files
    // (preserves packaged "file:" brand assets so chrome never flickers).
    void ClearRemoteCache();
    bool Failed(const std::string& url);

    struct CacheStats {
        size_t total = 0;
        size_t ready = 0;
        size_t failed = 0;
        size_t queued = 0;
        std::vector<std::string> failedUrls;
    };
    CacheStats Stats(size_t maxFailedSample = 20);

private:
    enum class State { Queued, Loading, Ready, Failed };
    struct Entry {
        State state = State::Queued;
        bool prioritized = false;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
        ImVec2 size{};
    };

    void WorkerMain();
    bool Load(const std::string& url, Entry& out);

    Microsoft::WRL::ComPtr<ID3D11Device> m_device;
    std::wstring m_cacheDir;
    std::mutex m_mutex;
    std::condition_variable m_cv;
    std::unordered_map<std::string, Entry> m_entries;
    std::deque<std::string> m_priorityQueue;
    std::deque<std::string> m_prefetchQueue;
    std::vector<std::thread> m_workers;
    bool m_stop = false;
};

}  // namespace xbv::gfx
