#include "pch.h"
#include "Gfx/TextureCache.h"
#include "Platform/Http.h"
#include "Platform/Log.h"
#include "Platform/Paths.h"

using Microsoft::WRL::ComPtr;

namespace xbv::gfx {

namespace {

bool ReadAll(const std::wstring& path, std::string& out) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) return false;
    _fseeki64(f, 0, SEEK_END);
    const int64_t n = _ftelli64(f);
    _fseeki64(f, 0, SEEK_SET);
    out.resize(static_cast<size_t>(n > 0 ? n : 0));
    const size_t got = out.empty() ? 0 : fread(out.data(), 1, out.size(), f);
    fclose(f);
    return !out.empty() && got == out.size();
}

}  // namespace

void TextureCache::Init(ID3D11Device* device, const std::wstring& cacheDir) {
    m_device = device;
    m_cacheDir = cacheDir;
    m_stop = false;
    paths::EnsureDirectory(m_cacheDir);
    m_workers.clear();
    m_workers.reserve(kWorkerCount);
    for (size_t i = 0; i < kWorkerCount; ++i)
        m_workers.emplace_back([this] { WorkerMain(); });
}

void TextureCache::Shutdown() {
    {
        std::lock_guard lock(m_mutex);
        m_stop = true;
    }
    m_cv.notify_all();
    for (auto& t : m_workers)
        if (t.joinable()) t.join();
    m_workers.clear();
    std::lock_guard lock(m_mutex);
    m_priorityQueue.clear();
    m_prefetchQueue.clear();
    m_entries.clear();
    m_device.Reset();
}

ImTextureID TextureCache::Get(const std::string& url, ImVec2* size) {
    if (url.empty()) return ImTextureID_Invalid;
    std::lock_guard lock(m_mutex);
    auto [it, inserted] = m_entries.try_emplace(url);
    if (inserted) {
        it->second.prioritized = true;
        m_priorityQueue.push_back(url);
        m_cv.notify_one();
        return ImTextureID_Invalid;
    }
    if (it->second.state == State::Queued && !it->second.prioritized) {
        it->second.prioritized = true;
        m_priorityQueue.push_back(url);
        m_cv.notify_one();
        return ImTextureID_Invalid;
    }
    if (it->second.state != State::Ready) return ImTextureID_Invalid;
    if (size) *size = it->second.size;
    return reinterpret_cast<ImTextureID>(it->second.srv.Get());
}

void TextureCache::Prefetch(const std::vector<std::string>& urls) {
    size_t added = 0;
    {
        std::lock_guard lock(m_mutex);
        for (const std::string& url : urls) {
            if (url.empty()) continue;
            auto [it, inserted] = m_entries.try_emplace(url);
            if (!inserted) continue;
            m_prefetchQueue.push_back(url);
            ++added;
        }
    }
    if (added > 0) {
        XBV_LOG_INFO("textures: queued %zu images for background prefetch (%zu workers)", added, kWorkerCount);
        m_cv.notify_all();
    }
}

bool TextureCache::Failed(const std::string& url) {
    std::lock_guard lock(m_mutex);
    auto it = m_entries.find(url);
    return it != m_entries.end() && it->second.state == State::Failed;
}

void TextureCache::ClearRemoteCache() {
    {
        std::lock_guard lock(m_mutex);
        auto isRemote = [](const std::string& u) { return u.rfind("file:", 0) != 0; };
        for (auto it = m_entries.begin(); it != m_entries.end();) {
            if (isRemote(it->first)) it = m_entries.erase(it);
            else ++it;
        }
        m_priorityQueue.erase(
            std::remove_if(m_priorityQueue.begin(), m_priorityQueue.end(), isRemote), m_priorityQueue.end());
        m_prefetchQueue.erase(
            std::remove_if(m_prefetchQueue.begin(), m_prefetchQueue.end(), isRemote), m_prefetchQueue.end());
    }
    if (!m_cacheDir.empty()) {
        paths::RemoveTree(m_cacheDir);
        paths::EnsureDirectory(m_cacheDir);
    }
    XBV_LOG_INFO("textures: remote image cache cleared");
}

TextureCache::CacheStats TextureCache::Stats(size_t maxFailedSample) {
    std::lock_guard lock(m_mutex);
    CacheStats s;
    s.total = m_entries.size();
    for (const auto& [url, entry] : m_entries) {
        if (entry.state == State::Ready) ++s.ready;
        else if (entry.state == State::Failed) {
            ++s.failed;
            if (s.failedUrls.size() < maxFailedSample) s.failedUrls.push_back(url);
        } else {
            ++s.queued;
        }
    }
    return s;
}

void TextureCache::WorkerMain() {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);  // WIC + blocking HTTP
    for (;;) {
        std::string url;
        {
            std::unique_lock lock(m_mutex);
            m_cv.wait(lock, [this] { return m_stop || !m_priorityQueue.empty() || !m_prefetchQueue.empty(); });
            if (m_stop) break;
            auto popNext = [&](std::deque<std::string>& q) -> bool {
                while (!q.empty()) {
                    std::string cand = std::move(q.front());
                    q.pop_front();
                    auto it = m_entries.find(cand);
                    if (it != m_entries.end() && it->second.state == State::Queued) {
                        it->second.state = State::Loading;
                        url = std::move(cand);
                        return true;
                    }
                }
                return false;
            };
            if (!popNext(m_priorityQueue) && !popNext(m_prefetchQueue)) continue;
        }
        Entry loaded;
        const bool ok = Load(url, loaded);
        std::lock_guard lock(m_mutex);
        auto it = m_entries.find(url);
        if (it == m_entries.end()) continue;
        if (ok) {
            it->second.srv = std::move(loaded.srv);
            it->second.size = loaded.size;
            it->second.state = State::Ready;
        } else {
            it->second.state = State::Failed;
        }
    }
    winrt::uninit_apartment();
}

bool TextureCache::Load(const std::string& url, Entry& out) {
    // 1) Bytes: packaged file ("file:<path>"), else disk cache, then network (atomic temp write).
    std::string bytes;
    bool fromDiskCache = false;
    if (url.rfind("file:", 0) == 0) {
        if (!ReadAll(paths::ToWide(url.substr(5)), bytes)) {
            XBV_LOG_WARN("image file missing: %s", url.c_str());
            return false;
        }
    }
    const std::wstring cachePath = m_cacheDir + L"\\" + paths::ToWide(paths::HashHex(url));
    if (bytes.empty()) {
        if (ReadAll(cachePath, bytes)) {
            fromDiskCache = true;
        } else {
            const std::wstring tmpPath = cachePath + L".tmp." + std::to_wstring(GetCurrentThreadId());
            const net::Response r = net::DownloadToFile(url, tmpPath, nullptr);
            if (!r.ok || !ReadAll(tmpPath, bytes)) {
                DeleteFileW(tmpPath.c_str());
                XBV_LOG_WARN("image download failed: %s (%s)", url.c_str(), r.error.c_str());
                return false;
            }
            if (!MoveFileExW(tmpPath.c_str(), cachePath.c_str(), MOVEFILE_REPLACE_EXISTING))
                DeleteFileW(tmpPath.c_str());
        }
    }

    // 2) Decode with WIC (PNG/JPEG built in; WebP: see OPEN note in the header).
    ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))))
        return false;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(wic->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(bytes.data()), static_cast<DWORD>(bytes.size()))) ||
        FAILED(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame))) {
        if (fromDiskCache) DeleteFileW(cachePath.c_str());  // purge corrupt cached file so a future run retries
        XBV_LOG_WARN("image decode failed (codec missing?): %s", url.c_str());
        return false;
    }

    UINT w = 0, h = 0;
    frame->GetSize(&w, &h);
    if (!w || !h) return false;
    ComPtr<IWICBitmapSource> source = frame;
    if (w > kMaxSide || h > kMaxSide) {
        const float s = static_cast<float>(kMaxSide) / static_cast<float>((std::max)(w, h));
        const UINT nw = (std::max)(1u, static_cast<UINT>(w * s)), nh = (std::max)(1u, static_cast<UINT>(h * s));
        ComPtr<IWICBitmapScaler> scaler;
        if (SUCCEEDED(wic->CreateBitmapScaler(&scaler)) &&
            SUCCEEDED(scaler->Initialize(frame.Get(), nw, nh, WICBitmapInterpolationModeFant))) {
            source = scaler;
            w = nw;
            h = nh;
        }
    }
    ComPtr<IWICFormatConverter> conv;
    if (FAILED(wic->CreateFormatConverter(&conv)) ||
        FAILED(conv->Initialize(source.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                WICBitmapPaletteTypeCustom)))
        return false;

    std::vector<uint8_t> pixels(static_cast<size_t>(w) * h * 4);
    if (FAILED(conv->CopyPixels(nullptr, w * 4, static_cast<UINT>(pixels.size()), pixels.data()))) return false;

    // 3) Immutable texture + SRV (device is free-threaded).
    D3D11_TEXTURE2D_DESC td{};
    td.Width = w;
    td.Height = h;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA init{pixels.data(), w * 4, 0};
    ComPtr<ID3D11Texture2D> tex;
    if (FAILED(m_device->CreateTexture2D(&td, &init, &tex))) return false;
    if (FAILED(m_device->CreateShaderResourceView(tex.Get(), nullptr, &out.srv))) return false;
    out.size = ImVec2(static_cast<float>(w), static_cast<float>(h));
    return true;
}

}  // namespace xbv::gfx
