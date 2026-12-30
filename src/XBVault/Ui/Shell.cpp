#include "pch.h"
#include "Ui/Shell.h"
#include "Gfx/TextureCache.h"
#include "Platform/PackageService.h"
#include "Platform/Paths.h"
#include "Ui/BladeArt.h"
#include "Ui/Strings.h"
#include "Ui/Theme.h"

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

void Shell::Frame(const input::Actions& in, double time, bool gamepadConnected) {
    const auto snapPtr = m_store->Snapshot();  // keep alive for the whole frame
    Ctx c;
    c.snap = snapPtr.get();
    c.in = &in;
    c.dl = ImGui::GetForegroundDrawList();
    c.time = time;
    c.dt = ImGui::GetIO().DeltaTime;
    blade::NotePresses(in, time);

    // Sub-pages only take input from the frame after they open, so the A press
    // that opens one is not also handled by it.
    m_detailsLive = m_detailsItem >= 0;
    m_keyboardLive = m_keyboard.IsOpen();
    m_usbLive = m_usbOpen;

    // Like the reference (setPage + clamp), LB/RB stop at the first/last blade.
    if (in.Has(Action::PrevBlade)) m_blade = (std::max)(0, m_blade - 1);
    if (in.Has(Action::NextBlade)) m_blade = (std::min)(BladeCount - 1, m_blade + 1);
    if (m_blade != m_lastBlade) {  // leaving a blade closes its sub-pages
        m_detailsItem = -1;
        m_keyboard.Close();
        m_usbOpen = false;
        m_armedUninstall.clear();
        m_detailsLive = m_keyboardLive = m_usbLive = false;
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
        m_animInit = true;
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
                                std::to_string(m_detailsItem) + "/" + (m_keyboard.IsOpen() ? "k" : "") + (m_usbOpen ? "u" : "");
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

    DrawBackground(c.dl, c.time);
    Rect content{};
    DrawBlades(c.dl, content);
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
    if (c.hasFocus) {  // one flat highlight that glides between focused items
        m_focusGlide.To(c.focus, c.focusRounding, c.dt, 22.0f);
        const Rect& g = m_focusGlide.r;
        c.dl->AddRectFilled(g.min, g.max, IM_COL32(255, 255, 255, 0x1C), m_focusGlide.rounding);
        c.dl->AddRect(g.min, g.max, IM_COL32(255, 255, 255, 0xEE), m_focusGlide.rounding, 3.0f);
        c.dl->AddRect(ImVec2(g.min.x - 3, g.min.y - 3), ImVec2(g.max.x + 3, g.max.y + 3), IM_COL32(255, 255, 255, 0x40),
                      m_focusGlide.rounding + 3.0f, 1.0f);
    }
    {
        const float e = m_pageTween.Progress(time);
        anim::Transform(c.dl, contentStart, ImVec2((1.0f - e) * 48.0f * m_pageDir, 0.0f), e);
    }
    if (m_blade != m_lastBlade) {  // a view jumped to another blade (e.g. Install -> Downloads)
        m_detailsItem = -1;
        m_keyboard.Close();
        m_usbOpen = false;
        m_lastBlade = m_blade;
    }

    // Black -> transparent fades where the blades meet the bars, so the blades and
    // the page read as sliding *inside* the frame.
    {
        const float top = th::kTopBarH, bottom = th::kHeight - th::kBottomBarH, h = 44.0f;
        c.dl->AddRectFilledMultiColor(ImVec2(0, top), ImVec2(th::kWidth, top + h), IM_COL32(0, 0, 0, 170), IM_COL32(0, 0, 0, 170),
                                      IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0));
        c.dl->AddRectFilledMultiColor(ImVec2(0, bottom - h), ImVec2(th::kWidth, bottom), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0),
                                      IM_COL32(0, 0, 0, 170), IM_COL32(0, 0, 0, 170));
    }

    DrawHeader(c, gamepadConnected);
    DrawHints(c);
    DrawToast(c);
}

void Shell::DrawLogo(ImDrawList* dl, ImVec2 center, float size, double time) {
    ImVec2 texSize;
    const ImTextureID tex = m_logoUrl.empty() ? ImTextureID_Invalid : m_textures->Get(m_logoUrl, &texSize);
    if (tex != ImTextureID_Invalid) {
        const float h = size * 0.5f;
        dl->AddImage(ImTextureRef(tex), ImVec2(center.x - h, center.y - h), ImVec2(center.x + h, center.y + h));
    } else {  // fallback while loading / if the asset is missing
        draw::VaultDial(dl, center, size * 0.46f, IM_COL32(0x1A, 0x1A, 0x1A, 255), IM_COL32(0xE8, 0xF5, 0xD0, 255),
                        static_cast<float>(time * 0.25));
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
    // Reference body background #111510 + the blade container's brushed-metal backdrop:
    // linear-gradient(90deg, #656e70, #dfe3e2 3%, #a3adae 97%, #4c5558).
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(th::kWidth, th::kHeight), IM_COL32(0x11, 0x15, 0x10, 255));
    const float w = th::kWidth;
    const ImU32 c0 = IM_COL32(0x65, 0x6e, 0x70, 255), c1 = IM_COL32(0xdf, 0xe3, 0xe2, 255), c2 = IM_COL32(0xa3, 0xad, 0xae, 255),
                c3 = IM_COL32(0x4c, 0x55, 0x58, 255);
    dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(w * 0.03f, th::kHeight), c0, c1, c1, c0);
    dl->AddRectFilledMultiColor(ImVec2(w * 0.03f, 0), ImVec2(w * 0.97f, th::kHeight), c1, c2, c2, c1);
    dl->AddRectFilledMultiColor(ImVec2(w * 0.97f, 0), ImVec2(w, th::kHeight), c2, c3, c3, c2);
}

void Shell::DrawBlades(ImDrawList* dl, Rect& content) {
    // Layout and z-order from the reference: inactive blades are 90 px rails, the
    // active slot takes the rest (its own rail + the page). The blade position is
    // fractional while sliding: every rail and the page edges interpolate between
    // the two integer layouts with the reference's 420 ms cubic-bezier(.22,.68,.2,1).
    const float pos = (std::clamp)(m_bladeTween.Value(m_now), 0.0f,
                                   static_cast<float>(BladeCount - 1));
    const int k0 = static_cast<int>(std::floor(pos));
    const int k1 = (std::min)(BladeCount - 1, k0 + 1);
    const float f = pos - static_cast<float>(k0);
    const float R = blade::kRail;
    const float y0 = th::kTopBarH - 2.0f, y1 = th::kHeight - th::kBottomBarH + 2.0f;

    auto slotAt = [&](int i, int k) {
        return i <= k ? th::kBladePad + i * R : th::kWidth - th::kBladePad - (BladeCount - i) * R;
    };
    auto slotX = [&](int i) { return slotAt(i, k0) + (slotAt(i, k1) - slotAt(i, k0)) * f; };
    auto mirrored = [&](int i) { return f < 0.5f ? i > k0 : i > k1; };
    const float pageL0 = slotAt(k0, k0) + R, pageL1 = slotAt(k1, k1) + R;
    const float pageR0 = th::kWidth - th::kBladePad - (BladeCount - 1 - k0) * R;
    const float pageR1 = th::kWidth - th::kBladePad - (BladeCount - 1 - k1) * R;
    const Rect page{ImVec2(pageL0 + (pageL1 - pageL0) * f, y0), ImVec2(pageR0 + (pageR1 - pageR0) * f, y1)};
    blade::Page(dl, page, m_pal);

    // z-order: the active blade lowest, then outer -> inner on each side.
    const int active = m_blade;
    blade::Draw(dl, slotX(active), y0, y1, mirrored(active), &m_pal, m_f.body, th::kFontBladeLabel, T(kBladeNames[active]));
    for (int i = 0; i < BladeCount; ++i)
        if (i != active && !mirrored(i))
            blade::Draw(dl, slotX(i), y0, y1, false, nullptr, m_f.body, th::kFontBladeLabel, T(kBladeNames[i]));
    for (int i = BladeCount - 1; i >= 0; --i)
        if (i != active && mirrored(i))
            blade::Draw(dl, slotX(i), y0, y1, true, nullptr, m_f.body, th::kFontBladeLabel, T(kBladeNames[i]));

    // Content: inside the page, clear of the 17 px blade overlap, inside TV title-safe.
    content.min = ImVec2((std::max)(page.min.x + blade::kOverflow + 30.0f, th::kSafeX), th::kTopBarH + 24.0f);
    content.max = ImVec2((std::min)(page.max.x - blade::kOverflow - 30.0f, th::kWidth - th::kSafeX),
                         th::kHeight - th::kBottomBarH - 20.0f);
}

void Shell::DrawHeader(Ctx& c, bool gamepadConnected) {
    // Fixed full-width title bar, after the desktop app: its green title gradient and
    // the sidebar brand ("XB HOMEBREW" letter-spaced over a big "VAULT", Oxanium Bold,
    // MainWindow.axaml:295-311), then the page header (section title + subtitle).
    ImDrawList* dl = c.dl;
    blade::TopBar(dl, Rect{ImVec2(0, 0), ImVec2(th::kWidth, th::kTopBarH)}, m_pal);
    const ImU32 ink = IM_COL32(0x1A, 0x1A, 0x1A, 255);  // desktop title-bar text #1A1A1A
    const ImU32 inkSoft = IM_COL32(0x1A, 0x1A, 0x1A, 175);
    const float y = 22.0f;  // content sits high in the bar (maintainer)

    DrawLogo(dl, ImVec2(th::kSafeX + 30.0f, y + 32.0f), 64.0f, c.time);
    float x = th::kSafeX + 76.0f;
    const float wTop = draw::TrackedText(dl, m_f.displayBold, 18.0f, ImVec2(x + 2.0f, y + 2.0f), inkSoft, "XB HOMEBREW", 3.0f);
    const float wBig = draw::TrackedText(dl, m_f.displayBold, 40.0f, ImVec2(x, y + 20.0f), ink, "VAULT", 5.0f);
    x += (std::max)(wTop, wBig) + 34.0f;
    dl->AddRectFilled(ImVec2(x, y + 6.0f), ImVec2(x + 2.0f, y + 62.0f), IM_COL32(0x1A, 0x1A, 0x1A, 90));
    x += 30.0f;

    std::string title = T(kBladeNames[m_blade]);
    for (char& ch : title) ch = static_cast<char>(toupper(static_cast<unsigned char>(ch)));
    const S subs[] = {S::SubBrowse, S::SubInstalled, S::SubDownloads, S::SubSettings, S::SubAbout};
    // Section title slides/fades with the page.
    const float e = m_pageTween.Progress(c.time);
    const int titleStart = dl->VtxBuffer.Size;
    const float tw = draw::TrackedText(dl, m_f.displayBold, 34.0f, ImVec2(x, y + 2.0f), ink, title.c_str(), 2.0f);
    dl->AddText(m_f.display, 21.0f, ImVec2(x, y + 42.0f), inkSoft, T(subs[m_blade]));
    anim::Transform(dl, titleStart, ImVec2((1.0f - e) * 24.0f * m_pageDir, 0.0f), e);

    // Self-update badge after the title, gently breathing.
    {
        const auto st = c.snap->self.state;
        const char* badge = st == svc::SelfUpdate::State::Available        ? T(S::SelfAvailable)
                            : st == svc::SelfUpdate::State::ReadyToRestart ? T(S::SelfReady)
                            : st == svc::SelfUpdate::State::Installing     ? T(S::SelfInstalling)
                                                                           : nullptr;
        if (badge) {
            std::string text = badge;
            if (st == svc::SelfUpdate::State::Available) text += "  v" + c.snap->self.latest;
            const int a = static_cast<int>(200 + 55 * std::sin(c.time * 3.0));
            draw::Pill(dl, m_f.displayBold, th::kFontSmall, ImVec2(x + tw + 24.0f, y + 2.0f), IM_COL32(0x1A, 0x1A, 0x1A, a),
                       IM_COL32(0xE8, 0xF5, 0xD0, 255), text.c_str());
        }
    }

    char line[96];
    const double gb = static_cast<double>(c.snap->stagingFreeBytes) / (1024.0 * 1024.0 * 1024.0);
    snprintf(line, sizeof(line), "%.1f GB %s", gb, T(S::Free));
    const float rx = th::kWidth - th::kSafeX;
    const ImVec2 ts = draw::Measure(m_f.mono, th::kFontBody, line);
    dl->AddText(m_f.mono, th::kFontBody, ImVec2(rx - ts.x, y + 4.0f), ink, line);
    const char* pad = gamepadConnected ? T(S::Gamepad) : T(S::NoGamepad);
    const ImVec2 ps = draw::Measure(m_f.displayBold, th::kFontSmall, pad);
    dl->AddCircleFilled(ImVec2(rx - ps.x - 14.0f, y + 47.0f), 6.0f, gamepadConnected ? IM_COL32(0x1A, 0x5C, 0x12, 255) : th::kDanger);
    dl->AddText(m_f.displayBold, th::kFontSmall, ImVec2(rx - ps.x, y + 35.0f), inkSoft, pad);

    const char* status = nullptr;
    switch (c.snap->catalogStatus) {
        case svc::CatalogStatus::Loading: status = T(S::LoadingCatalog); break;
        case svc::CatalogStatus::Offline: status = T(S::OfflineCatalog); break;
        case svc::CatalogStatus::Error: status = T(S::CatalogError); break;
        case svc::CatalogStatus::Ready: break;
    }
    if (status) {
        const ImVec2 ss = draw::Measure(m_f.bodyBold, th::kFontSmall, status);
        dl->AddText(m_f.bodyBold, th::kFontSmall, ImVec2(rx - ss.x - ps.x - 60.0f, y + 35.0f), IM_COL32(0x6A, 0x1A, 0x0A, 255), status);
    }
}

void Shell::DrawHints(Ctx& c) {
    // Fixed, flat, full-width button bar (half height): hints left, LB/RB centre, blade dots right.
    ImDrawList* dl = c.dl;
    const float top = th::kHeight - th::kBottomBarH;
    blade::BottomBar(dl, Rect{ImVec2(0, top), ImVec2(th::kWidth, th::kHeight)}, m_pal);
    const ImU32 fg = IM_COL32(0xF0, 0xF0, 0xF0, 255), dim = IM_COL32(0x8B, 0x8D, 0x91, 255);  // desktop BladesText / TextMuted
    const float gh = 34.0f;
    const float y = top + (th::kBottomBarH - gh) * 0.5f + 1.0f;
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
        dl->AddText(m_f.body, 26.0f, ImVec2(x, y + 2.0f), fg, h.text);
        x += draw::Measure(m_f.body, 26.0f, h.text).x + 36.0f;
    }

    const float cx = th::kWidth * 0.5f;
    const float lb = draw::Measure(m_f.bodyBold, 20.0f, "LB").x + 20.0f;
    blade::Chip(dl, m_f.bodyBold, 20.0f, ImVec2(cx - 30.0f - lb, y + 3.0f), "LB", m_blade > 0 ? fg : dim);
    DrawLogo(dl, ImVec2(cx, y + gh * 0.5f), 34.0f, c.time);
    blade::Chip(dl, m_f.bodyBold, 20.0f, ImVec2(cx + 30.0f, y + 3.0f), "RB", m_blade < BladeCount - 1 ? fg : dim);

    // Blade dots; the active marker slides along with the blades.
    const float pos = m_bladeTween.Value(c.time);
    const float step = 28.0f;
    const float dx0 = th::kWidth - th::kSafeX - static_cast<float>(BladeCount) * step;
    for (int i = 0; i < BladeCount; ++i)
        dl->AddCircle(ImVec2(dx0 + step * (i + 0.5f), y + gh * 0.5f), 6.0f, dim, 0, 2.0f);
    dl->AddCircleFilled(ImVec2(dx0 + step * (pos + 0.5f), y + gh * 0.5f), 7.5f, m_pal.color);
}

void Shell::DrawToast(Ctx& c) {
    if (c.snap->toastSerial != m_seenToast) {
        m_seenToast = c.snap->toastSerial;
        m_toastText = c.snap->toast;
        m_toastShownAt = c.time;
        m_toastUntil = c.time + 4.0;
    }
    if (m_toastText.empty() || c.time > m_toastUntil) return;
    // Slides down from under the title bar, fades out at the end.
    const float in = anim::EaseBlade(static_cast<float>((c.time - m_toastShownAt) / 0.35));
    const float out = (std::min)(1.0f, static_cast<float>((m_toastUntil - c.time) / 0.4));
    const float a = in * out;
    const ImVec2 ts = draw::Measure(m_f.bodyBold, th::kFontBody, m_toastText.c_str());
    const float w = ts.x + 56.0f, h = ts.y + 26.0f;
    const ImVec2 min((th::kWidth - w) * 0.5f, th::kTopBarH + 14.0f - (1.0f - in) * 40.0f);
    const int start = c.dl->VtxBuffer.Size;
    c.dl->AddRectFilled(min, ImVec2(min.x + w, min.y + h), IM_COL32(0x0D, 0x11, 0x17, 240), 10.0f);
    c.dl->AddRectFilled(min, ImVec2(min.x + 6.0f, min.y + h), m_pal.color, 10.0f, ImDrawFlags_RoundLeft);
    c.dl->AddText(m_f.bodyBold, th::kFontBody, ImVec2(min.x + 30.0f, min.y + 13.0f), IM_COL32(0xF0, 0xF0, 0xF0, 255),
                  m_toastText.c_str());
    anim::Transform(c.dl, start, ImVec2(0, 0), a);
}

void Shell::OpenGitHub(const svc::StoreSnapshot& snap, int itemIndex) {
    if (itemIndex < 0 || static_cast<size_t>(itemIndex) >= snap.catalog.items.size()) return;
    const auto& item = snap.catalog.items[static_cast<size_t>(itemIndex)];
    const std::string repo = item.GitHubRepo();
    const std::string url = !repo.empty() ? "https://github.com/" + repo : item.pageUrl;
    if (!url.empty()) pkg::OpenUri(url);
}

// ------------------------------------------------------------------ in-blade sub-pages

void Shell::DetailsPage(Ctx& c) {
    const auto& snap = *c.snap;
    if (m_detailsItem < 0 || static_cast<size_t>(m_detailsItem) >= snap.catalog.items.size()) {
        m_detailsItem = -1;
        return;
    }
    const auto& item = snap.catalog.items[static_cast<size_t>(m_detailsItem)];
    const auto state = snap.StateOf(static_cast<size_t>(m_detailsItem));
    const core::InstalledPackage* inst = snap.InstalledFor(static_cast<size_t>(m_detailsItem));
    const bool busy = snap.HasActiveJobFor(item.id);
    const bool armed = inst && m_armedUninstall == inst->fullName;
    const std::string repo = item.GitHubRepo();
    const bool hasPage = !repo.empty() || !item.pageUrl.empty();

    // Every action has its own button; nothing here takes focus.
    if (m_detailsLive) {
        const auto& in = *c.in;
        if (in.Has(Action::Back)) {
            if (armed) m_armedUninstall.clear();
            else { m_detailsItem = -1; return; }
        }
        if (in.Has(Action::Accept) && !busy) PrimaryAction(snap, m_detailsItem);
        if (in.Has(Action::Secondary) && inst && state == core::InstallState::UpdateAvailable) m_store->Launch(inst->familyName);
        if (in.Has(Action::Search) && inst) ArmOrConfirmUninstall(inst->fullName, c.time);
        if (in.Has(Action::Menu) && hasPage) OpenGitHub(snap, m_detailsItem);
    }

    ImDrawList* dl = c.dl;
    const Rect& a = c.area;
    // Header: title, meta, state.
    draw::Text(dl, m_f.displayBold, th::kFontHero + 4, a.min, Ink(), item.title.c_str(), a.W() - 360);
    std::string meta = item.category;
    if (!item.version.empty()) meta += "  ·  v" + item.version;
    if (!repo.empty()) meta += "  ·  " + repo;
    draw::Text(dl, m_f.mono, th::kFontBody, ImVec2(a.min.x, a.min.y + 58), InkMuted(), meta.c_str(), a.W());
    if (inst) {
        const std::string v = std::string(state == core::InstallState::UpdateAvailable ? T(S::UpdateAvailable) : T(S::Installed)) +
                              "  ·  v" + inst->version.ToString();
        const float w = draw::PillWidth(m_f.displayBold, th::kFontSmall, v.c_str());
        draw::Pill(dl, m_f.displayBold, th::kFontSmall, ImVec2(a.max.x - w, a.min.y + 8), m_pal.dark, IM_COL32(255, 255, 255, 255),
                   v.c_str());
    }

    // Left: art + readout. Right: description, compatibility, people.
    const float top = a.min.y + 110.0f;
    const Rect art{ImVec2(a.min.x, top), ImVec2(a.min.x + 440, top + 330)};
    ItemArt(c, m_detailsItem, art, 16.0f, ImDrawFlags_RoundAll, /*showcase=*/true);
    struct Fact {
        const char* key;
        std::string value;
    };
    const Fact facts[] = {
        {T(S::Version), item.version.empty() ? "-" : item.version},
        {T(S::Released), item.releaseDate.empty() ? "-" : item.releaseDate},
        {T(S::FirstRelease), item.firstReleaseDate.empty() ? "-" : item.firstReleaseDate},
        {T(S::Compatibility), item.compatibility.empty() ? "-" : item.compatibility},
    };
    float fy = art.max.y + 22.0f;
    for (const Fact& f : facts) {
        dl->AddText(m_f.displayBold, th::kFontSmall - 2, ImVec2(art.min.x, fy), InkMuted(), f.key);
        draw::Text(dl, m_f.mono, th::kFontSmall, ImVec2(art.min.x + 170.0f, fy - 1.0f), Ink(), f.value.c_str(), art.W() - 170.0f);
        dl->AddLine(ImVec2(art.min.x, fy + 30.0f), ImVec2(art.max.x, fy + 30.0f), (Ink() & ~IM_COL32_A_MASK) | (0x30u << IM_COL32_A_SHIFT), 1.0f);
        fy += 38.0f;
    }

    const float tx = art.max.x + 40.0f, tw = a.max.x - tx;
    float y = top;
    y += draw::Paragraph(dl, m_f.body, th::kFontBody + 2, ImVec2(tx, y), Ink(), item.description.c_str(), tw, 6) + 24.0f;
    std::string people;
    for (const auto& p : item.contributors) {
        if (!people.empty()) people += ", ";
        people += p.name;
    }
    if (!people.empty()) {
        const std::string line = std::string(T(S::Contributors)) + ": " + people;
        y += draw::Paragraph(dl, m_f.body, th::kFontSmall, ImVec2(tx, y), InkMuted(), line.c_str(), tw, 3) + 16.0f;
    }
    if (!item.features.empty()) {
        for (size_t i = 0; i < item.features.size() && i < 4; ++i) {
            const std::string line = "•  " + item.features[i];
            draw::Text(dl, m_f.body, th::kFontSmall, ImVec2(tx, y), Ink(), line.c_str(), tw);
            y += 30.0f;
        }
    }

    // Action row (bottom of the page): glyph buttons, no focus.
    float bx = a.min.x;
    const float by = a.max.y - 60.0f;
    auto button = [&](const char* glyph, const std::string& label, bool primary, bool enabled = true, ImU32 ink = 0) {
        bx += blade::ActionButton(dl, m_f.bodyBold, m_f.displayBold, th::kFontBody + 2, ImVec2(bx, by), glyph, label.c_str(),
                                  ink ? ink : Ink(), primary, enabled) + 34.0f;
    };
    const char* primary = PrimaryActionLabel(snap, m_detailsItem);
    if (state == core::InstallState::Installed && !busy) primary = T(S::Launch);
    button("A", primary, true, !busy);
    if (inst && state == core::InstallState::UpdateAvailable) button("X", T(S::Launch), false);
    if (inst) button("Y", armed ? T(S::ConfirmUninstall) : T(S::Uninstall), false, true, armed ? IM_COL32(0x9a, 0x1e, 0x12, 255) : 0);
    if (hasPage) button("Menu", T(S::HintGitHub), false);

    c.hints = {{"B", T(S::HintBack)}};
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
    const float rw = blade::ActionButtonWidth(m_f.bodyBold, m_f.displayBold, th::kFontBody, "X", T(S::Rescan));
    blade::ActionButton(dl, m_f.bodyBold, m_f.displayBold, th::kFontBody, ImVec2(a.max.x - rw, a.min.y - 4), "X", T(S::Rescan),
                        Ink(), false, !snap.scanningLocal);

    const Rect area{ImVec2(a.min.x, a.min.y + 60), a.max};
    if (snap.scanningLocal || (!snap.scannedLocal && n == 0)) {
        dl->AddText(m_f.body, th::kFontBody, area.min, Ink(), T(S::UsbScanning));
    } else if (n == 0) {
        draw::Paragraph(dl, m_f.body, th::kFontBody, area.min, Ink(), T(S::UsbNone), area.W(), 3);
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
            dl->AddRectFilled(r.min, r.max, IM_COL32(255, 255, 255, 0x1c), 12.0f);
            if (focused) SetFocus(c, r, 12.0f);
            draw::Text(dl, m_f.displayBold, th::kFontHeading - 2, ImVec2(r.min.x + 20, r.min.y + 10), Ink(), f.name.c_str(), r.W() - 420);
            char size[32];
            snprintf(size, sizeof(size), "%.1f MB", static_cast<double>(f.size) / (1024.0 * 1024.0));
            const std::string where = f.where + "  ·  " + size;
            draw::Text(dl, m_f.mono, th::kFontSmall, ImVec2(r.min.x + 20, r.min.y + 48), InkMuted(), where.c_str(), r.W() - 420);
            if (focused) {
                const float bw = blade::ActionButtonWidth(m_f.bodyBold, m_f.displayBold, th::kFontBody, "A", T(S::Install));
                blade::ActionButton(dl, m_f.bodyBold, m_f.displayBold, th::kFontBody, ImVec2(r.max.x - bw - 20, r.min.y + 22), "A",
                                    T(S::Install), Ink());
            }
        }
        dl->PopClipRect();
    }
    c.hints = {{"B", T(S::HintBack)}};
}

}  // namespace xbv::ui
