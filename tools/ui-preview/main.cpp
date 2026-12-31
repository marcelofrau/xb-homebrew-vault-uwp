// ui-preview: renders the real blade shell (src/XBVault/Ui) off-screen on the
// desktop and writes 1920x1080 PNGs, so UI work can be reviewed without a console.
//
//   UiPreview.exe [outDir] [fontsDir]
//
// Uses the live Emulation Revival catalog (falls back to <outDir>\catalog.json),
// a few fake installed packages and jobs, and scripted gamepad input per scene.
// Same Shell/Views/Draw code as the Xbox build; only App.cpp is replaced.
#include "pch.h"

#include "Core/Catalog.h"
#include "Gfx/TextureCache.h"
#include "Platform/Http.h"
#include "Platform/Paths.h"
#include "Services/Store.h"
#include "Ui/Fonts.h"
#include "Ui/Shell.h"
#include "Ui/Strings.h"
#include "Ui/Theme.h"

#include "imgui.h"
#include "backends/imgui_impl_dx11.h"

#include <cstdio>

using Microsoft::WRL::ComPtr;
using namespace xbv;

namespace {

struct Scene {
    const char* file;
    std::vector<input::Action> script;  // one action per frame, then the UI settles
    int settle = 100;                    // frames to let animations finish (mid-animation shots use fewer)
    const char* lang = "en";
    bool showUninstalling = false;       // marks the first installed package as actively uninstalling
    int usbMode = 0;                     // 0=normal list, 1=empty folder, 2=scanning
    bool relayOffline = false;           // simulate Companion Relay offline
    bool pcOnly = false;                 // show PC-only catalog messaging
};

bool ReadText(const std::wstring& path, std::string& out) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) return false;
    char buf[65536];
    size_t n;
    out.clear();
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    fclose(f);
    return !out.empty();
}

void WriteText(const std::wstring& path, const std::string& data) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"wb") == 0 && f) {
        fwrite(data.data(), 1, data.size(), f);
        fclose(f);
    }
}

bool SavePng(ID3D11Device* dev, ID3D11DeviceContext* ctx, ID3D11Texture2D* rt, const std::wstring& path) {
    D3D11_TEXTURE2D_DESC d{};
    rt->GetDesc(&d);
    d.Usage = D3D11_USAGE_STAGING;
    d.BindFlags = 0;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(dev->CreateTexture2D(&d, nullptr, &staging))) return false;
    ctx->CopyResource(staging.Get(), rt);
    D3D11_MAPPED_SUBRESOURCE m{};
    if (FAILED(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m))) return false;
    std::vector<uint8_t> px(static_cast<size_t>(d.Width) * d.Height * 4);
    for (UINT y = 0; y < d.Height; ++y) {
        const uint8_t* src = static_cast<const uint8_t*>(m.pData) + static_cast<size_t>(y) * m.RowPitch;
        uint8_t* dst = px.data() + static_cast<size_t>(y) * d.Width * 4;
        memcpy(dst, src, d.Width * 4);
        for (UINT x = 0; x < d.Width; ++x) dst[x * 4 + 3] = 255;  // opaque screenshot
    }
    ctx->Unmap(staging.Get(), 0);

    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> enc;
    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) ||
        FAILED(wic->CreateStream(&stream)) || FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) ||
        FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) ||
        FAILED(enc->Initialize(stream.Get(), WICBitmapEncoderNoCache)) || FAILED(enc->CreateNewFrame(&frame, nullptr)) ||
        FAILED(frame->Initialize(nullptr)) || FAILED(frame->SetSize(d.Width, d.Height)))
        return false;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    frame->SetPixelFormat(&fmt);
    if (FAILED(frame->WritePixels(d.Height, d.Width * 4, static_cast<UINT>(px.size()), px.data()))) return false;
    return SUCCEEDED(frame->Commit()) && SUCCEEDED(enc->Commit());
}

// Fake console state so every badge/state shows up in the screenshots.
svc::StoreSnapshot MakeSnapshot(const core::Catalog& cat) {
    svc::StoreSnapshot s;
    s.catalog = cat;
    s.catalogStatus = svc::CatalogStatus::Ready;
    s.stagingFreeBytes = 184ull << 30;
    s.relay.connected = true;
    s.relay.relayUrl = "http://10.0.0.42:8766";
    s.relay.token = "preview-token";
    s.relay.hostName = "Marcelo-PC";
    s.relay.platform = "desktop";
    s.relay.version = "3.0.0";
    s.relay.source = "push";

    int emus = 0;
    for (const auto& it : cat.items) {
        if (it.category != "Emulators" || emus >= 3) continue;
        core::InstalledPackage p;
        p.name = it.appId;
        p.displayName = it.title;
        p.familyName = it.appId + "_preview0000";
        p.fullName = it.appId + "_" + it.version + "_x64__preview0000";
        p.signature = core::SignatureKind::Developer;
        p.version = core::Version::Parse(it.version).value_or(core::Version{1, 0, 0, 0});
        if (emus == 1) p.version = core::Version{0, 1, 0, 0};  // older than the catalog => "Update available"
        s.installed.push_back(p);
        ++emus;
    }

    // Fake an unmatched sideloaded package too so Installed previews the generic placeholder banner + initials.
    {
        core::InstalledPackage custom;
        custom.name = "DevMode.CustomTestApp";
        custom.displayName = "Custom Dev Homebrew";
        custom.familyName = "DevMode.CustomTestApp_preview0000";
        custom.fullName = "DevMode.CustomTestApp_1.0.4.0_x64__preview0000";
        custom.signature = core::SignatureKind::Developer;
        custom.version = core::Version{1, 0, 4, 0};
        s.installed.push_back(custom);
    }

    auto findItem = [&](const char* needle) -> const core::CatalogItem* {
        for (const auto& it : cat.items)
            if (_stricmp(it.title.c_str(), needle) == 0 || _stricmp(it.id.c_str(), needle) == 0) return &it;
        for (const auto& it : cat.items)
            if (it.title.find(needle) != std::string::npos) return &it;
        return nullptr;
    };
    auto job = [&](int id, const char* title, svc::JobStage st, double stageProg, double overallProg, bool hasZip,
                   uint64_t done, uint64_t total, uint64_t bps, const char* msg) {
        svc::Job j;
        j.id = id;
        j.title = title;
        if (const auto* it = findItem(title)) {
            j.itemId = it->id;
            j.imageUrl = it->imageUrl;
        }
        j.stage = st;
        j.progress = stageProg;
        j.overallProgress = overallProg;
        j.hasExtractStep = hasZip;
        j.bytesDone = done;
        j.bytesTotal = total;
        j.speedBytesPerSec = bps;
        j.message = msg;
        s.jobs.push_back(j);
    };
    job(1, "GZDoom", svc::JobStage::Cancelled, 0.0, 0.14, false, 0, 0, 0, "Cancelled");
    job(2, "ScummVM", svc::JobStage::Done, 1.0, 1.0, true, 0, 0, 0, "Installed");
    job(3, "Celeste Classic", svc::JobStage::Failed, 0.0, 0.0, false, 0, 0, 0,
        "Already installed with a different package or publisher — press A to uninstall and reinstall cleanly. [0x80073CFB]");
    s.jobs.back().conflictPackageFullName = "CelesteClassic_1.0.2.0_x64__preview0000";
    job(4, "Ymir", svc::JobStage::Installing, 0.62, 0.89, true, 0, 0, 0, "Ymir_0.4.4.1440_x64.msix");
    job(5, "PPSSPP", svc::JobStage::Extracting, 0.64, 0.66, true, 48ull << 20, 75ull << 20, 0,
        "PPSSPP_2.0.2_x64.msix");
    job(6, "Azahar", svc::JobStage::Downloading, 0.41, 0.30, false, 61ull << 20, 148ull << 20, 18874368,
        "Azahar_0.2126.2.1.msix");

    // A newer release of this app, so the update badge / Settings / About states show.
    s.self.state = svc::SelfUpdate::State::Available;
    s.self.current = "0.9.0.1";
    s.self.latest = "0.9.1.0";

    // Fake USB scan results.
    s.scannedLocal = true;
    auto file = [&](const wchar_t* path, const char* name, const char* where, uint64_t mb) {
        s.localPackages.push_back({path, name, where, mb << 20});
    };
    file(L"E:\\xb-vault\\install\\Ymir_0.4.4.1440_x64.msix", "Ymir_0.4.4.1440_x64.msix", "E:\\xb-vault\\install", 38);
    file(L"E:\\xb-vault\\install\\RetroArch-UWP_1.22.2_x64.zip", "RetroArch-UWP_1.22.2_x64.zip",
         "E:\\xb-vault\\install", 412);
    file(L"E:\\xb-vault\\install\\gopher64_1.2.6.925_x64.msixbundle", "gopher64_1.2.6.925_x64.msixbundle",
         "E:\\xb-vault\\install", 61);
    return s;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    const std::wstring outDir = argc > 1 ? argv[1] : L"out\\preview";
    const std::wstring fontsDir = argc > 2 ? argv[2] : L"src\\XBVault\\Assets\\Fonts";
    paths::EnsureDirectory(outDir);

    // Catalog: live, else the copy from the last run.
    core::Catalog catalog;
    std::string err, body;
    const auto resp = net::GetString(core::kCatalogUrl);
    if (resp.ok) {
        body = resp.body;
        WriteText(outDir + L"\\catalog.json", body);
    } else {
        fprintf(stderr, "catalog fetch failed (%s), using cached copy\n", resp.error.c_str());
        ReadText(outDir + L"\\catalog.json", body);
    }
    if (!core::ParseCatalog(body, catalog, err)) {
        fprintf(stderr, "no catalog: %s\n", err.c_str());
        return 1;
    }
    printf("catalog: %zu items\n", catalog.items.size());

    // Off-screen D3D11 target.
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                                 D3D11_SDK_VERSION, &dev, nullptr, &ctx))) {
        fprintf(stderr, "D3D11CreateDevice failed\n");
        return 1;
    }
    D3D11_TEXTURE2D_DESC td{};
    td.Width = 1920;
    td.Height = 1080;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> rt;
    ComPtr<ID3D11RenderTargetView> rtv;
    dev->CreateTexture2D(&td, nullptr, &rt);
    dev->CreateRenderTargetView(rt.Get(), nullptr, &rtv);

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1920, 1080);
    const ui::Fonts fonts = ui::LoadFonts(paths::ToUtf8(fontsDir), ui::theme::kFontBody);
    ImGui_ImplDX11_Init(dev.Get(), ctx.Get());

    // Brand assets and locales sit next to the fonts (Assets/Brand and Assets/Lang).
    ui::InitLanguages(fontsDir + L"\\..\\Lang");
    const std::string logoUrl = "file:" + paths::ToUtf8(fontsDir) + "\\..\\Brand\\xbvault-logo.png";
    const std::string placeholderUrl = "file:" + paths::ToUtf8(fontsDir) + "\\..\\Brand\\placeholder-banner.jpg";
    const std::string erLogoUrl = "file:" + paths::ToUtf8(fontsDir) + "\\..\\Brand\\emulation-revival-logo.png";
    gfx::TextureCache textures;
    textures.Init(dev.Get(), outDir + L"\\image-cache");
    svc::Store store;
    store.InjectSnapshotForPreview(MakeSnapshot(catalog));

    // Tab index of "Emulators" in the Browse strip (0 = All).
    int emuTab = 0;
    const auto cats = catalog.Categories();
    for (size_t i = 0; i < cats.size(); ++i)
        if (cats[i] == "Emulators") emuTab = static_cast<int>(i) + 1;

    using A = input::Action;
    // Blades: Browse(0) Installed(1) Downloads(2) Settings(3) About(4). Browse tabs: Featured(0) All(1) cats(2..).
    std::vector<A> browseEmus;
    for (int i = 0; i < emuTab + 1; ++i) browseEmus.push_back(A::NextTab);  // +1: Featured and All come first
    std::vector<A> details = browseEmus;
    details.push_back(A::Right);
    details.push_back(A::Accept);
    std::vector<A> detailsLinks = details;
    detailsLinks.push_back(A::Down);  // focus first link (Ko-fi · DanP142) inside Details

    const std::vector<Scene> scenes = {
        {"01-browse-featured.png", {}},
        {"02-browse-featured-row.png", {A::Down, A::Right}},
        {"03-browse-emulators.png", browseEmus},
        {"04-details.png", details},
        {"05-installed.png", {A::NextBlade, A::Right}},
        {"06-downloads.png", {A::NextBlade, A::NextBlade}},
        {"07-settings.png", {A::NextBlade, A::NextBlade, A::NextBlade}},
        {"08-about.png", {A::NextBlade, A::NextBlade, A::NextBlade, A::NextBlade}},
        {"09-install-url.png", {A::NextBlade, A::NextBlade, A::NextBlade, A::Down, A::Down, A::Accept, A::Down, A::Down, A::Accept, A::Right, A::Right, A::Down}},
        {"10-install-usb.png", {A::NextBlade, A::NextBlade, A::NextBlade, A::Down, A::Down, A::Accept, A::Down, A::Down, A::Down, A::Accept, A::Down}},
        {"11-installed-details.png", {A::NextBlade, A::Right, A::Menu}},
        {"12-installed-confirm-uninstall.png", {A::NextBlade, A::Search}},
        {"13-blade-slide-midway.png", {A::NextBlade}, 9},
        {"14-qr-link.png", {A::Secondary}},
        {"15-browse-tabs.png", {A::Up, A::Right, A::Right}},
        {"16-browse-search-keyboard.png", {A::Search}},
        // Y opens search keyboard (cursor starts at 'q' row 1 col 0): type "mar" then submit via Menu.
        {"17-browse-search-filtered.png",
         {A::Search, A::Down, A::Down, A::Right, A::Right, A::Right, A::Right, A::Right, A::Right, A::Accept,
          A::Up, A::Left, A::Left, A::Left, A::Left, A::Left, A::Left, A::Accept,
          A::Up, A::Right, A::Right, A::Right, A::Accept, A::Menu}},
        {"18-settings-appearance.png", {A::NextBlade, A::NextBlade, A::NextBlade, A::Down, A::Accept}},
        {"19-settings-system.png", {A::NextBlade, A::NextBlade, A::NextBlade, A::Down, A::Down, A::Down, A::Accept}},
        {"20-details-links.png", detailsLinks},
        {"21-settings-pt-br.png", {A::NextBlade, A::NextBlade, A::NextBlade, A::Down, A::Accept}, 100, "pt-BR"},
        {"22-about-es.png", {A::NextBlade, A::NextBlade, A::NextBlade, A::NextBlade}, 100, "es"},
        {"23-settings-fr.png", {A::NextBlade, A::NextBlade, A::NextBlade, A::Down, A::Accept}, 100, "fr"},
        {"24-about-it.png", {A::NextBlade, A::NextBlade, A::NextBlade, A::NextBlade}, 100, "it"},
        {"25-browse-de.png", {}, 100, "de"},
        {"26-boot-intro-midway.png", {}, 24, "en"},
        {"27-details-uninstalling.png", {A::NextBlade, A::Menu}, 100, "pt-BR", true},
        {"28-install-usb-empty.png", {A::NextBlade, A::NextBlade, A::NextBlade, A::Down, A::Down, A::Accept, A::Down, A::Down, A::Down, A::Accept}, 100, "pt-BR", false, 1},
        {"29-install-usb-scanning.png", {A::NextBlade, A::NextBlade, A::NextBlade, A::Down, A::Down, A::Accept, A::Down, A::Down, A::Down, A::Accept}, 100, "pt-BR", false, 2},
        {"30-settings-install-relay.png", {A::NextBlade, A::NextBlade, A::NextBlade, A::Down, A::Down, A::Accept}, 100, "pt-BR", false, 0, false},
        {"31-details-relay-offline.png", details, 100, "pt-BR", false, 0, true},
        {"32-relay-guide-qr.png", {A::NextBlade, A::NextBlade, A::NextBlade, A::Down, A::Down, A::Accept, A::Down, A::Accept}, 100, "pt-BR", false, 0, true},
        // Downloads: jobs shown newest-first (Azahar[0], PPSSPP[1], Ymir[2], Celeste Classic[3]) -> Down x3 selects failed conflict card, A arms confirm!
        {"33-downloads-clean-reinstall.png", {A::NextBlade, A::NextBlade, A::Down, A::Down, A::Down, A::Accept}, 40, "pt-BR", false, 0, false},
        {"34-details-pc-only.png", details, 100, "pt-BR", false, 0, true, true},
        {"35-pc-project-qr.png", [&] { auto s = details; s.push_back(A::Accept); return s; }(), 100, "pt-BR", false, 0, true, true},
    };

    // Warm the image cache once (all art the scenes can show).
    {
        ui::Shell warm;
        warm.Init(&store, &textures, fonts);
        warm.SetBrandLogo(logoUrl);
        warm.SetPlaceholderArt(placeholderUrl);
        warm.SetEmulationRevivalLogo(erLogoUrl);
        const double t0 = static_cast<double>(GetTickCount64()) / 1000.0;
        for (int frame = 0; frame < 600; ++frame) {
            io.DeltaTime = 1.0f / 60.0f;
            textures.Get(logoUrl);
            textures.Get(placeholderUrl);
            textures.Get(erLogoUrl);
            for (const auto& it : catalog.items) textures.Get(it.imageUrl);
            ImGui_ImplDX11_NewFrame();
            ImGui::NewFrame();
            warm.Frame(input::Actions{}, frame / 60.0, true);
            ImGui::Render();
            ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
            size_t pending = (textures.Get(logoUrl) == ImTextureID_Invalid && !textures.Failed(logoUrl)) ? 1 : 0;
            pending += (textures.Get(placeholderUrl) == ImTextureID_Invalid && !textures.Failed(placeholderUrl)) ? 1 : 0;
            pending += (textures.Get(erLogoUrl) == ImTextureID_Invalid && !textures.Failed(erLogoUrl)) ? 1 : 0;
            for (const auto& it : catalog.items)
                if (textures.Get(it.imageUrl) == ImTextureID_Invalid && !textures.Failed(it.imageUrl)) ++pending;
            if (pending == 0) break;
            if (static_cast<double>(GetTickCount64()) / 1000.0 - t0 > 60.0) break;
            Sleep(30);
        }
        size_t failed = 0;
        for (const auto& it : catalog.items) failed += textures.Failed(it.imageUrl) ? 1 : 0;
        printf("images: %zu failed to load/decode\n", failed);
    }

    const auto baseSnap = *store.Snapshot();
    for (const Scene& sc : scenes) {
        svc::StoreSnapshot snapCopy = baseSnap;
        if (sc.pcOnly)
            for (auto& item : snapCopy.catalog.items) item.compatibility = "Desktop";
        if (sc.showUninstalling && !snapCopy.installed.empty())
            snapCopy.uninstallingPackages.insert(snapCopy.installed[0].fullName);
        if (sc.usbMode == 1) {
            snapCopy.localPackages.clear();
            snapCopy.scanningLocal = false;
            snapCopy.scannedLocal = true;
        } else if (sc.usbMode == 2) {
            snapCopy.localPackages.clear();
            snapCopy.scanningLocal = true;
            snapCopy.scannedLocal = false;
        }
        if (sc.relayOffline) {
            snapCopy.relay = core::RelayInfo{};
        }
        store.InjectSnapshotForPreview(std::move(snapCopy));
        ui::SetLanguage(sc.lang ? sc.lang : "en");
        ui::Shell shell;
        shell.Init(&store, &textures, fonts);
        shell.SetBrandLogo(logoUrl);
        shell.SetPlaceholderArt(placeholderUrl);
        shell.SetEmulationRevivalLogo(erLogoUrl);
        const int settle = sc.settle;
        const int total = static_cast<int>(sc.script.size()) * 2 + settle;
        for (int frame = 0; frame <= total; ++frame) {
            input::Actions in{};
            // Inputs on even frames so each press is a fresh edge.
            if (frame % 2 == 0 && frame / 2 < static_cast<int>(sc.script.size()))
                in.pressed[static_cast<int>(sc.script[static_cast<size_t>(frame / 2)])] = true;
            io.DeltaTime = 1.0f / 60.0f;
            ImGui_ImplDX11_NewFrame();
            ImGui::NewFrame();
            shell.Frame(in, 1.0 + frame / 60.0, true);
            ImGui::Render();
            const float clear[4] = {0.02f, 0.06f, 0.09f, 1.0f};
            ID3D11RenderTargetView* v = rtv.Get();
            ctx->OMSetRenderTargets(1, &v, nullptr);
            ctx->ClearRenderTargetView(v, clear);
            D3D11_VIEWPORT vp{0, 0, 1920, 1080, 0, 1};
            ctx->RSSetViewports(1, &vp);
            ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        }
        const std::wstring path = outDir + L"\\" + paths::ToWide(sc.file);
        printf("%s %s\n", SavePng(dev.Get(), ctx.Get(), rt.Get(), path) ? "wrote" : "FAILED", sc.file);
    }

    textures.Shutdown();
    ImGui_ImplDX11_Shutdown();
    ImGui::DestroyContext();
    return 0;
}
