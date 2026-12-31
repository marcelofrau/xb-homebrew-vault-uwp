#include "pch.h"
#include "Ui/Shell.h"
#include "Gfx/TextureCache.h"
#include "Platform/Log.h"
#include "Platform/PackageService.h"
#include "Platform/Paths.h"
#include "Ui/BladeArt.h"
#include "Ui/Strings.h"
#include "Ui/Theme.h"

#if __has_include("xbv_version.g.h")
#include "xbv_version.g.h"
#endif
#ifndef XBV_VERSION_STRING
#define XBV_VERSION_STRING "0.0.0.0"
#endif

#include <cmath>

namespace xbv::ui {

using draw::Rect;
using input::Action;
namespace th = theme;

namespace {

const S kBladeNames[] = {S::BladeBrowse, S::BladeInstalled, S::BladeDownloads, S::BladeSettings, S::BladeAbout};

ImU32 WithAlpha(ImU32 c, int a) { return (c & ~IM_COL32_A_MASK) | (static_cast<ImU32>(a) << IM_COL32_A_SHIFT); }

}  // namespace

void Shell::Init(svc::Store* store, gfx::TextureCache* textures, const Fonts& fonts) {
    m_store = store;
    m_textures = textures;
    m_f = fonts;
}

Shell::UiState Shell::GetUiState() const {
    UiState s;
    s.blade = m_blade;
    s.bladeName = (m_blade >= 0 && m_blade < BladeCount) ? T(kBladeNames[m_blade]) : "";
    s.browseTab = m_tab;
    s.homeRow = m_homeRow;
    s.homeCol = m_homeCol;
    s.browseIndex = m_browseIndex;
    s.installedIndex = m_vaultIndex;
    s.downloadsIndex = m_downloadsIndex;
    s.settingsIndex = m_settingsIndex;
    s.detailsItem = m_detailsItem;
    if (m_detailsItem >= 0 && m_store) {
        const auto snap = m_store->Snapshot();
        if (static_cast<size_t>(m_detailsItem) < snap->catalog.items.size())
            s.detailsItemId = snap->catalog.items[static_cast<size_t>(m_detailsItem)].id;
    }
    s.keyboardOpen = m_keyboard.IsOpen();
    s.keyboardText = m_keyboard.Text();
    s.usbOpen = m_usbOpen;
    s.usbIndex = m_usbIndex;
    s.armedUninstall = m_armedUninstall;
    return s;
}

void Shell::RemoteNavigate(int blade, int tab, const std::string& detailsId, bool openKeyboard, bool openUsb) {
    if (blade >= 0 && blade < BladeCount) {
        m_blade = blade;
        m_lastBlade = blade;
        m_detailsItem = -1;
        m_keyboard.Close();
        m_usbOpen = false;
        m_armedUninstall.clear();
    }
    if (tab >= 0) {
        m_tab = tab;
        m_browseIndex = 0;
    }
    if (!detailsId.empty() && m_store) {
        const auto snap = m_store->Snapshot();
        for (size_t i = 0; i < snap->catalog.items.size(); ++i) {
            const auto& it = snap->catalog.items[i];
            if (_stricmp(it.id.c_str(), detailsId.c_str()) == 0 || _stricmp(it.title.c_str(), detailsId.c_str()) == 0) {
                m_detailsItem = static_cast<int>(i);
                break;
            }
        }
    }
    if (openKeyboard) {
        m_blade = Settings;
        m_lastBlade = Settings;
        m_usbOpen = false;
        m_keyboard.Open(T(S::UrlTitle), "https://");
    } else if (openUsb) {
        m_blade = Settings;
        m_lastBlade = Settings;
        m_keyboard.Close();
        m_usbOpen = true;
        m_usbIndex = 0;
        if (m_store) m_store->ScanLocalPackages();
    }
}

void Shell::PlaySfx(audio::Sfx sfx, float pitch) {
    if (m_audio) m_audio->Play(sfx, pitch);
}

void Shell::ApplySettings(const core::AppSettings& next) {
    if (m_store) m_store->UpdateSettings(next);
    if (m_audio) m_audio->ApplySettings(next);
    SetLanguage(next.language);
}

void Shell::Frame(const input::Actions& in, double time, bool gamepadConnected) {
    const auto snapPtr = m_store->Snapshot();  // keep alive for the whole frame
    Ctx c;
    c.snap = snapPtr.get();
    c.in = &in;
    c.dl = ImGui::GetForegroundDrawList();
    c.time = time;
    c.dt = ImGui::GetIO().DeltaTime;
    m_suppressGenericSfx = false;
    blade::NotePresses(in, time);

    // Watch install jobs to play celebratory/error audio chimes when a job finishes.
    for (const auto& j : c.snap->jobs) {
        auto [it, inserted] = m_seenJobStages.try_emplace(j.id, j.stage);
        if (!inserted && it->second != j.stage) {
            it->second = j.stage;
            if (j.stage == svc::JobStage::Done) PlaySfx(audio::Sfx::Success);
            else if (j.stage == svc::JobStage::Failed) PlaySfx(audio::Sfx::Error);
        }
    }

    // Proactively prefetch all catalog images to disk cache & GPU in the background
    // as soon as the catalog loads (featured/recent items first, lower priority than
    // visible cards).
    if (m_textures && !c.snap->catalog.items.empty() &&
        (c.snap->catalogSerial != m_prefetchedCatalogSerial ||
         c.snap->catalog.items.size() != m_prefetchedCatalogCount)) {
        m_prefetchedCatalogSerial = c.snap->catalogSerial;
        m_prefetchedCatalogCount = c.snap->catalog.items.size();
        std::vector<std::string> urls;
        urls.reserve(c.snap->catalog.items.size() + 3);
        if (!m_logoUrl.empty()) urls.push_back(m_logoUrl);
        if (!m_placeholderUrl.empty()) urls.push_back(m_placeholderUrl);
        if (!m_erLogoUrl.empty()) urls.push_back(m_erLogoUrl);
        for (int idx : RecentItems(*c.snap, 24))
            if (!c.snap->catalog.items[static_cast<size_t>(idx)].imageUrl.empty())
                urls.push_back(c.snap->catalog.items[static_cast<size_t>(idx)].imageUrl);
        for (const auto& it : c.snap->catalog.items)
            if (!it.imageUrl.empty()) urls.push_back(it.imageUrl);
        m_textures->Prefetch(urls);
    }

    // Sub-pages only take input from the frame after they open, so the A press
    // that opens one is not also handled by it.
    m_detailsLive = m_detailsItem >= 0;
    m_keyboardLive = m_keyboard.IsOpen();
    m_searchKeyboardLive = m_searchKeyboard.IsOpen();
    m_usbLive = m_usbOpen;
    m_qrLive = m_qrOpen;
    c.overlayOpen = m_qrOpen;

    // Like the reference (setPage + clamp), LB/RB stop at the first/last blade.
    const int prevBlade = m_blade;
    if (!m_qrOpen && in.Has(Action::PrevBlade)) m_blade = (std::max)(0, m_blade - 1);
    if (!m_qrOpen && in.Has(Action::NextBlade)) m_blade = (std::min)(BladeCount - 1, m_blade + 1);
    if (m_blade != prevBlade) {
        XBV_LOG_DEBUG("ui: blade switch %d -> %d (%s)", prevBlade, m_blade, T(kBladeNames[m_blade]));
        PlaySfx(m_blade < prevBlade ? audio::Sfx::BladeLeft : audio::Sfx::BladeRight);
    }
    if (m_blade != m_lastBlade) {  // leaving a blade closes its sub-pages
        m_detailsItem = -1;
        m_detailsLastItem = -1;
        m_detailsLinkIndex = -1;
        m_keyboard.Close();
        m_searchKeyboard.Close();
        m_usbOpen = false;
        m_settingsZone = 0;  // always enter Settings on the category sidebar
        m_armedUninstall.clear();
        m_detailsLive = m_keyboardLive = m_searchKeyboardLive = m_usbLive = false;
        m_lastBlade = m_blade;
    }
    if (!m_armedUninstall.empty() && time > m_armedUntil) m_armedUninstall.clear();

    // Blade slide + palette crossfade (also picks up jumps made by views last frame).
    auto palOf = [](int b) {
        const auto& p = th::kPal[b];
        return blade::Palette{p[0], p[1], p[2], p[3], p[4]};
    };
    m_now = time;
    if (!m_animInit) {
        m_bladeTween.Snap(static_cast<float>(m_blade));
        m_palFrom = m_palTo = m_pal = palOf(m_blade);
        m_introWaitStart = time;
        m_animInit = true;
    }
    if (m_introStart < 0.0) {
        const bool logoReady = m_logoUrl.empty() || !m_textures ||
                               m_textures->Get(m_logoUrl) != ImTextureID_Invalid || m_textures->Failed(m_logoUrl);
        if (logoReady || (time - m_introWaitStart) >= 0.4) m_introStart = time;
    }
    if (m_bladeTween.to != static_cast<float>(m_blade)) {
        m_palFrom = m_pal;
        m_palTo = palOf(m_blade);
        m_palTween.from = 0.0f;
        m_palTween.to = 1.0f;
        m_palTween.start = time;
        m_bladeTween.Set(static_cast<float>(m_blade), time);
    }
    {
        const float t = m_palTween.start < 0.0 ? 1.0f : m_palTween.Progress(time);
        auto mix = [&](ImU32 a, ImU32 b) {
            auto ch = [&](int sh) {
                const float x = static_cast<float>((a >> sh) & 0xFF), y = static_cast<float>((b >> sh) & 0xFF);
                return static_cast<ImU32>(x + (y - x) * t + 0.5f) << sh;
            };
            return ch(IM_COL32_R_SHIFT) | ch(IM_COL32_G_SHIFT) | ch(IM_COL32_B_SHIFT) | IM_COL32_A_MASK;
        };
        m_pal = {mix(m_palFrom.color, m_palTo.color), mix(m_palFrom.light, m_palTo.light), mix(m_palFrom.mid, m_palTo.mid),
                 mix(m_palFrom.dark, m_palTo.dark), mix(m_palFrom.ink, m_palTo.ink)};
    }

    // Page-enter animation whenever the visible page changes (blade, tab, sub-page).
    {
        const std::string key = std::to_string(m_blade) + "/" + (m_blade == Browse ? std::to_string(m_tab) : "") + "/" +
                                std::to_string(m_detailsItem) + "/" + (m_keyboard.IsOpen() ? "k" : "") +
                                (m_searchKeyboard.IsOpen() ? "s" : "") + (m_usbOpen ? "u" : "");
        if (key != m_pageKey) {
            const int oldBlade = m_pageKey.empty() ? m_blade : std::atoi(m_pageKey.c_str());
            m_pageDir = m_blade < oldBlade ? -1.0f : 1.0f;
            m_pageKey = key;
            m_pageTween.duration = 0.38f;  // reference: panel-enter 380 ms ease-out
            m_pageTween.ease = &anim::EaseOut;
            m_pageTween.from = 0.0f;
            m_pageTween.to = 1.0f;
            m_pageTween.start = time;
            m_focusGlide.valid = false;  // the highlight jumps with the new page
        }
    }

    constexpr float kIntroDuration = 1.15f;
    const float introElapsed = m_introStart >= 0.0 ? static_cast<float>(time - m_introStart) : 0.0f;
    const bool inIntro = introElapsed >= 0.0f && introElapsed < kIntroDuration;

    DrawBackground(c.dl, c.time);
    const int bladesStart = c.dl->VtxBuffer.Size;
    Rect content{};
    DrawBlades(c.dl, content, c.snap->settings.animatedBg);
    c.area = content;

    const int contentStart = c.dl->VtxBuffer.Size;
    switch (m_blade) {
        case Browse: BrowseView(c); break;
        case Installed: InstalledView(c); break;
        case Downloads: DownloadsView(c); break;
        case Settings: SettingsView(c); break;
        case About: AboutView(c); break;
        default: break;
    }

    // Play tactile UI sound effects for gamepad actions unless the active view already played a custom cue.
    if (!m_suppressGenericSfx && m_blade == prevBlade) {
        const bool kbOpen = m_keyboardLive || m_searchKeyboardLive;
        if (in.Has(Action::PrevTab) || in.Has(Action::NextTab)) {
            PlaySfx(audio::Sfx::TabSwitch);
        } else if (in.Has(Action::Accept)) {
            PlaySfx(kbOpen ? audio::Sfx::KeyTap : audio::Sfx::Accept);
        } else if (in.Has(Action::Back)) {
            PlaySfx(audio::Sfx::Back);
        } else if (in.Has(Action::Secondary) || in.Has(Action::Search) || in.Has(Action::Menu) || in.Has(Action::View)) {
            PlaySfx(kbOpen ? audio::Sfx::KeyTap : audio::Sfx::Action);
        } else if (in.Has(Action::Up) || in.Has(Action::Down) || in.Has(Action::Left) || in.Has(Action::Right)) {
            PlaySfx(audio::Sfx::Focus);
        }
    }
    if (c.hasFocus) {  // one luminous highlight that glides between focused items
        m_focusGlide.To(c.focus, c.focusRounding, c.dt, 22.0f);
        const Rect& g = m_focusGlide.r;
        const ImU32 glow1 = (m_pal.light & ~IM_COL32_A_MASK) | (0x55u << IM_COL32_A_SHIFT);
        const ImU32 glow2 = (m_pal.light & ~IM_COL32_A_MASK) | (0x24u << IM_COL32_A_SHIFT);
        c.dl->AddRect(ImVec2(g.min.x - 5, g.min.y - 5), ImVec2(g.max.x + 5, g.max.y + 5), glow2, m_focusGlide.rounding + 5.0f, 3.0f);
        c.dl->AddRect(ImVec2(g.min.x - 2, g.min.y - 2), ImVec2(g.max.x + 2, g.max.y + 2), glow1, m_focusGlide.rounding + 2.0f, 2.0f);
        c.dl->AddRectFilled(g.min, g.max, IM_COL32(255, 255, 255, 0x16), m_focusGlide.rounding);
        c.dl->AddRect(g.min, g.max, IM_COL32(255, 255, 255, 0xF2), m_focusGlide.rounding, 3.0f);
    }
    {
        const float e = m_pageTween.Progress(time);
        anim::Transform(c.dl, contentStart, ImVec2((1.0f - e) * 48.0f * m_pageDir, 0.0f), e);
    }
    if (inIntro) {
        const float bodyT = (std::clamp)((introElapsed - 0.24f) / 0.62f, 0.0f, 1.0f);
        const float bodyE = anim::EaseOut(bodyT);
        anim::Transform(c.dl, bladesStart, ImVec2(0.0f, (1.0f - bodyE) * 26.0f), bodyE, 0.972f + 0.028f * bodyE,
                        ImVec2(th::kWidth * 0.5f, th::kHeight * 0.5f));
    }
    if (m_blade != m_lastBlade) {  // a view jumped to another blade (e.g. Install -> Downloads)
        m_detailsItem = -1;
        m_keyboard.Close();
        m_usbOpen = false;
        m_lastBlade = m_blade;
    }

    // Short black -> transparent fades where the blades meet the bars, flush with
    // both dark bar seams so the blades read as sliding *inside* the frame.
    {
        const float top = th::kTopBarH, bottom = th::kHeight - th::kBottomBarH, h = 20.0f;
        const float seamA = inIntro ? anim::EaseOut((std::clamp)((introElapsed - 0.28f) / 0.45f, 0.0f, 1.0f)) : 1.0f;
        c.dl->AddRectFilledMultiColor(ImVec2(0, top), ImVec2(th::kWidth, top + h),
                                      IM_COL32(0, 0, 0, static_cast<int>(165 * seamA)),
                                      IM_COL32(0, 0, 0, static_cast<int>(165 * seamA)), IM_COL32(0, 0, 0, 0),
                                      IM_COL32(0, 0, 0, 0));
        c.dl->AddRectFilledMultiColor(ImVec2(0, bottom - h), ImVec2(th::kWidth, bottom + 1.0f), IM_COL32(0, 0, 0, 0),
                                      IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, static_cast<int>(185 * seamA)),
                                      IM_COL32(0, 0, 0, static_cast<int>(185 * seamA)));
    }

    {
        const int hdrStart = c.dl->VtxBuffer.Size;
        DrawHeader(c, gamepadConnected, /*hideLogo=*/inIntro && introElapsed < 0.72f);
        if (inIntro) {
            const float hdrT = (std::clamp)((introElapsed - 0.20f) / 0.48f, 0.0f, 1.0f);
            const float hdrE = anim::EaseBlade(hdrT);
            anim::Transform(c.dl, hdrStart, ImVec2(0.0f, -(1.0f - hdrE) * 48.0f), hdrE);
        }
    }
    DrawQrOverlay(c);
    {
        const int botStart = c.dl->VtxBuffer.Size;
        DrawHints(c);
        if (inIntro) {
            const float botT = (std::clamp)((introElapsed - 0.28f) / 0.48f, 0.0f, 1.0f);
            const float botE = anim::EaseBlade(botT);
            anim::Transform(c.dl, botStart, ImVec2(0.0f, (1.0f - botE) * 44.0f), botE);
        }
    }
    if (inIntro) DrawIntroOverlay(c, introElapsed);
    DrawToast(c);
}

void Shell::DrawLogo(ImDrawList* dl, ImVec2 center, float size, double time) {
    (void)time;
    ImVec2 texSize;
    const ImTextureID tex = m_logoUrl.empty() ? ImTextureID_Invalid : m_textures->Get(m_logoUrl, &texSize);
    if (tex != ImTextureID_Invalid) {
        const float h = size * 0.5f;
        dl->AddImage(ImTextureRef(tex), ImVec2(center.x - h, center.y - h), ImVec2(center.x + h, center.y + h));
    } else if (m_logoUrl.empty() || !m_textures || m_textures->Failed(m_logoUrl)) {
        // Minimal brand orb only if the packaged PNG is genuinely missing (never flash
        // a placeholder while async WIC decode is still in flight on frame 0).
        const float r = size * 0.46f;
        dl->AddCircleFilled(center, r, IM_COL32(0x16, 0x38, 0x1A, 255), 32);
        dl->AddCircle(center, r, IM_COL32(0x98, 0xE0, 0x34, 220), 32, 2.5f);
    }
}

float Shell::Hot(int key, bool on, float dt) {
    float& h = m_hot[key];
    h = anim::Damp(h, on ? 1.0f : 0.0f, 14.0f, dt);
    return h;
}

float Shell::ImageAlpha(const std::string& url, bool ready, double now) {
    if (!ready) return 0.0f;
    auto [it, inserted] = m_imageReadyAt.try_emplace(url, now);
    return (std::min)(1.0f, static_cast<float>((now - it->second) / 0.35));
}

bool Shell::ArmOrConfirmUninstall(const std::string& fullName, double time) {
    if (m_armedUninstall == fullName && time <= m_armedUntil) {
        m_store->Uninstall(fullName);
        m_armedUninstall.clear();
        return true;
    }
    m_armedUninstall = fullName;
    m_armedUntil = time + 4.0;
    return false;
}

// ------------------------------------------------------------------ chrome

void Shell::DrawBackground(ImDrawList* dl, double time) {
    (void)time;
    // Deep obsidian canvas behind the curved blade ribbons.
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(th::kWidth, th::kHeight), IM_COL32(0x0B, 0x11, 0x15, 255));
}

void Shell::DrawBlades(ImDrawList* dl, Rect& content, bool animatedBg) {
    // Sleek modern curved blades: every blade keeps its own vibrant color even
    // when stacked. Position interpolates smoothly with the 420 ms blade curve.
    const float pos = (std::clamp)(m_bladeTween.Value(m_now), 0.0f,
                                   static_cast<float>(BladeCount - 1));
    const int k0 = static_cast<int>(std::floor(pos));
    const int k1 = (std::min)(BladeCount - 1, k0 + 1);
    const float f = pos - static_cast<float>(k0);
    const float R = blade::kRail;
    const float y0 = th::kTopBarH - 2.0f, y1 = th::kHeight - th::kBottomBarH + 2.0f;

    auto palOf = [](int b) {
        const auto& p = th::kPal[b];
        return blade::Palette{p[0], p[1], p[2], p[3], p[4]};
    };
    auto slotAt = [&](int i, int k) {
        return i <= k ? th::kBladePad + i * R : th::kWidth - th::kBladePad - (BladeCount - i) * R;
    };
    auto slotX = [&](int i) { return slotAt(i, k0) + (slotAt(i, k1) - slotAt(i, k0)) * f; };
    auto mirrored = [&](int i) { return f < 0.5f ? i > k0 : i > k1; };
    const float pageL0 = slotAt(k0, k0) + R, pageL1 = slotAt(k1, k1) + R;
    const float pageR0 = th::kWidth - th::kBladePad - (BladeCount - 1 - k0) * R;
    const float pageR1 = th::kWidth - th::kBladePad - (BladeCount - 1 - k1) * R;
    const Rect page{ImVec2(pageL0 + (pageL1 - pageL0) * f, y0), ImVec2(pageR0 + (pageR1 - pageR0) * f, y1)};
    blade::Page(dl, page, m_pal, m_now, animatedBg);

    // z-order back -> front: active blade first over the page, then each stack
    // inner -> outer so outer curved ribbons cast a soft shadow onto inner ones.
    const int active = m_blade;
    blade::Draw(dl, slotX(active), y0, y1, mirrored(active), palOf(active), true, m_f.displayBold, th::kFontBladeLabel,
                T(kBladeNames[active]));
    for (int i = BladeCount - 1; i >= 0; --i)
        if (i != active && !mirrored(i))
            blade::Draw(dl, slotX(i), y0, y1, false, palOf(i), false, m_f.displayBold, th::kFontBladeLabel, T(kBladeNames[i]));
    for (int i = 0; i < BladeCount; ++i)
        if (i != active && mirrored(i))
            blade::Draw(dl, slotX(i), y0, y1, true, palOf(i), false, m_f.displayBold, th::kFontBladeLabel, T(kBladeNames[i]));

    // Content: inside the page, clear of the curved bow overhang, inside TV title-safe.
    content.min = ImVec2((std::max)(page.min.x + blade::kOverflow + 28.0f, th::kSafeX), th::kTopBarH + 24.0f);
    content.max = ImVec2((std::min)(page.max.x - blade::kOverflow - 28.0f, th::kWidth - th::kSafeX),
                         th::kHeight - th::kBottomBarH - 22.0f);
}

void Shell::DrawHeader(Ctx& c, bool gamepadConnected, bool hideLogo) {
    (void)gamepadConnected;
    // Fixed full-width title bar styled after the app's brand art (dark forest-green
    // backdrop, lime "XB HOMEBREW" over crisp white "VAULT", high-contrast light
    // section header, and free space + app version on the right).
    ImDrawList* dl = c.dl;
    blade::TopBar(dl, Rect{ImVec2(0, 0), ImVec2(th::kWidth, th::kTopBarH)}, m_pal);
    const ImU32 fg = IM_COL32(0xF6, 0xFA, 0xF5, 255);
    const ImU32 fgSoft = IM_COL32(0xB8, 0xD4, 0xB4, 255);
    const ImU32 lime = IM_COL32(0xA4, 0xE6, 0x38, 255);
    const ImU32 verCol = IM_COL32(0x9E, 0xD8, 0x6C, 255);
    const float y = 20.0f;

    if (!hideLogo) DrawLogo(dl, ImVec2(th::kSafeX + 30.0f, y + 32.0f), 64.0f, c.time);
    float x = th::kSafeX + 76.0f;
    const float wTop = draw::TrackedText(dl, m_f.displayBold, 18.0f, ImVec2(x + 2.0f, y + 2.0f), lime, "XB HOMEBREW", 3.0f);
    const float wBig = draw::TrackedText(dl, m_f.displayBold, 40.0f, ImVec2(x, y + 20.0f), fg, "VAULT", 5.0f);
    x += (std::max)(wTop, wBig) + 34.0f;
    dl->AddRectFilled(ImVec2(x, y + 6.0f), ImVec2(x + 2.0f, y + 62.0f), IM_COL32(0xFF, 0xFF, 0xFF, 48));
    x += 30.0f;

    const std::string title = ToUpperUtf8(T(kBladeNames[m_blade]));
    const S subs[] = {S::SubBrowse, S::SubInstalled, S::SubDownloads, S::SubSettings, S::SubAbout};
    // Section title slides/fades with the page.
    const float e = m_pageTween.Progress(c.time);
    const int titleStart = dl->VtxBuffer.Size;
    const float tw = draw::TrackedText(dl, m_f.displayBold, 34.0f, ImVec2(x, y + 2.0f), fg, title.c_str(), 2.0f);
    dl->AddText(m_f.display, 21.0f, ImVec2(x, y + 42.0f), fgSoft, T(subs[m_blade]));
    anim::Transform(dl, titleStart, ImVec2((1.0f - e) * 24.0f * m_pageDir, 0.0f), e);

    // Self-update badge after the title, lime-bordered dark pill matching the brand UWP badge.
    {
        const auto st = c.snap->self.state;
        const char* badge = st == svc::SelfUpdate::State::Available        ? T(S::SelfAvailable)
                            : st == svc::SelfUpdate::State::ReadyToRestart ? T(S::SelfReady)
                            : st == svc::SelfUpdate::State::Installing     ? T(S::SelfInstalling)
                                                                           : nullptr;
        if (badge) {
            std::string text = badge;
            if (st == svc::SelfUpdate::State::Available) text += "  v" + c.snap->self.latest;
            const int a = static_cast<int>(195 + 55 * std::sin(c.time * 3.0));
            const float px = x + tw + 24.0f, py = y + 3.0f;
            const float pw = draw::PillWidth(m_f.displayBold, th::kFontSmall, text.c_str());
            const float ph = th::kFontSmall + 14.0f;
            dl->AddRectFilled(ImVec2(px, py), ImVec2(px + pw, py + ph), IM_COL32(0x14, 0x36, 0x16, 235), ph * 0.5f);
            dl->AddRect(ImVec2(px, py), ImVec2(px + pw, py + ph), IM_COL32(0x98, 0xE0, 0x34, a), ph * 0.5f, 1.5f);
            draw::CenteredText(dl, m_f.displayBold, th::kFontSmall, ImVec2(px + pw * 0.5f, py + ph * 0.5f),
                               IM_COL32(0xE0, 0xFB, 0xA8, 255), text.c_str());
        }
    }

    char line[96];
    const double gb = static_cast<double>(c.snap->stagingFreeBytes) / (1024.0 * 1024.0 * 1024.0);
    snprintf(line, sizeof(line), "%.1f GB %s", gb, T(S::Free));
    const float rx = th::kWidth - th::kSafeX;
    const ImVec2 ts = draw::Measure(m_f.mono, th::kFontBody, line);
    dl->AddText(m_f.mono, th::kFontBody, ImVec2(rx - ts.x, y + 4.0f), fg, line);

    const std::string ver = "v" + (c.snap->self.current.empty() ? std::string(XBV_VERSION_STRING) : c.snap->self.current);
    const ImVec2 vs = draw::Measure(m_f.mono, th::kFontSmall, ver.c_str());
    dl->AddText(m_f.mono, th::kFontSmall, ImVec2(rx - vs.x, y + 36.0f), verCol, ver.c_str());

    // Live Companion Relay status pill to the left of the storage/version block.
    // When offline, shows a continuous smooth rotating spinner to indicate automatic LAN retries.
    float relayLeft = rx - (std::max)(ts.x, vs.x) - 28.0f;
    {
        const bool connected = c.snap->relay.connected;
        std::string rTxt;
        if (connected) {
            std::string host = c.snap->relay.DisplayLabel();
            if (host.size() > 22) host = host.substr(0, 21) + "...";
            rTxt = std::string(T(S::RelayConnectedBadge)) + ": " + host;
        } else {
            rTxt = T(S::RelayOfflineBadge);
        }
        const float textW = draw::Measure(m_f.displayBold, th::kFontSmall - 2, rTxt.c_str()).x;
        const float ph = 34.0f;
        const float pw = textW + 44.0f;
        const float px = relayLeft - pw;
        const float py = y + 16.0f;
        relayLeft = px;
        const ImU32 bgCol = connected ? IM_COL32(0x10, 0x36, 0x1E, 232) : IM_COL32(0x36, 0x22, 0x0A, 228);
        const ImU32 bdCol = connected ? IM_COL32(0x46, 0xD6, 0x6E, 210) : IM_COL32(0xF5, 0xB8, 0x3D, 195);
        const ImU32 txtCol = connected ? IM_COL32(0xB8, 0xFC, 0xC8, 255) : IM_COL32(0xFF, 0xDF, 0x98, 255);
        dl->AddRectFilled(ImVec2(px, py), ImVec2(px + pw, py + ph), bgCol, ph * 0.5f);
        dl->AddRect(ImVec2(px, py), ImVec2(px + pw, py + ph), bdCol, ph * 0.5f, 1.35f);
        const ImVec2 ic(px + 18.0f, py + ph * 0.5f);
        if (connected) {
            dl->AddCircleFilled(ic, 5.0f, IM_COL32(0x46, 0xEE, 0x76, 255), 16);
        } else {
            dl->AddCircle(ic, 6.8f, IM_COL32(0xFF, 0xBE, 0x44, 72), 18, 2.0f);
            const float a0 = static_cast<float>(c.time * 4.4);
            dl->PathClear();
            dl->PathArcTo(ic, 6.8f, a0, a0 + 3.6f, 14);
            dl->PathStroke(IM_COL32(0xFF, 0xCE, 0x54, 245), 2.2f, ImDrawFlags_None);
        }
        dl->AddText(m_f.displayBold, th::kFontSmall - 2, ImVec2(px + 32.0f, py + (ph - (th::kFontSmall - 2)) * 0.5f - 1.0f),
                    txtCol, rTxt.c_str());
    }

    const char* status = nullptr;
    switch (c.snap->catalogStatus) {
        case svc::CatalogStatus::Loading: status = T(S::LoadingCatalog); break;
        case svc::CatalogStatus::Offline: status = T(S::OfflineCatalog); break;
        case svc::CatalogStatus::Error: status = T(S::CatalogError); break;
        case svc::CatalogStatus::Ready: break;
    }
    if (status) {
        const ImU32 statusCol = c.snap->catalogStatus == svc::CatalogStatus::Error ? IM_COL32(0xFF, 0x8A, 0x7A, 255)
                                                                                   : IM_COL32(0xFF, 0xC6, 0x6D, 255);
        const ImVec2 ss = draw::Measure(m_f.bodyBold, th::kFontSmall, status);
        dl->AddText(m_f.bodyBold, th::kFontSmall, ImVec2(relayLeft - ss.x - 20.0f, y + 22.0f), statusCol, status);
    }
}

void Shell::DrawHints(Ctx& c) {
    // Fixed, flat, full-width button bar: unified button legends on the left
    // (contextual actions + LB/RB switch blade in the exact same style), blade dots right.
    ImDrawList* dl = c.dl;
    const float top = th::kHeight - th::kBottomBarH;
    blade::BottomBar(dl, Rect{ImVec2(0, top), ImVec2(th::kWidth, th::kHeight)}, m_pal);
    const ImU32 fg = IM_COL32(0xF0, 0xF0, 0xF0, 255), dim = IM_COL32(0x7E, 0x83, 0x8A, 255);
    const float gh = 34.0f;
    const float y = top + (th::kBottomBarH - gh) * 0.5f + 1.0f;
    const bool compact = c.hints.size() >= 5;
    const float lblSize = compact ? 23.0f : 25.0f;
    const float lblYOff = compact ? 4.0f : 2.5f;
    const float hintGap = compact ? 26.0f : 34.0f;
    float x = th::kSafeX;
    for (const Hint& h : c.hints) {
        if (std::string_view(h.glyph) == "LB RB") continue;
        std::string g = h.glyph;
        size_t pos = 0;
        while (pos < g.size()) {
            const size_t sp = g.find(' ', pos);
            const std::string one = g.substr(pos, sp == std::string::npos ? std::string::npos : sp - pos);
            if (one.size() == 1) x += blade::FaceButton(dl, m_f.bodyBold, ImVec2(x, y), gh, one[0]) + 10.0f;
            else x += blade::Chip(dl, m_f.bodyBold, 20.0f, ImVec2(x, y + 3.0f), one.c_str(), fg) + 8.0f;
            if (sp == std::string::npos) break;
            pos = sp + 1;
        }
        dl->AddText(m_f.body, lblSize, ImVec2(x, y + lblYOff), fg, h.text);
        x += draw::Measure(m_f.body, lblSize, h.text).x + hintGap;
    }

    // LB / RB blade-switch legend in the exact same chip + label style as the other hints
    // (hidden while a modal overlay like QR code locks blade switching).
    if (!m_qrOpen) {
        x += blade::Chip(dl, m_f.bodyBold, 20.0f, ImVec2(x, y + 3.0f), "LB", m_blade > 0 ? fg : dim) + 8.0f;
        x += blade::Chip(dl, m_f.bodyBold, 20.0f, ImVec2(x, y + 3.0f), "RB", m_blade < BladeCount - 1 ? fg : dim) + 10.0f;
        dl->AddText(m_f.body, lblSize, ImVec2(x, y + lblYOff), fg, T(S::HintBlade));
    }

    // Blade dots on the right; the active marker slides along with the blades.
    const float pos = m_bladeTween.Value(c.time);
    const float step = 28.0f;
    const float dx0 = th::kWidth - th::kSafeX - static_cast<float>(BladeCount) * step;
    for (int i = 0; i < BladeCount; ++i)
        dl->AddCircle(ImVec2(dx0 + step * (i + 0.5f), y + gh * 0.5f), 6.0f, dim, 0, 2.0f);
    dl->AddCircleFilled(ImVec2(dx0 + step * (pos + 0.5f), y + gh * 0.5f), 7.5f, m_pal.color);
}

void Shell::DrawIntroOverlay(Ctx& c, float elapsed) {
    ImDrawList* dl = c.dl;
    const ImVec2 splashCenter(th::kWidth * 0.5f, th::kHeight * 0.44f);
    const ImVec2 destCenter(th::kSafeX + 30.0f, 52.0f);  // exact resting center in DrawHeader

    // 1) Seamless splash backdrop veil (#162916 matching Package.appxmanifest SplashScreen)
    //    dissolving smoothly between 0.12s and 0.56s to reveal the assembling blade shell.
    const float veilFade = 1.0f - anim::EaseOut((std::clamp)((elapsed - 0.12f) / 0.44f, 0.0f, 1.0f));
    if (veilFade > 0.004f) {
        const int va = static_cast<int>(255.0f * veilFade);
        dl->AddRectFilled(ImVec2(0, 0), ImVec2(th::kWidth, th::kHeight), IM_COL32(0x16, 0x29, 0x16, va));
        // Soft center emerald spotlight matching the splash art glow.
        dl->AddCircleFilled(splashCenter, 360.0f, IM_COL32(0x3E, 0xA6, 0x2F, static_cast<int>(48 * veilFade)), 48);
        dl->AddCircleFilled(splashCenter, 190.0f, IM_COL32(0x8C, 0xE8, 0x6B, static_cast<int>(38 * veilFade)), 40);
    }

    // 2) Dual expanding emerald shockwave rings blooming from the center as the logo lifts off.
    for (int ring = 0; ring < 2; ++ring) {
        const float rt = (elapsed - 0.08f - ring * 0.11f) / 0.68f;
        if (rt > 0.0f && rt < 1.0f) {
            const float re = anim::EaseOut(rt);
            const float radius = 86.0f + re * (ring == 0 ? 340.0f : 230.0f);
            const int ra = static_cast<int>((1.0f - rt) * (ring == 0 ? 115.0f : 78.0f));
            dl->AddCircle(splashCenter, radius, IM_COL32(0x98, 0xE0, 0x34, ra), 64, 2.5f - 1.2f * re);
        }
    }

    // 3) Splash wordmark below the center logo gently lifting and fading out as the logo launches.
    const float wmFade = 1.0f - anim::EaseOut((std::clamp)((elapsed - 0.08f) / 0.30f, 0.0f, 1.0f));
    if (wmFade > 0.01f) {
        const float liftY = (1.0f - wmFade) * 26.0f;
        const int start = dl->VtxBuffer.Size;
        const char* topLbl = "XB HOMEBREW";
        const char* bigLbl = "VAULT";
        const float wTop = draw::Measure(m_f.displayBold, 24.0f, topLbl).x + 11.0f * 4.5f;
        const float wBig = draw::Measure(m_f.displayBold, 58.0f, bigLbl).x + 5.0f * 7.0f;
        draw::TrackedText(dl, m_f.displayBold, 24.0f,
                          ImVec2(splashCenter.x - wTop * 0.5f, splashCenter.y + 120.0f - liftY),
                          IM_COL32(0xA4, 0xE6, 0x38, 255), topLbl, 4.5f);
        draw::TrackedText(dl, m_f.displayBold, 58.0f,
                          ImVec2(splashCenter.x - wBig * 0.5f, splashCenter.y + 148.0f - liftY),
                          IM_COL32(0xF6, 0xFA, 0xF5, 255), bigLbl, 7.0f);
        anim::Transform(dl, start, ImVec2(0, 0), wmFade);
    }

    // 4) Hero logo morph & curved flight from splash center -> top-bar icon slot (0.00s..0.72s).
    if (elapsed < 0.72f) {
        const float popT = anim::EaseOut((std::clamp)(elapsed / 0.14f, 0.0f, 1.0f));
        const float flyT = (std::clamp)((elapsed - 0.12f) / 0.60f, 0.0f, 1.0f);
        const float flyE = anim::EaseBlade(flyT);

        // Smooth curved flight path sweeping slightly up-left into the top bar.
        const float arcY = -std::sin(flyE * 3.14159265f) * 44.0f;
        const ImVec2 pos(splashCenter.x + (destCenter.x - splashCenter.x) * flyE,
                         splashCenter.y + (destCenter.y - splashCenter.y) * flyE + arcY);
        const float startSize = 176.0f + 20.0f * popT;
        const float size = startSize + (64.0f - startSize) * flyE;

        // Soft glowing emerald aura trailing behind the flying emblem.
        const float glowA = (1.0f - flyE * 0.65f);
        dl->AddCircleFilled(pos, size * 0.74f, IM_COL32(0x8C, 0xE8, 0x6B, static_cast<int>(64 * glowA)), 40);
        dl->AddCircle(pos, size * 0.54f, IM_COL32(0xD8, 0xFA, 0xA4, static_cast<int>(130 * glowA)), 40, 2.0f);
        DrawLogo(dl, pos, size, c.time);
    }

    // 5) Crisp arrival glint ring around the landed top-bar logo (0.68s..1.12s).
    const float landT = (elapsed - 0.68f) / 0.44f;
    if (landT > 0.0f && landT < 1.0f) {
        const float landE = anim::EaseOut(landT);
        const float r = 32.0f + landE * 38.0f;
        const int a = static_cast<int>((1.0f - landT) * 185.0f);
        dl->AddCircle(destCenter, r, IM_COL32(0xB8, 0xF8, 0x6E, a), 36, 2.4f - 1.4f * landE);
    }
}

void Shell::DrawToast(Ctx& c) {
    if (c.snap->toastSerial != m_seenToast) {
        m_seenToast = c.snap->toastSerial;
        m_toastText = c.snap->toast;
        m_toastShownAt = c.time;
        // Longer diagnostic messages (e.g. Device Portal uninstall/conflict guidance) stay up longer so they can be read on TV.
        const double duration = m_toastText.size() > 56 ? 8.0 : 4.2;
        m_toastUntil = c.time + duration;
    }
    if (m_toastText.empty() || c.time > m_toastUntil) return;
    // Slides down from under the title bar, fades out at the end.
    const float in = anim::EaseBlade(static_cast<float>((c.time - m_toastShownAt) / 0.35));
    const float out = (std::min)(1.0f, static_cast<float>((m_toastUntil - c.time) / 0.4));
    const float a = in * out;
    const float maxBoxW = 1420.0f;
    const ImVec2 ts = draw::Measure(m_f.body, th::kFontBody, m_toastText.c_str());
    const bool multiline = ts.x + 60.0f > maxBoxW;
    const float w = multiline ? maxBoxW : (ts.x + 60.0f);
    const float h = multiline ? (th::kFontBody * 2.0f + 34.0f) : (ts.y + 26.0f);
    const ImVec2 min((th::kWidth - w) * 0.5f, th::kTopBarH + 14.0f - (1.0f - in) * 40.0f);
    const int start = c.dl->VtxBuffer.Size;
    c.dl->AddRectFilled(min, ImVec2(min.x + w, min.y + h), IM_COL32(0x0D, 0x11, 0x17, 245), 12.0f);
    c.dl->AddRect(min, ImVec2(min.x + w, min.y + h), IM_COL32(255, 255, 255, 42), 12.0f, 1.25f);
    c.dl->AddRectFilled(min, ImVec2(min.x + 6.0f, min.y + h), m_pal.color, 12.0f, ImDrawFlags_RoundLeft);
    if (multiline) {
        draw::Paragraph(c.dl, m_f.body, th::kFontBody, ImVec2(min.x + 28.0f, min.y + 13.0f),
                        IM_COL32(0xF0, 0xF0, 0xF0, 255), m_toastText.c_str(), w - 52.0f, 2);
    } else {
        c.dl->AddText(m_f.body, th::kFontBody, ImVec2(min.x + 30.0f, min.y + 13.0f), IM_COL32(0xF0, 0xF0, 0xF0, 255),
                      m_toastText.c_str());
    }
    anim::Transform(c.dl, start, ImVec2(0, 0), a);
}

void Shell::OpenLinkQr(const std::string& title, const std::string& url, double time, const std::string& subtitle) {
    if (url.empty()) return;
    m_qrTitle = title;
    m_qrSubtitle = subtitle;
    m_qrUrl = url;
    m_qrCode = core::QrCode::Encode(url);
    m_qrOpen = true;
    m_qrLive = false;
    m_qrOpenedAt = time;
}

void Shell::OpenRelayGuide(double time, bool fromBlockedAction) {
    OpenLinkQr(fromBlockedAction ? T(S::RelayRequiredTitle) : T(S::RelayGuideTitle), core::kRelayGuideUrl, time,
               T(S::RelayRequiredMsg));
}

void Shell::OpenGitHub(const svc::StoreSnapshot& snap, int itemIndex, double time) {
    if (itemIndex < 0 || static_cast<size_t>(itemIndex) >= snap.catalog.items.size()) return;
    const auto& item = snap.catalog.items[static_cast<size_t>(itemIndex)];
    const std::string repo = item.GitHubRepo();
    const std::string url = !repo.empty() ? "https://github.com/" + repo : item.pageUrl;
    if (!url.empty()) OpenLinkQr(item.title + "  ·  " + T(S::HintGitHub), url, time);
}

void Shell::DrawQrOverlay(Ctx& c) {
    if (!m_qrOpen) return;
    if (m_qrLive) {
        if (c.in->Has(Action::Back)) {
            m_qrOpen = false;
            return;
        }
        if (c.in->Has(Action::Accept)) {
            pkg::OpenUri(m_qrUrl);
            m_qrOpen = false;
            return;
        }
    }

    ImDrawList* dl = c.dl;
    const float e = anim::EaseBlade(static_cast<float>((c.time - m_qrOpenedAt) / 0.28));
    // Dimmed backdrop covering everything above the unified bottom legend bar.
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(th::kWidth, th::kHeight - th::kBottomBarH),
                      IM_COL32(4, 10, 14, static_cast<int>(195 * e)));

    const float cw = 1060.0f, ch = m_qrSubtitle.empty() ? 412.0f : 464.0f;
    const ImVec2 cMin((th::kWidth - cw) * 0.5f, (th::kHeight - th::kBottomBarH - ch) * 0.5f);
    const Rect card{cMin, ImVec2(cMin.x + cw, cMin.y + ch)};
    const int start = dl->VtxBuffer.Size;

    // Grounded shadow + dark glass card + blade-colored top accent.
    dl->AddRectFilled(ImVec2(card.min.x + 8, card.min.y + 14), ImVec2(card.max.x + 8, card.max.y + 14),
                      IM_COL32(0, 0, 0, 130), 22.0f);
    dl->AddRectFilled(card.min, card.max, IM_COL32(12, 22, 28, 248), 22.0f);
    dl->AddRectFilled(card.min, ImVec2(card.max.x, card.min.y + 6.0f), m_pal.color, 22.0f, ImDrawFlags_RoundTop);
    dl->AddRect(card.min, card.max, IM_COL32(255, 255, 255, 65), 22.0f, 1.5f);

    // Left: crisp white QR card with 4-module quiet zone.
    const float qBox = 332.0f;
    const Rect qRect{ImVec2(card.min.x + 40.0f, card.min.y + (ch - qBox) * 0.5f),
                     ImVec2(card.min.x + 40.0f + qBox, card.min.y + (ch + qBox) * 0.5f)};
    dl->AddRectFilled(qRect.min, qRect.max, IM_COL32(252, 254, 252, 255), 16.0f);
    if (m_qrCode.Valid()) {
        const int quiet = 4;
        const int total = m_qrCode.size + quiet * 2;
        const float mod = std::floor(qBox / static_cast<float>(total));
        const float span = mod * static_cast<float>(total);
        const float ox = std::floor(qRect.min.x + (qBox - span) * 0.5f) + quiet * mod;
        const float oy = std::floor(qRect.min.y + (qBox - span) * 0.5f) + quiet * mod;
        const ImU32 dark = IM_COL32(10, 16, 14, 255);
        for (int y = 0; y < m_qrCode.size; ++y)
            for (int x = 0; x < m_qrCode.size; ++x)
                if (m_qrCode.At(x, y))
                    dl->AddRectFilled(ImVec2(ox + x * mod, oy + y * mod), ImVec2(ox + (x + 1) * mod, oy + (y + 1) * mod), dark);
    }

    // Right: title, optional explanation, scan tip, and URL box (actions live cleanly in the unified bottom bar).
    const float rx = qRect.max.x + 40.0f;
    const float rw = card.max.x - rx - 40.0f;
    float y = card.min.y + 38.0f;
    draw::Text(dl, m_f.displayBold, th::kFontHeading + 1, ImVec2(rx, y), Ink(), m_qrTitle.c_str(), rw);
    y += 46.0f;
    if (!m_qrSubtitle.empty()) {
        y += draw::Paragraph(dl, m_f.body, th::kFontBody, ImVec2(rx, y), IM_COL32(0xFF, 0xE6, 0xB0, 255),
                             m_qrSubtitle.c_str(), rw, 4) +
             14.0f;
        y += draw::Paragraph(dl, m_f.body, th::kFontSmall + 1, ImVec2(rx, y), InkMuted(), T(S::QrScanHint), rw, 2) +
             16.0f;
    } else {
        y += draw::Paragraph(dl, m_f.body, th::kFontBody, ImVec2(rx, y), InkMuted(), T(S::QrScanHint), rw, 3) + 28.0f;
    }

    const float urlY = (std::min)(y, card.max.y - 120.0f);
    const Rect urlBox{ImVec2(rx, urlY), ImVec2(rx + rw, urlY + 86.0f)};
    dl->AddRectFilled(urlBox.min, urlBox.max, IM_COL32(6, 12, 16, 210), 12.0f);
    dl->AddRect(urlBox.min, urlBox.max, IM_COL32(255, 255, 255, 42), 12.0f, 1.0f);
    draw::Paragraph(dl, m_f.condensed, th::kFontSmall + 2, ImVec2(urlBox.min.x + 16.0f, urlBox.min.y + 14.0f), m_pal.light,
                    m_qrUrl.c_str(), rw - 32.0f, 3);

    anim::Transform(dl, start, ImVec2(0.0f, (1.0f - e) * 28.0f), e);
    c.hints = {{"A", T(S::QrOpenEdge)}, {"B", T(S::Close)}};
}

// ------------------------------------------------------------------ in-blade sub-pages

void Shell::DetailsPage(Ctx& c) {
    const auto& snap = *c.snap;
    if (m_detailsItem < 0 || static_cast<size_t>(m_detailsItem) >= snap.catalog.items.size()) {
        m_detailsItem = -1;
        m_detailsLastItem = -1;
        m_detailsLinkIndex = -1;
        return;
    }
    if (m_detailsItem != m_detailsLastItem) {
        m_detailsLastItem = m_detailsItem;
        m_detailsLinkIndex = -1;
    }

    const auto& item = snap.catalog.items[static_cast<size_t>(m_detailsItem)];
    const auto state = snap.StateOf(static_cast<size_t>(m_detailsItem));
    const core::InstalledPackage* inst = snap.InstalledFor(static_cast<size_t>(m_detailsItem));
    const bool busy = snap.HasActiveJobFor(item.id);
    const bool uninstalling = inst && snap.IsUninstalling(inst->fullName);
    const bool armed = inst && !uninstalling && m_armedUninstall == inst->fullName;
    const std::string repo = item.GitHubRepo();
    const bool hasPage = !repo.empty() || !item.pageUrl.empty();

    // Build deduplicated list of support/donation links (Ko-fi, Patreon, Buy Me a Coffee,
    // PayPal) plus project/guide links (GitHub, Setup Guide, Tutorial, Release Notes, ER Page).
    struct DetailLink {
        std::string badge;    // short brand pill tag ("KO-FI", "PATREON", "GITHUB", ...)
        std::string title;    // label shown on card & QR dialog
        std::string url;
        std::string host;     // compact URL preview ("ko-fi.com/danp142")
        ImU32 accent;         // brand accent color
        bool isSupport = false;
    };
    auto hostPreview = [](const std::string& url) -> std::string {
        size_t s = url.find("://");
        std::string r = (s != std::string::npos) ? url.substr(s + 3) : url;
        if (r.rfind("www.", 0) == 0) r = r.substr(4);
        while (!r.empty() && r.back() == '/') r.pop_back();
        return r;
    };
    std::vector<DetailLink> links;
    std::vector<std::string> seenUrls;
    auto pushLink = [&](std::string badge, std::string title, const std::string& url, ImU32 accent, bool support) {
        if (url.empty() || links.size() >= 8) return;
        std::string low = url;
        for (char& ch : low) ch = static_cast<char>(tolower(static_cast<unsigned char>(ch)));
        if (std::find(seenUrls.begin(), seenUrls.end(), low) != seenUrls.end()) return;
        seenUrls.push_back(std::move(low));
        links.push_back({std::move(badge), std::move(title), url, hostPreview(url), accent, support});
    };

    // 1) Support & Donation links from contributors (Ko-fi, Patreon, Buy Me a Coffee, PayPal)
    for (const auto& person : item.contributors) {
        for (const auto& don : person.donations) {
            if (don.url.empty()) continue;
            std::string dt = don.type;
            for (char& ch : dt) ch = static_cast<char>(tolower(static_cast<unsigned char>(ch)));
            std::string badge = "SUPPORT", brand = "Support";
            ImU32 accent = IM_COL32(0xFF, 0x6B, 0x6B, 255);
            if (dt == "kofi" || don.url.find("ko-fi.com") != std::string::npos) {
                badge = "KO-FI";
                brand = "Ko-fi";
                accent = IM_COL32(0xFF, 0x5E, 0x5B, 255);
            } else if (dt == "patreon" || don.url.find("patreon.com") != std::string::npos) {
                badge = "PATREON";
                brand = "Patreon";
                accent = IM_COL32(0xF9, 0x68, 0x54, 255);
            } else if (dt == "buymeacoffee" || don.url.find("buymeacoffee") != std::string::npos) {
                badge = "COFFEE";
                brand = "Buy Me a Coffee";
                accent = IM_COL32(0xF5, 0xC8, 0x2E, 255);
            } else if (dt == "paypal" || don.url.find("paypal") != std::string::npos) {
                badge = "PAYPAL";
                brand = "PayPal";
                accent = IM_COL32(0x2A, 0x9D, 0xF4, 255);
            }
            const std::string title = person.name.empty() ? brand : (brand + " · " + person.name);
            pushLink(badge, title, don.url, accent, /*support=*/true);
        }
    }
    // 2) Project & documentation links
    if (!item.sourceCodeUrl.empty())
        pushLink("GITHUB", T(S::LinkSourceCode), item.sourceCodeUrl, IM_COL32(0xB8, 0xC8, 0xDC, 255), false);
    if (!item.setupGuideUrl.empty())
        pushLink("GUIDE", T(S::LinkSetupGuide), item.setupGuideUrl, IM_COL32(0x4C, 0xB8, 0xF5, 255), false);
    if (!item.tutorialUrl.empty())
        pushLink("VIDEO", T(S::LinkVideoTutorial), item.tutorialUrl, IM_COL32(0xF2, 0x4E, 0x4E, 255), false);
    if (!item.releaseNotesUrl.empty())
        pushLink("NOTES", T(S::LinkReleaseNotes), item.releaseNotesUrl, IM_COL32(0x54, 0xD8, 0x9C, 255), false);
    if (!item.pageUrl.empty())
        pushLink("CATALOG", T(S::LinkCatalog), item.pageUrl, IM_COL32(0x98, 0xE0, 0x34, 255), false);

    const int linkCount = static_cast<int>(links.size());
    constexpr int kLinkCols = 2;
    if (linkCount == 0) m_detailsLinkIndex = -1;
    else if (m_detailsLinkIndex >= linkCount) m_detailsLinkIndex = linkCount - 1;

    // Input: primary app mode (m_detailsLinkIndex == -1) lets A immediately Install/Update/Launch;
    // pressing Down enters the LINKS & SUPPORT grid where D-pad navigates and A opens the QR code.
    if (m_detailsLive && !c.overlayOpen) {
        const auto& in = *c.in;
        if (in.Has(Action::Back)) {
            if (armed) {
                m_armedUninstall.clear();
            } else {
                m_detailsItem = -1;
                m_detailsLastItem = -1;
                m_detailsLinkIndex = -1;
                return;
            }
        }
        if (linkCount > 0) {
            if (m_detailsLinkIndex < 0) {
                if (in.Has(Action::Down)) m_detailsLinkIndex = 0;
            } else {
                if (in.Has(Action::Left) && (m_detailsLinkIndex % kLinkCols) > 0) --m_detailsLinkIndex;
                if (in.Has(Action::Right) && (m_detailsLinkIndex % kLinkCols) + 1 < kLinkCols &&
                    m_detailsLinkIndex + 1 < linkCount)
                    ++m_detailsLinkIndex;
                if (in.Has(Action::Down) && m_detailsLinkIndex + kLinkCols < linkCount)
                    m_detailsLinkIndex += kLinkCols;
                if (in.Has(Action::Up)) {
                    if (m_detailsLinkIndex >= kLinkCols) m_detailsLinkIndex -= kLinkCols;
                    else m_detailsLinkIndex = -1;  // return to primary app action mode
                }
            }
        }
        if (in.Has(Action::Accept)) {
            if (m_detailsLinkIndex >= 0 && m_detailsLinkIndex < linkCount) {
                const auto& lk = links[static_cast<size_t>(m_detailsLinkIndex)];
                OpenLinkQr(item.title + " · " + lk.title, lk.url, c.time);
            } else if (!busy && !uninstalling) {
                PrimaryAction(snap, m_detailsItem);
            }
        }
        if (in.Has(Action::Secondary) && inst && !uninstalling && state == core::InstallState::UpdateAvailable)
            m_store->Launch(inst->familyName);
        if (in.Has(Action::Search) && inst && !uninstalling) {
            if (snap.relay.connected) ArmOrConfirmUninstall(inst->fullName, c.time);
            else OpenRelayGuide(c.time, true);
        }
        if (in.Has(Action::Menu) && hasPage) OpenGitHub(snap, m_detailsItem, c.time);
    }

    ImDrawList* dl = c.dl;
    const Rect& a = c.area;
    const float colGap = 28.0f;
    const float leftW = 512.0f;
    const float artH = std::round(leftW * 9.0f / 16.0f);  // 512x288: exact 16:9, full-bleed with zero crop
    const float contentBot = a.max.y;

    // ---- Left column: full-bleed 16:9 art card + structured Package Info glass card
    const Rect art{a.min, ImVec2(a.min.x + leftW, a.min.y + artH)};
    dl->AddRectFilled(ImVec2(art.min.x + 5, art.min.y + 8), ImVec2(art.max.x + 5, art.max.y + 8), IM_COL32(0, 0, 0, 70),
                      18.0f);
    ItemArt(c, m_detailsItem, art, 18.0f, ImDrawFlags_RoundAll, /*showcase=*/false);
    if (uninstalling) {
        // Unmistakable live progress overlay across the art card while RemovePackageAsync runs.
        dl->AddRectFilled(art.min, art.max, IM_COL32(18, 8, 10, 125), 18.0f);
        const Rect banner{ImVec2(art.min.x, art.max.y - 68.0f), art.max};
        dl->AddRectFilled(banner.min, banner.max, IM_COL32(0x8C, 0x1D, 0x18, 240), 18.0f, ImDrawFlags_RoundBottom);
        const float pulse = 0.5f + 0.5f * static_cast<float>(std::sin(c.time * 6.0));
        const ImVec2 dotPos(banner.min.x + 28.0f, banner.min.y + 26.0f);
        dl->AddCircleFilled(dotPos, 7.0f, IM_COL32(0xFF, 0xB4, 0x54, static_cast<int>(155 + 100 * pulse)), 18);
        dl->AddText(m_f.displayBold, th::kFontBody, ImVec2(banner.min.x + 48.0f, banner.min.y + 13.0f),
                    IM_COL32(255, 255, 255, 255), T(S::Uninstalling));
        // Indeterminate sliding progress bar along the bottom edge of the banner.
        const Rect bar{ImVec2(banner.min.x + 20.0f, banner.max.y - 16.0f),
                       ImVec2(banner.max.x - 20.0f, banner.max.y - 9.0f)};
        dl->AddRectFilled(bar.min, bar.max, IM_COL32(255, 255, 255, 42), 3.5f);
        const float phase = static_cast<float>(std::fmod(c.time * 0.85, 1.0));
        const float segW = bar.W() * 0.34f;
        const float segX0 = bar.min.x + (bar.W() + segW) * phase - segW;
        const float cx0 = (std::max)(bar.min.x, segX0);
        const float cx1 = (std::min)(bar.max.x, segX0 + segW);
        if (cx1 > cx0) dl->AddRectFilled(ImVec2(cx0, bar.min.y), ImVec2(cx1, bar.max.y), IM_COL32(0xFF, 0xC8, 0x64, 245), 3.5f);
    } else if (armed) {
        const Rect banner{ImVec2(art.min.x, art.max.y - 52.0f), art.max};
        dl->AddRectFilled(banner.min, banner.max, IM_COL32(0xB8, 0x22, 0x1A, 240), 18.0f, ImDrawFlags_RoundBottom);
        draw::CenteredText(dl, m_f.displayBold, th::kFontBody - 1, banner.Center(), IM_COL32(255, 255, 255, 255),
                           T(S::ConfirmUninstall));
    }
    dl->AddRect(art.min, art.max,
                (armed || uninstalling) ? IM_COL32(0xFF, 0x6B, 0x60, 230) : IM_COL32(255, 255, 255, 48), 18.0f,
                (armed || uninstalling) ? 2.5f : 1.5f);

    const Rect infoCard{ImVec2(a.min.x, art.max.y + 20.0f), ImVec2(a.min.x + leftW, contentBot)};
    dl->AddRectFilled(infoCard.min, infoCard.max, IM_COL32(8, 16, 24, 150), 18.0f);
    dl->AddRect(infoCard.min, infoCard.max, IM_COL32(255, 255, 255, 36), 18.0f, 1.0f);
    draw::TrackedText(dl, m_f.displayBold, th::kFontSmall - 2, ImVec2(infoCard.min.x + 22.0f, infoCard.min.y + 18.0f),
                      InkMuted(), T(S::PackageInfo), 3.0f);
    struct Fact {
        const char* key;
        std::string value;
    };
    std::vector<Fact> facts = {
        {T(S::Version), item.version.empty() ? "-" : ("v" + item.version)},
        {T(S::Installed), uninstalling ? T(S::Uninstalling) : (inst ? ("v" + inst->version.ToString()) : T(S::NotInstalled))},
        {T(S::Released), item.releaseDate.empty() ? "-" : item.releaseDate},
        {T(S::FirstRelease), item.firstReleaseDate.empty() ? "-" : item.firstReleaseDate},
        {T(S::Compatibility), item.compatibility.empty() ? "-" : item.compatibility},
    };
    if (!repo.empty()) facts.push_back({T(S::Repository), repo});
    float fy = infoCard.min.y + 52.0f;
    const float rowStep = (std::min)(54.0f, (infoCard.max.y - fy - 14.0f) / static_cast<float>(facts.size()));
    for (size_t i = 0; i < facts.size(); ++i) {
        const Fact& f = facts[i];
        dl->AddText(m_f.displayBold, th::kFontSmall - 2, ImVec2(infoCard.min.x + 22.0f, fy + 6.0f), InkMuted(), f.key);
        draw::Text(dl, m_f.condensed, th::kFontBody - 1, ImVec2(infoCard.min.x + 178.0f, fy + 3.0f), Ink(),
                   f.value.c_str(), infoCard.W() - 200.0f);
        if (i + 1 < facts.size())
            dl->AddLine(ImVec2(infoCard.min.x + 22.0f, fy + rowStep - 4.0f),
                        ImVec2(infoCard.max.x - 22.0f, fy + rowStep - 4.0f), IM_COL32(255, 255, 255, 24), 1.0f);
        fy += rowStep;
    }

    // ---- Right column: Overview glass card (title, pills, description, contributors, requirements, links & support)
    const Rect ovCard{ImVec2(a.min.x + leftW + colGap, a.min.y), ImVec2(a.max.x, contentBot)};
    dl->AddRectFilled(ImVec2(ovCard.min.x + 5, ovCard.min.y + 8), ImVec2(ovCard.max.x + 5, ovCard.max.y + 8),
                      IM_COL32(0, 0, 0, 60), 18.0f);
    dl->AddRectFilled(ovCard.min, ovCard.max, IM_COL32(8, 16, 24, 150), 18.0f);
    dl->AddRectFilled(ovCard.min, ImVec2(ovCard.max.x, ovCard.min.y + 5.0f), m_pal.color, 18.0f, ImDrawFlags_RoundTop);
    dl->AddRect(ovCard.min, ovCard.max, IM_COL32(255, 255, 255, 36), 18.0f, 1.0f);

    const float tx = ovCard.min.x + 34.0f, tw = ovCard.W() - 68.0f;
    float y = ovCard.min.y + 24.0f;
    draw::TrackedText(dl, m_f.displayBold, th::kFontSmall - 2, ImVec2(tx, y), InkMuted(), T(S::Overview), 3.0f);
    y += 28.0f;
    draw::Text(dl, m_f.displayBold, th::kFontHero + 4, ImVec2(tx, y), Ink(), item.title.c_str(), tw);
    y += 56.0f;

    // Pills row: category + installed/update status + experimental
    float px = tx;
    const std::string catUpper = ToUpperUtf8(item.category);
    px += draw::Pill(dl, m_f.displayBold, th::kFontSmall - 1, ImVec2(px, y), m_pal.color, IM_COL32(255, 255, 255, 255),
                     catUpper.c_str()) +
          12.0f;
    if (item.IsPcOnly())
        px += draw::Pill(dl, m_f.displayBold, th::kFontSmall - 1, ImVec2(px, y), WithAlpha(th::kWarning, 235),
                         IM_COL32(0x10, 0x16, 0x10, 255), T(S::PcOnlyBadge)) + 12.0f;
    if (uninstalling) {
        const std::string unUpper = ToUpperUtf8(T(S::Uninstalling));
        const int pa = static_cast<int>(210 + 45 * std::sin(c.time * 6.0));
        px += draw::Pill(dl, m_f.displayBold, th::kFontSmall - 1, ImVec2(px, y), IM_COL32(0xC8, 0x32, 0x28, pa),
                         IM_COL32(255, 255, 255, 255), unUpper.c_str()) +
              12.0f;
    } else if (inst) {
        const bool upd = state == core::InstallState::UpdateAvailable;
        const std::string v =
            std::string(upd ? T(S::UpdateAvailable) : T(S::Installed)) + "  ·  v" + inst->version.ToString();
        px += draw::Pill(dl, m_f.displayBold, th::kFontSmall - 1, ImVec2(px, y),
                         upd ? WithAlpha(th::kWarning, 235) : WithAlpha(th::kSuccess, 230),
                         IM_COL32(0x10, 0x16, 0x10, 255), v.c_str()) +
              12.0f;
    }
    if (item.isExperimental) {
        draw::Pill(dl, m_f.displayBold, th::kFontSmall - 1, ImVec2(px, y), IM_COL32(255, 255, 255, 34), Ink(),
                   T(S::Experimental));
    }
    y += 48.0f;

    dl->AddLine(ImVec2(tx, y), ImVec2(tx + tw, y), IM_COL32(255, 255, 255, 28), 1.0f);
    y += 14.0f;

    if (item.IsPcOnly()) {
        draw::Text(dl, m_f.bodyBold, th::kFontSmall, ImVec2(tx, y), WithAlpha(th::kWarning, 255),
                   T(S::PcOnlyMessage), tw);
        y += 38.0f;
    } else if (!snap.relay.connected) {
        const Rect rb{ImVec2(tx, y), ImVec2(tx + tw, y + 40.0f)};
        dl->AddRectFilled(rb.min, rb.max, IM_COL32(0x3A, 0x24, 0x0A, 200), 10.0f);
        dl->AddRect(rb.min, rb.max, IM_COL32(0xF5, 0xB8, 0x3D, 165), 10.0f, 1.0f);
        const ImVec2 sc(rb.min.x + 18.0f, rb.Center().y);
        dl->AddCircle(sc, 6.2f, IM_COL32(0xFF, 0xC2, 0x48, 72), 16, 1.8f);
        const float a0 = static_cast<float>(c.time * 4.4);
        dl->PathClear();
        dl->PathArcTo(sc, 6.2f, a0, a0 + 3.5f, 14);
        dl->PathStroke(IM_COL32(0xFF, 0xCE, 0x54, 245), 2.0f, ImDrawFlags_None);
        draw::Text(dl, m_f.bodyBold, th::kFontSmall - 1, ImVec2(rb.min.x + 34.0f, rb.min.y + 9.0f),
                   IM_COL32(0xFF, 0xE6, 0xB0, 255), T(S::RelayBannerHint), rb.W() - 46.0f);
        y += 50.0f;
    }

    y += draw::Paragraph(dl, m_f.body, th::kFontBody + 1, ImVec2(tx, y), Ink(), item.description.c_str(), tw,
                         snap.relay.connected ? 4 : 3) +
         16.0f;

    // Deduplicated contributors grouped cleanly by role (e.g. "Porters: DanP142  ·  Developers: Cemu Team")
    {
        auto roleLabel = [](const std::string& r) -> const char* {
            if (r == "porters") return T(S::RolePortedBy);
            if (r == "developers") return T(S::RoleDevelopers);
            if (r == "maintainers") return T(S::RoleMaintainers);
            if (r == "mod_authors") return T(S::RoleModAuthors);
            if (r == "prebuilt_by") return T(S::RolePrebuiltBy);
            return T(S::Contributors);
        };
        static constexpr const char* kRoles[] = {"porters", "developers", "maintainers", "mod_authors", "prebuilt_by"};
        std::string contribLine;
        for (const char* role : kRoles) {
            std::vector<std::string> names, seenLow;
            for (const auto& p : item.contributors) {
                if (p.role != role || p.name.empty()) continue;
                std::string low = p.name;
                for (char& ch : low) ch = static_cast<char>(tolower(static_cast<unsigned char>(ch)));
                if (std::find(seenLow.begin(), seenLow.end(), low) != seenLow.end()) continue;
                seenLow.push_back(std::move(low));
                names.push_back(p.name);
            }
            if (names.empty()) continue;
            if (!contribLine.empty()) contribLine += "   ·   ";
            contribLine += std::string(roleLabel(role)) + ": ";
            for (size_t i = 0; i < names.size(); ++i) {
                if (i > 0) contribLine += ", ";
                contribLine += names[i];
            }
        }
        if (!contribLine.empty())
            y += draw::Paragraph(dl, m_f.body, th::kFontSmall + 1, ImVec2(tx, y), InkMuted(), contribLine.c_str(), tw,
                                 2) +
                 16.0f;
    }

    // Reserve space at the bottom of the Overview card for the interactive LINKS & SUPPORT grid
    const int linkRows = (linkCount + kLinkCols - 1) / kLinkCols;
    const float linkCardH = 66.0f;
    const float linkGap = 12.0f;
    const float linksBlockH =
        linkCount > 0 ? (38.0f + static_cast<float>(linkRows) * linkCardH + static_cast<float>(linkRows - 1) * linkGap)
                      : 0.0f;
    const float linksTopLimit = ovCard.max.y - 24.0f - linksBlockH;

    // Requirements & Features (drawn when space allows above Links & Support)
    if (!item.requirements.empty() && y + 54.0f < linksTopLimit) {
        draw::TrackedText(dl, m_f.displayBold, th::kFontSmall - 3, ImVec2(tx, y), IM_COL32(0xFF, 0xCA, 0x64, 230),
                          T(S::Requirements), 2.5f);
        y += 24.0f;
        for (size_t i = 0; i < item.requirements.size() && i < 3 && y + 28.0f < linksTopLimit; ++i) {
            dl->AddCircleFilled(ImVec2(tx + 6.0f, y + 11.0f), 3.8f, IM_COL32(0xFF, 0xCA, 0x64, 220), 12);
            draw::Text(dl, m_f.body, th::kFontSmall, ImVec2(tx + 20.0f, y), Ink(), item.requirements[i].c_str(),
                       tw - 20.0f);
            y += 27.0f;
        }
        y += 10.0f;
    }
    if (!item.features.empty() && y + 34.0f < linksTopLimit) {
        float fx = tx;
        for (size_t i = 0; i < item.features.size() && i < 4; ++i) {
            const float fw = draw::PillWidth(m_f.bodyBold, th::kFontSmall - 2, item.features[i].c_str());
            if (fx + fw > tx + tw) break;
            fx += draw::Pill(dl, m_f.bodyBold, th::kFontSmall - 2, ImVec2(fx, y), IM_COL32(255, 255, 255, 22), Ink(),
                             item.features[i].c_str()) +
                  10.0f;
        }
        y += 38.0f;
    }

    // ---- Interactive LINKS & SUPPORT grid (Ko-fi, Patreon, Source, Setup Guide, Tutorial, Release Notes, ER)
    if (linkCount > 0) {
        const float ly0 = (std::max)(y + 6.0f, linksTopLimit);
        dl->AddLine(ImVec2(tx, ly0 - 10.0f), ImVec2(tx + tw, ly0 - 10.0f), IM_COL32(255, 255, 255, 24), 1.0f);
        draw::TrackedText(dl, m_f.displayBold, th::kFontSmall - 3, ImVec2(tx, ly0), m_pal.light, T(S::LinksSupport),
                          2.6f);
        const char* navCue = m_detailsLinkIndex >= 0 ? T(S::LinkNavCueQr) : T(S::LinkNavCueBrowse);
        const float cueW = draw::Measure(m_f.displayBold, th::kFontSmall - 4, navCue).x;
        dl->AddText(m_f.displayBold, th::kFontSmall - 4, ImVec2(tx + tw - cueW, ly0 + 1.0f), InkMuted(), navCue);

        const float gridTop = ly0 + 30.0f;
        const float colW = std::floor((tw - linkGap) / static_cast<float>(kLinkCols));
        for (int i = 0; i < linkCount; ++i) {
            const auto& lk = links[static_cast<size_t>(i)];
            const int col = i % kLinkCols;
            const int row = i / kLinkCols;
            const float cx = tx + static_cast<float>(col) * (colW + linkGap);
            const float cy = gridTop + static_cast<float>(row) * (linkCardH + linkGap);
            if (cy + linkCardH > ovCard.max.y - 10.0f) break;
            const Rect lr{ImVec2(cx, cy), ImVec2(cx + colW, cy + linkCardH)};
            const bool focused = (i == m_detailsLinkIndex);

            const ImU32 bg = focused        ? WithAlpha(lk.accent, 42)
                             : lk.isSupport ? WithAlpha(lk.accent, 22)
                                            : IM_COL32(255, 255, 255, 13);
            dl->AddRectFilled(lr.min, lr.max, bg, 12.0f);
            dl->AddRectFilled(lr.min, ImVec2(lr.min.x + 5.0f, lr.max.y), lk.accent, 12.0f, ImDrawFlags_RoundLeft);
            dl->AddRect(lr.min, lr.max,
                        focused ? WithAlpha(lk.accent, 210)
                                : (lk.isSupport ? WithAlpha(lk.accent, 85) : IM_COL32(255, 255, 255, 30)),
                        12.0f, 1.0f);
            if (focused) SetFocus(c, lr, 12.0f);

            // Compact brand badge pill + title + subtle host preview
            const float bw = draw::PillWidth(m_f.displayBold, th::kFontSmall - 5, lk.badge.c_str());
            const float bx = lr.max.x - bw - 12.0f;
            draw::Pill(dl, m_f.displayBold, th::kFontSmall - 5, ImVec2(bx, lr.min.y + 10.0f), WithAlpha(lk.accent, 48),
                       lk.accent, lk.badge.c_str());

            const float textW = (std::max)(80.0f, bx - (lr.min.x + 18.0f) - 10.0f);
            draw::Text(dl, m_f.displayBold, th::kFontSmall + 1, ImVec2(lr.min.x + 18.0f, lr.min.y + 10.0f), Ink(),
                       lk.title.c_str(), textW);
            draw::Text(dl, m_f.condensed, th::kFontSmall - 1, ImVec2(lr.min.x + 18.0f, lr.min.y + 37.0f), InkMuted(),
                       lk.host.c_str(), lr.W() - 32.0f);
        }
    }

    // All contextual gamepad actions live cleanly in the unified bottom legend bar.
    c.hints.clear();
    if (m_detailsLinkIndex >= 0) {
        c.hints.push_back({"A", T(S::OpenQr)});
        if (inst && !uninstalling && state == core::InstallState::UpdateAvailable) c.hints.push_back({"X", T(S::Launch)});
        if (inst && !uninstalling && snap.relay.connected)
            c.hints.push_back({"Y", armed ? T(S::ConfirmUninstall) : T(S::Uninstall)});
        c.hints.push_back({"B", T(S::HintBack)});
    } else {
        const char* primary = PrimaryActionLabel(snap, m_detailsItem);
        if (!item.IsPcOnly() && state == core::InstallState::Installed && !busy) primary = T(S::Launch);
        if (!busy && !uninstalling) c.hints.push_back({"A", primary});
        if (inst && !uninstalling && state == core::InstallState::UpdateAvailable) c.hints.push_back({"X", T(S::Launch)});
        if (inst && !uninstalling) {
            if (snap.relay.connected)
                c.hints.push_back({"Y", armed ? T(S::ConfirmUninstall) : T(S::Uninstall)});
            else if (state == core::InstallState::Installed)
                c.hints.push_back({"Y", T(S::HintRelayGuide)});
        }
        if (hasPage) c.hints.push_back({"Menu", T(S::HintGitHub)});
        c.hints.push_back({"B", T(S::HintBack)});
    }
}

void Shell::UsbPage(Ctx& c) {
    const auto& snap = *c.snap;
    const auto& list = snap.localPackages;
    const int n = static_cast<int>(list.size());
    if (m_usbLive) {
        const auto& in = *c.in;
        if (in.Has(Action::Back)) {
            m_usbOpen = false;
            return;
        }
        if (in.Has(Action::Up)) m_usbIndex = (std::max)(0, m_usbIndex - 1);
        if (in.Has(Action::Down)) m_usbIndex = (std::min)((std::max)(0, n - 1), m_usbIndex + 1);
        if (in.Has(Action::Secondary) && !snap.scanningLocal) m_store->ScanLocalPackages();
        if (in.Has(Action::Accept) && n > 0 && !snap.scanningLocal) {
            if (!snap.relay.connected) {
                OpenRelayGuide(c.time, true);
                return;
            }
            m_store->InstallFromFile(list[static_cast<size_t>(m_usbIndex)].path);
            m_usbOpen = false;
            m_blade = Downloads;
            return;
        }
    }
    m_usbIndex = (std::clamp)(m_usbIndex, 0, (std::max)(0, n - 1));

    ImDrawList* dl = c.dl;
    const Rect& a = c.area;
    dl->AddText(m_f.displayBold, th::kFontHeading, a.min, Ink(), T(S::UsbTitle));
    const std::wstring extInstall = paths::ExternalInstallDir();
    const bool hasUsb = !extInstall.empty();
    const std::string displayFolder = hasUsb ? paths::ToUtf8(extInstall) : std::string("E:\\xb-vault\\install");
    {
        const float titleW = draw::Measure(m_f.displayBold, th::kFontHeading, T(S::UsbTitle)).x;
        draw::Pill(dl, m_f.mono, th::kFontSmall - 2, ImVec2(a.min.x + titleW + 18.0f, a.min.y + 4.0f),
                   hasUsb ? WithAlpha(m_pal.color, 95) : IM_COL32(255, 255, 255, 22),
                   hasUsb ? Ink() : InkMuted(), displayFolder.c_str());
    }
    if (n > 0) {
        const std::string cnt = std::to_string(n) + " " + (n == 1 ? T(S::PackagesFoundSingular) : T(S::PackagesFoundPlural));
        const float cw = draw::Measure(m_f.mono, th::kFontSmall, cnt.c_str()).x;
        dl->AddText(m_f.mono, th::kFontSmall, ImVec2(a.max.x - cw, a.min.y + 8.0f), InkMuted(), cnt.c_str());
    }

    const Rect area{ImVec2(a.min.x, a.min.y + 62), a.max};
    const bool isScanning = snap.scanningLocal || (!snap.scannedLocal && n == 0);
    if (isScanning || n == 0) {
        // Centered onboarding / scanning card with vector USB emblem, folder pill, format chips and rescan cue.
        const float cardW = (std::min)(980.0f, area.W() - 40.0f);
        const float cardH = isScanning ? 340.0f : 436.0f;
        const ImVec2 cc(area.Center().x, area.min.y + (area.H() - cardH) * 0.44f + cardH * 0.5f);
        const Rect card{ImVec2(cc.x - cardW * 0.5f, cc.y - cardH * 0.5f),
                        ImVec2(cc.x + cardW * 0.5f, cc.y + cardH * 0.5f)};

        dl->AddRectFilled(ImVec2(card.min.x + 6, card.min.y + 10), ImVec2(card.max.x + 6, card.max.y + 10),
                          IM_COL32(0, 0, 0, 75), 22.0f);
        dl->AddRectFilled(card.min, card.max, IM_COL32(8, 14, 24, 185), 22.0f);
        dl->AddRectFilled(card.min, ImVec2(card.max.x, card.min.y + 5.0f), m_pal.color, 22.0f, ImDrawFlags_RoundTop);
        dl->AddRect(card.min, card.max, IM_COL32(255, 255, 255, 36), 22.0f, 1.25f);

        const ImVec2 iconC(cc.x, card.min.y + 78.0f);
        dl->AddCircleFilled(iconC, 46.0f, WithAlpha(m_pal.color, 44), 40);
        dl->AddCircle(iconC, 46.0f, WithAlpha(m_pal.light, 110), 40, 1.5f);

        if (isScanning) {
            // Animated dual-arc spinner
            const float a0 = static_cast<float>(c.time * 3.4);
            dl->PathArcTo(iconC, 30.0f, a0, a0 + 2.3f, 24);
            dl->PathStroke(m_pal.light, 4.0f, ImDrawFlags_None);
            dl->PathArcTo(iconC, 20.0f, -a0 * 1.3f, -a0 * 1.3f + 2.0f, 20);
            dl->PathStroke(WithAlpha(Ink(), 185), 3.0f, ImDrawFlags_None);

            draw::CenteredText(dl, m_f.displayBold, th::kFontHeading + 2, ImVec2(cc.x, card.min.y + 158.0f), Ink(),
                               T(S::UsbScanning));
            const float pw = draw::PillWidth(m_f.mono, th::kFontBody, displayFolder.c_str());
            draw::Pill(dl, m_f.mono, th::kFontBody, ImVec2(cc.x - pw * 0.5f, card.min.y + 198.0f),
                       WithAlpha(m_pal.color, 95), Ink(), displayFolder.c_str());
            draw::CenteredText(dl, m_f.body, th::kFontBody, ImVec2(cc.x, card.min.y + 272.0f), InkMuted(),
                               T(S::UsbScanningSub));
        } else {
            // Clean vector USB flash drive icon
            const ImU32 ic = hasUsb ? m_pal.light : InkMuted();
            // Connector plug
            dl->AddRect(ImVec2(iconC.x - 11.0f, iconC.y - 25.0f), ImVec2(iconC.x + 11.0f, iconC.y - 10.0f), ic, 2.0f,
                        2.2f);
            dl->AddRectFilled(ImVec2(iconC.x - 6.0f, iconC.y - 20.0f), ImVec2(iconC.x - 2.0f, iconC.y - 16.0f), ic, 1.0f);
            dl->AddRectFilled(ImVec2(iconC.x + 2.0f, iconC.y - 20.0f), ImVec2(iconC.x + 6.0f, iconC.y - 16.0f), ic, 1.0f);
            // Drive body
            dl->AddRectFilled(ImVec2(iconC.x - 17.0f, iconC.y - 10.0f), ImVec2(iconC.x + 17.0f, iconC.y + 25.0f),
                              WithAlpha(m_pal.color, hasUsb ? 115 : 40), 6.0f);
            dl->AddRect(ImVec2(iconC.x - 17.0f, iconC.y - 10.0f), ImVec2(iconC.x + 17.0f, iconC.y + 25.0f), ic, 6.0f,
                        2.4f);
            dl->AddCircleFilled(ImVec2(iconC.x, iconC.y + 13.0f), 4.0f, ic, 12);

            draw::CenteredText(dl, m_f.displayBold, th::kFontHeading + 2, ImVec2(cc.x, card.min.y + 154.0f), Ink(),
                               hasUsb ? T(S::UsbEmptyTitle) : T(S::UsbNoDriveTitle));

            // Prominent target folder pill
            const float pw = draw::PillWidth(m_f.mono, th::kFontBody, displayFolder.c_str()) + 16.0f;
            const Rect fpill{ImVec2(cc.x - pw * 0.5f, card.min.y + 188.0f),
                             ImVec2(cc.x + pw * 0.5f, card.min.y + 230.0f)};
            dl->AddRectFilled(fpill.min, fpill.max, WithAlpha(m_pal.color, 72), 21.0f);
            dl->AddRect(fpill.min, fpill.max, WithAlpha(m_pal.light, 175), 21.0f, 1.5f);
            draw::CenteredText(dl, m_f.mono, th::kFontBody, fpill.Center(), Ink(), displayFolder.c_str());

            // Friendly instructions centered inside card
            const float paraW = cardW - 110.0f;
            const char* hintText = hasUsb ? T(S::UsbEmptyDropHint) : T(S::UsbNoDriveHint);
            draw::Paragraph(dl, m_f.body, th::kFontBody, ImVec2(cc.x - paraW * 0.5f, card.min.y + 252.0f),
                            IM_COL32(0xD2, 0xDC, 0xE6, 225), hintText, paraW, 3);

            // Supported format pills centered
            static const char* kFmts[] = {".MSIX", ".APPX", ".MSIXBUNDLE", ".APPXBUNDLE", ".ZIP"};
            float totalW = 0.0f;
            for (const char* tag : kFmts) totalW += draw::PillWidth(m_f.mono, th::kFontSmall - 2, tag) + 10.0f;
            totalW -= 10.0f;
            float fx = cc.x - totalW * 0.5f;
            const float fy = card.max.y - 64.0f;
            for (const char* tag : kFmts) {
                const float fw = draw::PillWidth(m_f.mono, th::kFontSmall - 2, tag);
                draw::Pill(dl, m_f.mono, th::kFontSmall - 2, ImVec2(fx, fy), IM_COL32(255, 255, 255, 22), m_pal.light,
                           tag);
                fx += fw + 10.0f;
            }
        }
    } else {
        const float rowH = 84.0f, gap = 8.0f;
        const float itemY = m_usbIndex * (rowH + gap);
        float target = m_usbScroll;
        if (itemY < target) target = itemY;
        if (itemY + rowH > target + area.H()) target = itemY + rowH - area.H();
        m_usbScroll += (target - m_usbScroll) * (1.0f - std::exp(-ImGui::GetIO().DeltaTime * 16.0f));
        dl->PushClipRect(area.min, area.max, true);
        for (int i = 0; i < n; ++i) {
            const float y = area.min.y + i * (rowH + gap) - m_usbScroll;
            if (y > area.max.y || y + rowH < area.min.y) continue;
            const auto& f = list[static_cast<size_t>(i)];
            const Rect r{ImVec2(area.min.x, y), ImVec2(area.max.x, y + rowH)};
            const bool focused = i == m_usbIndex;
            dl->AddRectFilled(r.min, r.max, IM_COL32(8, 16, 22, 145), 12.0f);
            dl->AddRect(r.min, r.max, IM_COL32(255, 255, 255, 34), 12.0f, 1.0f);
            if (focused) SetFocus(c, r, 12.0f);

            // Extension badge on the right next to size
            std::string extBadge;
            if (const size_t dot = f.name.find_last_of('.'); dot != std::string::npos)
                extBadge = ToUpperUtf8(f.name.substr(dot));
            char size[32];
            snprintf(size, sizeof(size), "%.1f MB", static_cast<double>(f.size) / (1024.0 * 1024.0));
            const float sw = draw::Measure(m_f.mono, th::kFontSmall, size).x;
            dl->AddText(m_f.mono, th::kFontSmall, ImVec2(r.max.x - sw - 22, r.Center().y - 10), InkMuted(), size);
            float rightReserve = sw + 44.0f;
            if (!extBadge.empty()) {
                const float bw = draw::PillWidth(m_f.mono, th::kFontSmall - 3, extBadge.c_str());
                draw::Pill(dl, m_f.mono, th::kFontSmall - 3,
                           ImVec2(r.max.x - rightReserve - bw, r.Center().y - (th::kFontSmall + 8.0f) * 0.5f),
                           WithAlpha(m_pal.color, 85), Ink(), extBadge.c_str());
                rightReserve += bw + 18.0f;
            }
            draw::Text(dl, m_f.displayBold, th::kFontHeading - 2, ImVec2(r.min.x + 20, r.min.y + 10), Ink(),
                       f.name.c_str(), r.W() - rightReserve - 24.0f);
            draw::Text(dl, m_f.condensed, th::kFontBody - 2, ImVec2(r.min.x + 20, r.min.y + 47), InkMuted(),
                       f.where.c_str(), r.W() - rightReserve - 24.0f);
        }
        dl->PopClipRect();
    }
    c.hints.clear();
    if (n > 0 && !snap.scanningLocal) c.hints.push_back({"A", T(S::Install)});
    if (!snap.scanningLocal) c.hints.push_back({"X", T(S::Rescan)});
    c.hints.push_back({"B", T(S::HintBack)});
}

}  // namespace xbv::ui
