#include "pch.h"
#include "Gfx/D3D11Context.h"
#include "Platform/Log.h"

using Microsoft::WRL::ComPtr;

namespace xbv::gfx {

bool D3D11Context::Init(const winrt::Windows::UI::Core::CoreWindow& window, UINT width, UINT height) {
    m_width = width;
    m_height = height;

    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#if defined(_DEBUG)
    if (IsDebuggerPresent()) flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1};
    D3D_FEATURE_LEVEL got{};
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels,
                                   static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION, &m_device, &got,
                                   &m_context);
    if (FAILED(hr) && (flags & D3D11_CREATE_DEVICE_DEBUG)) {
        flags &= ~D3D11_CREATE_DEVICE_DEBUG;  // SDK layers not installed
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels,
                               static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION, &m_device, &got, &m_context);
    }
    if (FAILED(hr)) {
        XBV_LOG_ERROR("D3D11CreateDevice failed 0x%08X", static_cast<unsigned>(hr));
        return false;
    }

    ComPtr<IDXGIDevice1> dxgiDevice;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    m_device.As(&dxgiDevice);
    dxgiDevice->GetAdapter(&adapter);
    adapter->GetParent(IID_PPV_ARGS(&factory));

    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = m_width;
    desc.Height = m_height;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    desc.Scaling = DXGI_SCALING_STRETCH;  // required for Xbox CoreWindow swap chains
    desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;

    hr = factory->CreateSwapChainForCoreWindow(m_device.Get(), winrt::get_unknown(window), &desc, nullptr,
                                               &m_swapChain);
    if (FAILED(hr)) {
        XBV_LOG_ERROR("CreateSwapChainForCoreWindow failed 0x%08X", static_cast<unsigned>(hr));
        return false;
    }
    XBV_LOG_INFO("D3D11 ready: feature level 0x%X, swap chain %ux%u", static_cast<unsigned>(got), m_width, m_height);
    return CreateRenderTarget();
}

bool D3D11Context::CreateRenderTarget() {
    ComPtr<ID3D11Texture2D> backBuffer;
    HRESULT hr = m_swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
    if (SUCCEEDED(hr)) hr = m_device->CreateRenderTargetView(backBuffer.Get(), nullptr, &m_rtv);
    if (FAILED(hr)) XBV_LOG_ERROR("CreateRenderTargetView failed 0x%08X", static_cast<unsigned>(hr));
    return SUCCEEDED(hr);
}

void D3D11Context::BeginFrame(const float clearColor[4]) {
    // FLIP_SEQUENTIAL unbinds the render target after Present, so rebind every frame.
    ID3D11RenderTargetView* rtv = m_rtv.Get();
    m_context->OMSetRenderTargets(1, &rtv, nullptr);
    m_context->ClearRenderTargetView(rtv, clearColor);
    D3D11_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(m_width), static_cast<float>(m_height), 0.0f, 1.0f};
    m_context->RSSetViewports(1, &vp);
}

void D3D11Context::Present() {
    const HRESULT hr = m_swapChain->Present(1, 0);
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        // TODO(M1): device-lost recovery. Rare on Xbox; log so it shows up in field reports.
        XBV_LOG_ERROR("Present: device lost 0x%08X", static_cast<unsigned>(hr));
    }
}

void D3D11Context::Shutdown() {
    m_rtv.Reset();
    m_swapChain.Reset();
    m_context.Reset();
    m_device.Reset();
}

}  // namespace xbv::gfx
