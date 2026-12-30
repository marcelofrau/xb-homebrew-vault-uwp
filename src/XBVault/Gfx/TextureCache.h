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
    static constexpr UINT kMaxSide = 640;

    // cacheDir: where downloaded image bytes are kept (LocalCache\images in the app).
    void Init(ID3D11Device* device, const std::wstring& cacheDir);
    void Shutdown();

    // `url` is http(s) or "file:<absolute path>" (packaged assets).
    // Returns a texture id when ready (and its size), or ImTextureID_Invalid while
    // loading/failed. First call for a URL queues the load.
    ImTextureID Get(const std::string& url, ImVec2* size = nullptr);
    bool Failed(const std::string& url);

private:
    enum class State { Queued, Ready, Failed };
    struct Entry {
        State state = State::Queued;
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
    std::deque<std::string> m_queue;
    std::thread m_thread;
    bool m_stop = false;
};

}  // namespace xbv::gfx
