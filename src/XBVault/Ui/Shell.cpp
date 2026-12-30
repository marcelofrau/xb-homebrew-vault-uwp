#include "pch.h"
#include "Ui/Shell.h"
#include "Gfx/TextureCache.h"
#include "Platform/PackageService.h"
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
    // Overlays only take input if they were already open when the frame began, so
    // the A press that opens one is not also handled by it.
    const bool detailsWasOpen = m_detailsItem >= 0;
    const bool confirmWasOpen = !m_confirmFullName.empty();
    c.overlayOpen = detailsWasOpen || confirmWasOpen;

    if (!c.overlayOpen) {
        // Like the reference (setPage + clamp), LB/RB stop at the first/last blade.
        if (in.Has(Action::PrevBlade)) m_blade = (std::max)(0, m_blade - 1);
        if (in.Has(Action::NextBlade)) m_blade = (std::min)(BladeCount - 1, m_blade + 1);
    }
    {
        const auto& p = th::kPal[m_blade];
        m_pal = blade::Palette{p[0], p[1], p[2], p[3], p[4]};
    }
    // Ease the blade slide (critically damped-ish, frame-rate independent).
    const float dt = ImGui::GetIO().DeltaTime;
    m_bladeAnim += (static_cast<float>(m_blade) - m_bladeAnim) * (1.0f - std::exp(-dt * 14.0f));

    DrawBackground(c.dl, c.time);
    Rect content{};
    DrawBlades(c.dl, content);
    c.area = content;
    DrawHeader(c, gamepadConnected);

    switch (m_blade) {
        case Browse: BrowseView(c); break;
        case Installed: InstalledView(c); break;
        case Downloads: DownloadsView(c); break;
        case Settings: SettingsView(c); break;
        case About: AboutView(c); break;
        default: break;
    }

    if (!c.overlayOpen) c.hints.push_back({"LB RB", T(S::HintBlade)});
    if (m_detailsItem >= 0) DetailsOverlay(c, detailsWasOpen && !confirmWasOpen);
    if (!m_confirmFullName.empty()) ConfirmOverlay(c, confirmWasOpen);
    DrawHints(c);
    DrawToast(c);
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
    // active slot takes the rest (its own rail + the page). Left of the active
    // blade, outer rails sit under inner ones and the active blade is lowest; the
    // right side is mirrored. The blades live between the two fixed bars.
    const int active = m_blade;
    const int rightCount = BladeCount - 1 - active;
    const float R = blade::kRail;
    const float y0 = th::kTopBarH - 30.0f, y1 = th::kHeight - th::kBottomBarH + 30.0f;  // tucked under the bars' round corners

    auto slotX = [&](int i) {
        return i <= active ? th::kBladePad + i * R : th::kWidth - th::kBladePad - (BladeCount - i) * R;
    };
    const Rect page{ImVec2(slotX(active) + R, y0), ImVec2(th::kWidth - th::kBladePad - rightCount * R, y1)};
    blade::Page(dl, page, m_pal);

    blade::Draw(dl, slotX(active), y0, y1, false, &m_pal, m_f.body, th::kFontBladeLabel, T(kBladeNames[active]));
    for (int i = 0; i < active; ++i)
        blade::Draw(dl, slotX(i), y0, y1, false, nullptr, m_f.body, th::kFontBladeLabel, T(kBladeNames[i]));
    for (int i = BladeCount - 1; i > active; --i)
        blade::Draw(dl, slotX(i), y0, y1, true, nullptr, m_f.body, th::kFontBladeLabel, T(kBladeNames[i]));

    // Content: inside the page, clear of the 17 px blade overlap, inside TV title-safe.
    content.min = ImVec2((std::max)(page.min.x + blade::kOverflow + 30.0f, th::kSafeX), th::kTopBarH + 22.0f);
    content.max = ImVec2((std::min)(page.max.x - blade::kOverflow - 30.0f, th::kWidth - th::kSafeX),
                         th::kHeight - th::kBottomBarH - 18.0f);
}

void Shell::DrawHeader(Ctx& c, bool gamepadConnected) {
    // Fixed full-width title bar in the reference header style, tinted per blade.
    ImDrawList* dl = c.dl;
    blade::TopBar(dl, Rect{ImVec2(0, 0), ImVec2(th::kWidth, th::kTopBarH)}, m_pal);

    const float y = th::kSafeY - 8.0f;
    auto shadowed = [&](ImFont* f, float size, ImVec2 p, ImU32 col, const char* t) {
        dl->AddText(f, size, ImVec2(p.x + 1.0f, p.y + 2.0f), IM_COL32(0, 0, 0, 0x9c), t);  // text-shadow 1px 2px 2px #0000009c
        dl->AddText(f, size, p, col, t);
    };
    draw::VaultDial(dl, ImVec2(th::kSafeX + 26.0f, y + 28.0f), 28.0f, IM_COL32(236, 240, 236, 255), m_pal.dark,
                    static_cast<float>(c.time * 0.25));
    float x = th::kSafeX + 70.0f;
    shadowed(m_f.displayBold, 40.0f, ImVec2(x, y + 6.0f), OnBar(), "XB Homebrew Vault");
    x += draw::Measure(m_f.displayBold, 40.0f, "XB Homebrew Vault").x + 26.0f;
    shadowed(m_f.display, 40.0f, ImVec2(x, y + 6.0f), IM_COL32(255, 255, 255, 170), "/");
    x += 34.0f;
    shadowed(m_f.display, 40.0f, ImVec2(x, y + 6.0f), OnBar(), T(kBladeNames[m_blade]));

    char line[96];
    const double gb = static_cast<double>(c.snap->stagingFreeBytes) / (1024.0 * 1024.0 * 1024.0);
    snprintf(line, sizeof(line), "%.1f GB %s", gb, T(S::Free));
    const float rx = th::kWidth - th::kSafeX;
    const ImVec2 ts = draw::Measure(m_f.mono, th::kFontBody, line);
    shadowed(m_f.mono, th::kFontBody, ImVec2(rx - ts.x, y + 2.0f), OnBar(), line);
    const char* pad = gamepadConnected ? T(S::Gamepad) : T(S::NoGamepad);
    const ImVec2 ps = draw::Measure(m_f.displayBold, th::kFontSmall, pad);
    dl->AddCircleFilled(ImVec2(rx - ps.x - 14.0f, y + 44.0f), 6.0f, gamepadConnected ? IM_COL32(0xdc, 0xf7, 0xa0, 255) : th::kWarning);
    shadowed(m_f.displayBold, th::kFontSmall, ImVec2(rx - ps.x, y + 32.0f), OnBar(), pad);

    const char* status = nullptr;
    switch (c.snap->catalogStatus) {
        case svc::CatalogStatus::Loading: status = T(S::LoadingCatalog); break;
        case svc::CatalogStatus::Offline: status = T(S::OfflineCatalog); break;
        case svc::CatalogStatus::Error: status = T(S::CatalogError); break;
        case svc::CatalogStatus::Ready: break;
    }
    if (status) {
        const ImVec2 ss = draw::Measure(m_f.bodyBold, th::kFontSmall, status);
        shadowed(m_f.bodyBold, th::kFontSmall, ImVec2((th::kWidth - ss.x) * 0.5f, y + 36.0f), IM_COL32(255, 236, 170, 255), status);
    }
}

void Shell::DrawHints(Ctx& c) {
    // Fixed full-width button bar in the reference footer style:
    // left = actions, centre = LB [dial] RB, right = blade position.
    ImDrawList* dl = c.dl;
    const float top = th::kHeight - th::kBottomBarH;
    blade::BottomBar(dl, Rect{ImVec2(0, top), ImVec2(th::kWidth, th::kHeight)}, m_pal);

    const float y = th::kHeight - th::kSafeY - 44.0f;
    float x = th::kSafeX;
    auto shadowed = [&](ImFont* f, float size, ImVec2 p, ImU32 col, const char* t) {
        dl->AddText(f, size, ImVec2(p.x, p.y + 2.0f), IM_COL32(0, 0, 0, 0x70), t);
        dl->AddText(f, size, p, col, t);
    };
    for (const Hint& h : c.hints) {
        if (std::string_view(h.glyph) == "LB RB") continue;  // centre group
        std::string g = h.glyph;
        size_t pos = 0;
        while (pos < g.size()) {
            const size_t sp = g.find(' ', pos);
            const std::string one = g.substr(pos, sp == std::string::npos ? std::string::npos : sp - pos);
            if (one.size() == 1) x += blade::FaceButton(dl, m_f.bodyBold, ImVec2(x, y), 40.0f, one[0]) + 10.0f;
            else x += blade::Chip(dl, m_f.bodyBold, 22.0f, ImVec2(x, y + 4.0f), one.c_str(), OnBar()) + 8.0f;
            if (sp == std::string::npos) break;
            pos = sp + 1;
        }
        shadowed(m_f.body, 30.0f, ImVec2(x, y + 2.0f), OnBar(), h.text);
        x += draw::Measure(m_f.body, 30.0f, h.text).x + 40.0f;
    }

    if (!c.overlayOpen) {
        // Centre: LB  [vault dial]  RB  (reference footer centre group).
        const float cx = th::kWidth * 0.5f;
        const float lb = draw::Measure(m_f.bodyBold, 22.0f, "LB").x + 22.0f;
        blade::Chip(dl, m_f.bodyBold, 22.0f, ImVec2(cx - 34.0f - lb, y + 6.0f), "LB",
                    m_blade > 0 ? OnBar() : IM_COL32(255, 255, 255, 90));
        draw::VaultDial(dl, ImVec2(cx, y + 20.0f), 22.0f, IM_COL32(236, 240, 236, 220), m_pal.dark, 0.0f);
        blade::Chip(dl, m_f.bodyBold, 22.0f, ImVec2(cx + 34.0f, y + 6.0f), "RB",
                    m_blade < BladeCount - 1 ? OnBar() : IM_COL32(255, 255, 255, 90));

        // Right: one dot per blade in its color.
        float dx = th::kWidth - th::kSafeX - BladeCount * 30.0f;
        for (int i = 0; i < BladeCount; ++i, dx += 30.0f) {
            const ImVec2 p(dx + 15.0f, y + 20.0f);
            if (i == m_blade) {
                dl->AddCircleFilled(p, 10.0f, IM_COL32(255, 255, 255, 235));
                dl->AddCircleFilled(p, 6.0f, th::kBladeColors[i]);
            } else {
                dl->AddCircle(p, 7.0f, IM_COL32(255, 255, 255, 150), 0, 2.0f);
            }
        }
    }
}

void Shell::DrawToast(Ctx& c) {
    if (c.snap->toastSerial != m_seenToast) {
        m_seenToast = c.snap->toastSerial;
        m_toastText = c.snap->toast;
        m_toastUntil = c.time + 4.0;
    }
    if (m_toastText.empty() || c.time > m_toastUntil) return;
    const ImVec2 ts = draw::Measure(m_f.bodyBold, th::kFontBody, m_toastText.c_str());
    const float w = ts.x + 48.0f, h = ts.y + 28.0f;
    const ImVec2 min((th::kWidth - w) * 0.5f, th::kSafeY + 4.0f);
    c.dl->AddRectFilled(min, ImVec2(min.x + w, min.y + h), IM_COL32(20, 30, 40, 240), h * 0.5f);
    c.dl->AddRect(min, ImVec2(min.x + w, min.y + h), th::kFocus, h * 0.5f, 2.0f, 0);
    c.dl->AddText(m_f.bodyBold, th::kFontBody, ImVec2(min.x + 24.0f, min.y + 14.0f), th::kText, m_toastText.c_str());
}

void Shell::OpenGitHub(const svc::StoreSnapshot& snap, int itemIndex) {
    if (itemIndex < 0 || static_cast<size_t>(itemIndex) >= snap.catalog.items.size()) return;
    const auto& item = snap.catalog.items[static_cast<size_t>(itemIndex)];
    const std::string repo = item.GitHubRepo();
    const std::string url = !repo.empty() ? "https://github.com/" + repo : item.pageUrl;
    if (!url.empty()) pkg::OpenUri(url);
}

// ------------------------------------------------------------------ overlays

void Shell::DetailsOverlay(Ctx& c, bool acceptInput) {
    const auto& snap = *c.snap;
    if (m_detailsItem < 0 || static_cast<size_t>(m_detailsItem) >= snap.catalog.items.size()) {
        m_detailsItem = -1;
        return;
    }
    const auto& item = snap.catalog.items[static_cast<size_t>(m_detailsItem)];
    const core::InstalledPackage* inst = snap.InstalledFor(static_cast<size_t>(m_detailsItem));

    // Buttons: primary (Install/Update/Installed), Launch, Uninstall, Close.
    struct Btn {
        const char* label;
        bool enabled;
    };
    const Btn buttons[] = {
        {PrimaryActionLabel(snap, m_detailsItem), snap.StateOf(static_cast<size_t>(m_detailsItem)) != core::InstallState::Installed &&
                                                      !snap.HasActiveJobFor(item.id)},
        {T(S::Launch), inst != nullptr},
        {T(S::Uninstall), inst != nullptr},
        {T(S::Close), true},
    };
    constexpr int kButtons = 4;

    if (acceptInput) {
        const auto& in = *c.in;
        if (in.Has(Action::Left)) m_detailsButton = (m_detailsButton + kButtons - 1) % kButtons;
        if (in.Has(Action::Right)) m_detailsButton = (m_detailsButton + 1) % kButtons;
        if (in.Has(Action::Secondary)) OpenGitHub(snap, m_detailsItem);
        if (in.Has(Action::Back)) {
            m_detailsItem = -1;
            return;
        }
        if (in.Has(Action::Accept) && buttons[m_detailsButton].enabled) {
            switch (m_detailsButton) {
                case 0: PrimaryAction(snap, m_detailsItem); break;
                case 1: m_store->Launch(inst->familyName); break;
                case 2:
                    m_confirmFullName = inst->fullName;
                    m_confirmButton = 1;
                    break;
                case 3: m_detailsItem = -1; return;
            }
        }
    }

    ImDrawList* dl = c.dl;
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(th::kWidth, th::kHeight), IM_COL32(0, 0, 0, 170));
    const Rect box{ImVec2(260, 150), ImVec2(1660, 900)};
    dl->AddRectFilled(box.min, box.max, th::kPanelHi, 20.0f);
    dl->AddRect(box.min, box.max, th::kStroke, 20.0f, 2.0f, 0);

    const Rect art{ImVec2(box.min.x + 40, box.min.y + 40), ImVec2(box.min.x + 480, box.min.y + 400)};
    ItemArt(c, m_detailsItem, art, 16.0f, ImDrawFlags_RoundAll, /*showcase=*/true);

    const float tx = art.max.x + 40.0f, tw = box.max.x - 40.0f - tx;
    float y = art.min.y;
    draw::Text(dl, m_f.displayBold, th::kFontHero, ImVec2(tx, y), th::kText, item.title.c_str(), tw);
    y += 54.0f;
    std::string meta = item.category;
    if (!item.version.empty()) meta += "  ·  v" + item.version;
    const std::string repo = item.GitHubRepo();
    if (!repo.empty()) meta += "  ·  " + repo;
    draw::Text(dl, m_f.mono, th::kFontBody, ImVec2(tx, y), th::kTextMuted, meta.c_str(), tw);
    y += 40.0f;
    if (!item.compatibility.empty()) {
        const std::string compat = std::string(T(S::Compatibility)) + ": " + item.compatibility;
        draw::Text(dl, m_f.body, th::kFontSmall, ImVec2(tx, y), th::kTextMuted, compat.c_str(), tw);
        y += 32.0f;
    }
    if (inst) {
        const std::string v = std::string(T(S::Installed)) + ": v" + inst->version.ToString();
        draw::Pill(dl, m_f.displayBold, th::kFontSmall, ImVec2(tx, y), WithAlpha(th::kSuccess, 200), th::kText, v.c_str());
        y += 44.0f;
    }
    y += 8.0f;
    y += draw::Paragraph(dl, m_f.body, th::kFontBody, ImVec2(tx, y), th::kText, item.description.c_str(), tw, 6) + 20.0f;

    std::string people;
    for (const auto& p : item.contributors) {
        if (!people.empty()) people += ", ";
        people += p.name;
    }
    if (!people.empty()) {
        const std::string line = std::string(T(S::Contributors)) + ": " + people;
        draw::Paragraph(dl, m_f.body, th::kFontSmall, ImVec2(tx, y), th::kTextMuted, line.c_str(), tw, 2);
    }

    // "Vault readout": key facts in a mono grid under the art.
    {
        struct Fact {
            const char* key;
            std::string value;
        };
        const Fact facts[] = {
            {T(S::Version), item.version.empty() ? "-" : item.version},
            {T(S::Released), item.releaseDate.empty() ? "-" : item.releaseDate},
            {T(S::FirstRelease), item.firstReleaseDate.empty() ? "-" : item.firstReleaseDate},
            {T(S::Source), item.GitHubRepo().empty() ? "-" : "github.com/" + item.GitHubRepo()},
        };
        float fy = art.max.y + 28.0f;
        for (const Fact& f : facts) {
            dl->AddText(m_f.displayBold, th::kFontSmall - 2, ImVec2(art.min.x, fy), th::kTextMuted, f.key);
            draw::Text(dl, m_f.mono, th::kFontSmall, ImVec2(art.min.x + 150.0f, fy - 1.0f), th::kText, f.value.c_str(),
                       art.W() - 150.0f);
            dl->AddLine(ImVec2(art.min.x, fy + 30.0f), ImVec2(art.max.x, fy + 30.0f), IM_COL32(255, 255, 255, 18), 1.0f);
            fy += 38.0f;
        }
    }
    if (!item.setupGuideUrl.empty()) {
        draw::Pill(dl, m_f.displayBold, th::kFontSmall, ImVec2(tx, box.max.y - 160.0f), IM_COL32(30, 70, 100, 255), th::kText,
                   "Setup guide available  ·  X opens GitHub");
    }

    // Button row.
    float bx = box.min.x + 40.0f;
    const float by = box.max.y - 100.0f;
    for (int i = 0; i < kButtons; ++i) {
        const ImVec2 ts = draw::Measure(m_f.displayBold, th::kFontBody, buttons[i].label);
        const Rect r{ImVec2(bx, by), ImVec2(bx + ts.x + 56.0f, by + 60.0f)};
        const ImU32 bg = !buttons[i].enabled ? IM_COL32(60, 70, 80, 200)
                         : i == 0            ? th::kAccent
                         : i == 2            ? WithAlpha(th::kDanger, 220)
                                             : IM_COL32(50, 80, 100, 255);
        dl->AddRectFilled(r.min, r.max, bg, 10.0f);
        dl->AddText(m_f.displayBold, th::kFontBody, ImVec2(r.min.x + 28.0f, r.min.y + 16.0f),
                    buttons[i].enabled ? th::kText : th::kTextMuted, buttons[i].label);
        if (i == m_detailsButton) draw::FocusRing(dl, r, 10.0f, c.time);
        bx = r.max.x + 24.0f;
    }

    c.hints = {{"A", T(S::HintSelect)}, {"B", T(S::HintBack)}, {"X", T(S::HintGitHub)}};
}

void Shell::ConfirmOverlay(Ctx& c, bool acceptInput) {
    input::Actions none;
    const auto& in = acceptInput ? *c.in : none;
    if (in.Has(Action::Left) || in.Has(Action::Right)) m_confirmButton ^= 1;
    if (in.Has(Action::Back)) {
        m_confirmFullName.clear();
        return;
    }
    if (in.Has(Action::Accept)) {
        if (m_confirmButton == 0) {
            m_store->Uninstall(m_confirmFullName);
            m_detailsItem = -1;
        }
        m_confirmFullName.clear();
        return;
    }

    ImDrawList* dl = c.dl;
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(th::kWidth, th::kHeight), IM_COL32(0, 0, 0, 150));
    const Rect box{ImVec2(660, 380), ImVec2(1260, 660)};
    dl->AddRectFilled(box.min, box.max, th::kPanelHi, 18.0f);
    dl->AddRect(box.min, box.max, th::kDanger, 18.0f, 2.0f, 0);
    dl->AddText(m_f.displayBold, th::kFontHeading, ImVec2(box.min.x + 40, box.min.y + 40), th::kText, T(S::ConfirmUninstall));
    draw::Text(dl, m_f.body, th::kFontSmall, ImVec2(box.min.x + 40, box.min.y + 90), th::kTextMuted,
               m_confirmFullName.c_str(), box.W() - 80);

    const char* labels[] = {T(S::Yes), T(S::No)};
    for (int i = 0; i < 2; ++i) {
        const Rect r{ImVec2(box.min.x + 40 + i * 200.0f, box.max.y - 100), ImVec2(box.min.x + 220 + i * 200.0f, box.max.y - 40)};
        dl->AddRectFilled(r.min, r.max, i == 0 ? WithAlpha(th::kDanger, 220) : IM_COL32(50, 80, 100, 255), 10.0f);
        const ImVec2 ts = draw::Measure(m_f.displayBold, th::kFontBody, labels[i]);
        dl->AddText(m_f.displayBold, th::kFontBody, ImVec2(r.Center().x - ts.x * 0.5f, r.Center().y - ts.y * 0.5f), th::kText, labels[i]);
        if (i == m_confirmButton) draw::FocusRing(dl, r, 10.0f, c.time);
    }
    c.hints = {{"A", T(S::HintSelect)}, {"B", T(S::HintBack)}};
}

}  // namespace xbv::ui
