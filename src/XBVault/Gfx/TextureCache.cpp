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
    m_thread = std::thread([this] { WorkerMain(); });
}

void TextureCache::Shutdown() {
    {
        std::lock_guard lock(m_mutex);
        m_stop = true;
    }
    m_cv.notify_all();
    if (m_thread.joinable()) m_thread.join();
    std::lock_guard lock(m_mutex);
    m_entries.clear();
    m_device.Reset();
}

ImTextureID TextureCache::Get(const std::string& url, ImVec2* size) {
    if (url.empty()) return ImTextureID_Invalid;
    std::lock_guard lock(m_mutex);
    auto [it, inserted] = m_entries.try_emplace(url);
    if (inserted) {
        m_queue.push_back(url);
        m_cv.notify_one();
        return ImTextureID_Invalid;
    }
    if (it->second.state != State::Ready) return ImTextureID_Invalid;
    if (size) *size = it->second.size;
    return reinterpret_cast<ImTextureID>(it->second.srv.Get());
}

bool TextureCache::Failed(const std::string& url) {
    std::lock_guard lock(m_mutex);
    auto it = m_entries.find(url);
    return it != m_entries.end() && it->second.state == State::Failed;
}

void TextureCache::WorkerMain() {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);  // WIC + blocking HTTP
    paths::EnsureDirectory(m_cacheDir);
    for (;;) {
        std::string url;
        {
            std::unique_lock lock(m_mutex);
            m_cv.wait(lock, [this] { return m_stop || !m_queue.empty(); });
            if (m_stop) break;
            url = std::move(m_queue.front());
            m_queue.pop_front();
        }
        Entry loaded;
        const bool ok = Load(url, loaded);
        std::lock_guard lock(m_mutex);
        Entry& e = m_entries[url];
        if (ok) {
            e = std::move(loaded);
            e.state = State::Ready;
        } else {
            e.state = State::Failed;
        }
    }
    winrt::uninit_apartment();
}

bool TextureCache::Load(const std::string& url, Entry& out) {
    // 1) Bytes: packaged file ("file:<path>"), else disk cache, then network.
    std::string bytes;
    if (url.rfind("file:", 0) == 0) {
        if (!ReadAll(paths::ToWide(url.substr(5)), bytes)) {
            XBV_LOG_WARN("image file missing: %s", url.c_str());
            return false;
        }
    }
    const std::wstring cachePath = m_cacheDir + L"\\" + paths::ToWide(paths::HashHex(url));
    if (bytes.empty() && !ReadAll(cachePath, bytes)) {
        const net::Response r = net::DownloadToFile(url, cachePath, nullptr);
        if (!r.ok || !ReadAll(cachePath, bytes)) {
            XBV_LOG_WARN("image download failed: %s (%s)", url.c_str(), r.error.c_str());
            return false;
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
