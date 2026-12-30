// D3D11 device + CoreWindow swap chain.
//
// Xbox rules (docs/platform-rules.md): FLIP_SEQUENTIAL + DXGI_SCALING_STRETCH,
// no ALLOW_TEARING, no frame-latency waitable objects, one swap chain per
// CoreWindow, and never tear the swap chain down when the app is backgrounded.
#pragma once

#include <d3d11_1.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <winrt/Windows.UI.Core.h>

namespace xbv::gfx {

class D3D11Context {
public:
    bool Init(const winrt::Windows::UI::Core::CoreWindow& window, UINT width, UINT height);
    void Shutdown();

    void BeginFrame(const float clearColor[4]);
    void Present();  // vsync'd (60 Hz)

    ID3D11Device* Device() const { return m_device.Get(); }
    ID3D11DeviceContext* Context() const { return m_context.Get(); }
    UINT Width() const { return m_width; }
    UINT Height() const { return m_height; }

private:
    bool CreateRenderTarget();

    Microsoft::WRL::ComPtr<ID3D11Device> m_device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_context;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> m_swapChain;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> m_rtv;
    UINT m_width = 0;
    UINT m_height = 0;
};

}  // namespace xbv::gfx
