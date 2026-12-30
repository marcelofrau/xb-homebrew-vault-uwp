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
    {
        const auto& p = th::kPal[m_blade];
        m_pal = blade::Palette{p[0], p[1], p[2], p[3], p[4]};
    }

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
    if (m_blade != m_lastBlade) {  // a view jumped to another blade (e.g. Install -> Downloads)
        m_detailsItem = -1;
        m_keyboard.Close();
        m_usbOpen = false;
        m_lastBlade = m_blade;
    }

    DrawHints(c);
    DrawToast(c);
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

    // Self-update badge next to the section title.
    {
        const auto st = c.snap->self.state;
        const char* badge = st == svc::SelfUpdate::State::Available        ? T(S::SelfAvailable)
                            : st == svc::SelfUpdate::State::ReadyToRestart ? T(S::SelfReady)
                            : st == svc::SelfUpdate::State::Installing     ? T(S::SelfInstalling)
                                                                           : nullptr;
        if (badge) {
            x += draw::Measure(m_f.display, 40.0f, T(kBladeNames[m_blade])).x + 28.0f;
            std::string text = badge;
            if (st == svc::SelfUpdate::State::Available) text += "  v" + c.snap->self.latest;
            draw::Pill(dl, m_f.displayBold, th::kFontSmall, ImVec2(x, y + 14.0f), IM_COL32(255, 255, 255, 0xD8), m_pal.dark,
                       text.c_str());
        }
    }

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
        float dx = th::kWidth - th::kSafeX - static_cast<float>(BladeCount) * 30.0f;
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
            if (focused) blade::Selection(dl, r, 12.0f);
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
