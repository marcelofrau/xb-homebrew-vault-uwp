#include "pch.h"
#include "Ui/BladeArt.h"
#include "Ui/Strings.h"

#include "imgui_internal.h"

#include <cmath>
#include <vector>

namespace xbv::ui::blade {

namespace {

struct Stop {
    float at;
    ImU32 col;
};

ImU32 Lerp(ImU32 a, ImU32 b, float t) {
    auto ch = [&](int sh) {
        const float x = static_cast<float>((a >> sh) & 0xFF), y = static_cast<float>((b >> sh) & 0xFF);
        return static_cast<ImU32>(x + (y - x) * t + 0.5f) << sh;
    };
    return ch(IM_COL32_R_SHIFT) | ch(IM_COL32_G_SHIFT) | ch(IM_COL32_B_SHIFT) | ch(IM_COL32_A_SHIFT);
}

ImU32 Hex(uint32_t rgb, int a = 255) { return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, a); }

double g_now = 0.0;
bool g_animatedBg = true;
double g_pressedAt[16] = {};  // indexed by PressSlot

int PressSlot(const char* g) {
    if (!g || !*g) return -1;
    if (!g[1]) {
        switch (g[0]) { case 'A': return 0; case 'B': return 1; case 'X': return 2; case 'Y': return 3; default: return -1; }
    }
    const std::string_view s(g);
    if (s == "LB") return 4;
    if (s == "RB") return 5;
    if (s == "LT") return 6;
    if (s == "RT") return 7;
    if (s == "Menu") return 8;
    if (s == "View") return 9;
    return -1;
}

float PressFlashSlot(int slot) {
    if (slot < 0 || g_pressedAt[slot] <= 0.0) return 0.0f;
    const float t = static_cast<float>((g_now - g_pressedAt[slot]) / 0.22);
    return t >= 1.0f ? 0.0f : 1.0f - t;
}

float PressFlash(char button) {
    const char s[2] = {button, 0};
    return PressFlashSlot(PressSlot(s));
}
float PressFlash(const char* chip) { return PressFlashSlot(PressSlot(chip)); }

}  // namespace

void NotePresses(const input::Actions& in, double now) {
    using input::Action;
    g_now = now;
    const std::pair<Action, int> map[] = {{Action::Accept, 0}, {Action::Back, 1}, {Action::Secondary, 2}, {Action::Search, 3},
                                          {Action::PrevBlade, 4}, {Action::NextBlade, 5}, {Action::PrevTab, 6},
                                          {Action::NextTab, 7}, {Action::Menu, 8}, {Action::View, 9}};
    for (const auto& [a, slot] : map)
        if (in.Has(a)) g_pressedAt[slot] = now;
}

// ---------------------------------------------------------------- public

namespace {

// Single smooth convex bow: 0 at top/bottom, peaking at kOverflow at mid-height.
float BladeBow(float t) { return kOverflow * std::sin(t * 3.14159265f); }

ImU32 ShadeMul(ImU32 c, float m) {
    auto ch = [&](int sh) {
        const float v = static_cast<float>((c >> sh) & 0xFF) * m;
        return static_cast<ImU32>((std::clamp)(v, 0.0f, 255.0f) + 0.5f) << sh;
    };
    return ch(IM_COL32_R_SHIFT) | ch(IM_COL32_G_SHIFT) | ch(IM_COL32_B_SHIFT) | (c & IM_COL32_A_MASK);
}

}  // namespace

void Draw(ImDrawList* dl, float slotX, float y0, float y1, bool mirrored, const Palette& pal, bool active,
          ImFont* font, float fontSize, const char* label) {
    // Modern simple curved ribbon: one graceful convex arc, each blade keeping its
    // own jewel-tone color with a vertical glass sheen, soft shadow and crisp rim.
    const float H = y1 - y0;
    constexpr int kRows = 64;
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    const float dir = mirrored ? -1.0f : 1.0f;

    // Leading curved edge (faces the open page) and trailing edge (tucked under outer neighbor).
    auto leadX = [&](float t) {
        return mirrored ? (slotX - BladeBow(t)) : (slotX + kRail + BladeBow(t));
    };
    auto trailVisX = [&](float t) {
        return mirrored ? (slotX + kRail - BladeBow(t)) : (slotX + BladeBow(t));
    };
    auto backFillX = [&](float t) {
        // Extend behind the outer neighbor (or screen edge) so no gaps appear while sliding.
        return mirrored ? (slotX + kRail + 44.0f) : (slotX - 44.0f);
    };

    // 1) Soft drop shadow cast forward onto the page / inner blade.
    {
        const float shW = active ? 26.0f : 18.0f;
        const ImU32 sh0 = IM_COL32(0, 0, 0, active ? 135 : 105);
        const ImU32 sh1 = IM_COL32(0, 0, 0, 0);
        dl->PrimReserve(kRows * 6, kRows * 4);
        for (int i = 0; i < kRows; ++i) {
            const float t0 = static_cast<float>(i) / kRows;
            const float t1 = static_cast<float>(i + 1) / kRows;
            const float ya = y0 + H * t0, yb = y0 + H * t1;
            const float a0 = leadX(t0), a1 = a0 + dir * shW;
            const float b0 = leadX(t1), b1 = b0 + dir * shW;
            const auto base = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
            dl->PrimWriteVtx(ImVec2(a0, ya), uv, sh0);
            dl->PrimWriteVtx(ImVec2(a1, ya), uv, sh1);
            dl->PrimWriteVtx(ImVec2(b1, yb), uv, sh1);
            dl->PrimWriteVtx(ImVec2(b0, yb), uv, sh0);
            dl->PrimWriteIdx(base); dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1)); dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2));
            dl->PrimWriteIdx(base); dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2)); dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 3));
        }
    }

    // 2) Curved colored body with subtle 3D vertical light + curved glass crest.
    const float sat = active ? 1.0f : 0.80f;
    const ImU32 cDark = ShadeMul(Lerp(pal.dark, pal.color, 0.35f), sat);
    const ImU32 cCore = ShadeMul(pal.color, sat);
    const ImU32 cMid = ShadeMul(Lerp(pal.color, pal.light, active ? 0.28f : 0.18f), sat);
    const ImU32 cCrest = ShadeMul(Lerp(pal.color, pal.light, active ? 0.48f : 0.30f), sat);
    const ImU32 cBevel = ShadeMul(Lerp(pal.color, pal.light, active ? 0.22f : 0.12f), sat);
    const Stop stops[] = {{0.00f, cDark}, {0.26f, cCore}, {0.62f, cMid}, {0.86f, cCrest}, {1.00f, cBevel}};
    constexpr int kBands = static_cast<int>(std::size(stops)) - 1;

    // Back-fill strip behind outer neighbor so nested curves never expose background.
    dl->PrimReserve(kRows * 6, kRows * 4);
    for (int i = 0; i < kRows; ++i) {
        const float t0 = static_cast<float>(i) / kRows, t1 = static_cast<float>(i + 1) / kRows;
        const float ya = y0 + H * t0, yb = y0 + H * t1;
        const float v0 = 0.84f + 0.18f * std::sin(t0 * 3.14159265f);
        const float v1 = 0.84f + 0.18f * std::sin(t1 * 3.14159265f);
        const ImU32 col0 = ShadeMul(cDark, v0), col1 = ShadeMul(cDark, v1);
        const auto base = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
        dl->PrimWriteVtx(ImVec2(backFillX(t0), ya), uv, col0);
        dl->PrimWriteVtx(ImVec2(trailVisX(t0), ya), uv, col0);
        dl->PrimWriteVtx(ImVec2(trailVisX(t1), yb), uv, col1);
        dl->PrimWriteVtx(ImVec2(backFillX(t1), yb), uv, col1);
        dl->PrimWriteIdx(base); dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1)); dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2));
        dl->PrimWriteIdx(base); dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2)); dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 3));
    }

    // Main visible curved ribbon across kRail.
    dl->PrimReserve(kRows * kBands * 6, kRows * kBands * 4);
    for (int i = 0; i < kRows; ++i) {
        const float t0 = static_cast<float>(i) / kRows, t1 = static_cast<float>(i + 1) / kRows;
        const float ya = y0 + H * t0, yb = y0 + H * t1;
        const float l0 = trailVisX(t0), r0 = leadX(t0);
        const float l1 = trailVisX(t1), r1 = leadX(t1);
        // Subtle vertical curvature lighting (brightest near upper-mid swell).
        const float v0 = 0.86f + 0.18f * std::sin(t0 * 3.14159265f);
        const float v1 = 0.86f + 0.18f * std::sin(t1 * 3.14159265f);
        for (int k = 0; k < kBands; ++k) {
            const float u0 = stops[k].at, u1 = stops[k + 1].at;
            const float xa0 = l0 + (r0 - l0) * u0, xa1 = l0 + (r0 - l0) * u1;
            const float xb0 = l1 + (r1 - l1) * u0, xb1 = l1 + (r1 - l1) * u1;
            const ImU32 ca0 = ShadeMul(stops[k].col, v0), ca1 = ShadeMul(stops[k + 1].col, v0);
            const ImU32 cb0 = ShadeMul(stops[k].col, v1), cb1 = ShadeMul(stops[k + 1].col, v1);
            const auto base = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
            dl->PrimWriteVtx(ImVec2(xa0, ya), uv, ca0);
            dl->PrimWriteVtx(ImVec2(xa1, ya), uv, ca1);
            dl->PrimWriteVtx(ImVec2(xb1, yb), uv, cb1);
            dl->PrimWriteVtx(ImVec2(xb0, yb), uv, cb0);
            dl->PrimWriteIdx(base); dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1)); dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2));
            dl->PrimWriteIdx(base); dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2)); dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 3));
        }
    }

    // 3) Crisp glass leading rim + subtle dark edge seam.
    std::vector<ImVec2> rimPts, edgePts;
    rimPts.reserve(kRows + 1);
    edgePts.reserve(kRows + 1);
    for (int i = 0; i <= kRows; ++i) {
        const float t = static_cast<float>(i) / kRows;
        const float y = y0 + H * t;
        const float x = leadX(t);
        rimPts.push_back(ImVec2(x - dir * 2.0f, y));
        edgePts.push_back(ImVec2(x, y));
    }
    dl->AddPolyline(rimPts.data(), static_cast<int>(rimPts.size()),
                    IM_COL32(255, 255, 255, active ? 170 : 75), active ? 2.2f : 1.5f, ImDrawFlags_None);
    // Gentle slow specular glint gliding along the active blade's curved rim.
    if (active && g_animatedBg) {
        const float cycle = std::fmod(static_cast<float>(g_now) * 0.14f, 1.0f);
        const float glintT = -0.15f + cycle * 1.30f;
        for (int i = 0; i < kRows; ++i) {
            const float tm = (static_cast<float>(i) + 0.5f) / kRows;
            const float dist = std::fabs(tm - glintT) / 0.14f;
            if (dist < 1.0f) {
                const float w = (1.0f - dist) * (1.0f - dist);
                const int al = static_cast<int>(105.0f * w);
                if (al > 2) dl->AddLine(rimPts[i], rimPts[i + 1], IM_COL32(255, 255, 255, al), 3.2f);
            }
        }
    }
    dl->AddPolyline(edgePts.data(), static_cast<int>(edgePts.size()),
                    IM_COL32(0, 0, 0, active ? 130 : 105), 1.5f, ImDrawFlags_None);

    // 4) Clean modern vertical ALL-CAPS label centered inside the curved ribbon.
    if (label && *label) {
        const std::string upper = ToUpperUtf8(label);
        const float len = draw::Measure(font, fontSize, upper.c_str()).x;
        const float top = y0 + H * 0.20f;
        const float midY = top + len * 0.5f;
        const float midT = (std::clamp)((midY - y0) / H, 0.0f, 1.0f);
        const float midX = 0.5f * (trailVisX(midT) + leadX(midT));
        const ImVec2 c(midX, midY);
        draw::RotatedText(dl, font, fontSize, ImVec2(c.x + 1.0f, c.y + 2.0f), IM_COL32(0, 0, 0, active ? 140 : 110),
                          upper.c_str(), 1.5707963f);
        draw::RotatedText(dl, font, fontSize, c, IM_COL32(255, 255, 255, active ? 250 : 210), upper.c_str(), 1.5707963f);
    }
}

namespace {

// GPU-interpolated smooth radial glow (single triangle fan, zero concentric banding).
void RadialGlow(ImDrawList* dl, ImVec2 center, float radius, ImU32 color, int centerAlpha) {
    constexpr int kSegs = 64;
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    const ImU32 cIn = (color & ~IM_COL32_A_MASK) | (static_cast<ImU32>(centerAlpha) << IM_COL32_A_SHIFT);
    const ImU32 cOut = color & ~IM_COL32_A_MASK;
    dl->PrimReserve(kSegs * 3, kSegs + 2);
    const auto base = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
    dl->PrimWriteVtx(center, uv, cIn);
    for (int i = 0; i <= kSegs; ++i) {
        const float a = static_cast<float>(i) * (6.2831853f / kSegs);
        dl->PrimWriteVtx(ImVec2(center.x + std::cos(a) * radius, center.y + std::sin(a) * radius), uv, cOut);
    }
    for (int i = 0; i < kSegs; ++i) {
        dl->PrimWriteIdx(base);
        dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1 + i));
        dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2 + i));
    }
}

// Soft translucent sine-wave silk ribbon with GPU-interpolated top/bottom feathering.
void FlowingRibbon(ImDrawList* dl, const draw::Rect& r, float yFrac, float amp1, float amp2, float freq, float speed,
                   float halfWidth, ImU32 color, int peakAlpha, float t) {
    constexpr int kSegs = 48;
    const float x0 = r.min.x - 16.0f;
    const float spanW = r.W() + 32.0f;
    const float baseY = r.min.y + r.H() * yFrac;
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    const ImU32 cMid = (color & ~IM_COL32_A_MASK) | (static_cast<ImU32>(peakAlpha) << IM_COL32_A_SHIFT);
    const ImU32 cEdge = color & ~IM_COL32_A_MASK;

    ImVec2 spine[kSegs + 1];
    float hw[kSegs + 1];
    for (int i = 0; i <= kSegs; ++i) {
        const float u = static_cast<float>(i) / kSegs;
        const float x = x0 + spanW * u;
        const float y = baseY + std::sin(u * freq + t * speed) * amp1 +
                        std::cos(u * freq * 1.73f - t * speed * 0.68f + 1.1f) * amp2;
        spine[i] = ImVec2(x, y);
        hw[i] = halfWidth * (0.76f + 0.28f * std::sin(u * 3.14159265f + t * speed * 0.45f));
    }

    // Two smoothly feathered triangle strips: upper edge->spine and spine->lower edge.
    dl->PrimReserve(kSegs * 12, (kSegs + 1) * 3);
    const auto base = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
    for (int i = 0; i <= kSegs; ++i) {
        dl->PrimWriteVtx(ImVec2(spine[i].x, spine[i].y - hw[i]), uv, cEdge);
        dl->PrimWriteVtx(spine[i], uv, cMid);
        dl->PrimWriteVtx(ImVec2(spine[i].x, spine[i].y + hw[i]), uv, cEdge);
    }
    for (int i = 0; i < kSegs; ++i) {
        const auto a = static_cast<ImDrawIdx>(base + i * 3);
        const auto b = static_cast<ImDrawIdx>(base + (i + 1) * 3);
        // Upper band: a0-a1-b1, a0-b1-b0
        dl->PrimWriteIdx(a); dl->PrimWriteIdx(static_cast<ImDrawIdx>(a + 1)); dl->PrimWriteIdx(static_cast<ImDrawIdx>(b + 1));
        dl->PrimWriteIdx(a); dl->PrimWriteIdx(static_cast<ImDrawIdx>(b + 1)); dl->PrimWriteIdx(b);
        // Lower band: a1-a2-b2, a1-b2-b1
        dl->PrimWriteIdx(static_cast<ImDrawIdx>(a + 1)); dl->PrimWriteIdx(static_cast<ImDrawIdx>(a + 2)); dl->PrimWriteIdx(static_cast<ImDrawIdx>(b + 2));
        dl->PrimWriteIdx(static_cast<ImDrawIdx>(a + 1)); dl->PrimWriteIdx(static_cast<ImDrawIdx>(b + 2)); dl->PrimWriteIdx(static_cast<ImDrawIdx>(b + 1));
    }

    // Whisper-delicate specular hairline along the ribbon spine.
    const int crestA = (std::min)(255, peakAlpha + 10);
    const ImU32 cCrest = (color & ~IM_COL32_A_MASK) | (static_cast<ImU32>(crestA) << IM_COL32_A_SHIFT);
    dl->AddPolyline(spine, kSegs + 1, cCrest, 1.2f, ImDrawFlags_None);
}

}  // namespace

void Page(ImDrawList* dl, const draw::Rect& r, const Palette& p, double time, bool animated) {
    // Modern deep rich blade-tinted page with calm ambient motion (or static mode
    // when disabled in Settings).
    g_animatedBg = animated;
    const float t = static_cast<float>(time);
    const float w = r.W();
    const float h = r.H();

    const ImU32 top = Lerp(p.mid, p.color, 0.22f) | IM_COL32_A_MASK;
    const ImU32 bottom = p.dark | IM_COL32_A_MASK;
    dl->AddRectFilledMultiColor(r.min, r.max, top, top, bottom, bottom);

    dl->PushClipRect(r.min, r.max, true);

    if (!animated) {
        RadialGlow(dl, ImVec2(r.min.x + w * 0.50f, r.min.y + h * 0.16f), w * 0.64f, p.color, 68);
        dl->PopClipRect();
        dl->AddRectFilledMultiColor(r.min, ImVec2(r.min.x + 24.0f, r.max.y), IM_COL32(0, 0, 0, 75), IM_COL32(0, 0, 0, 0),
                                    IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 75));
        dl->AddRectFilledMultiColor(ImVec2(r.max.x - 24.0f, r.min.y), r.max, IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 75),
                                    IM_COL32(0, 0, 0, 75), IM_COL32(0, 0, 0, 0));
        return;
    }

    // 1) Dual slowly drifting ambient light pools (smooth GPU-interpolated fans).
    const float glow1X = r.min.x + w * (0.48f + 0.14f * std::sin(t * 0.23f));
    const float glow1Y = r.min.y + h * (0.16f + 0.08f * std::cos(t * 0.19f));
    const int glow1A = static_cast<int>(60.0f + 12.0f * std::sin(t * 0.41f));
    RadialGlow(dl, ImVec2(glow1X, glow1Y), w * 0.64f, p.color, glow1A);

    const float glow2X = r.min.x + w * (0.76f + 0.14f * std::cos(t * 0.17f + 1.4f));
    const float glow2Y = r.min.y + h * (0.82f + 0.10f * std::sin(t * 0.21f + 0.8f));
    const int glow2A = static_cast<int>(26.0f + 8.0f * std::sin(t * 0.37f + 2.1f));
    RadialGlow(dl, ImVec2(glow2X, glow2Y), w * 0.46f, p.light, glow2A);

    // 2) Two translucent flowing silk ribbons (calm console-dashboard wave motion).
    FlowingRibbon(dl, r, 0.36f, 36.0f, 16.0f, 3.8f, 0.24f, 92.0f, p.light, 17, t);
    FlowingRibbon(dl, r, 0.72f, 42.0f, 18.0f, 3.1f, -0.18f, 112.0f, p.color, 22, t);

    // 3) Faint slow-rotating concentric orbital arcs on the far right (Xbox sphere motif).
    {
        const ImVec2 orbitC(r.min.x + w * 0.88f, r.min.y + h * 0.54f);
        const float radii[3] = {290.0f, 430.0f, 570.0f};
        const float speeds[3] = {0.055f, -0.040f, 0.028f};
        const int alphas[3] = {18, 14, 10};
        for (int ring = 0; ring < 3; ++ring) {
            const float baseA = t * speeds[ring] + static_cast<float>(ring) * 1.35f;
            const ImU32 arcCol = (p.light & ~IM_COL32_A_MASK) | (static_cast<ImU32>(alphas[ring]) << IM_COL32_A_SHIFT);
            for (int seg = 0; seg < 2; ++seg) {
                const float a0 = baseA + static_cast<float>(seg) * 3.14159265f;
                dl->PathArcTo(orbitC, radii[ring], a0, a0 + 1.85f, 36);
                dl->PathStroke(arcCol, 1.2f, ImDrawFlags_None);
            }
        }
    }

    // 4) Whisper-soft rising ambient bokeh motes (deterministic, zero allocation).
    {
        constexpr int kMotes = 18;
        const ImU32 moteTint = Lerp(p.light, IM_COL32(255, 255, 255, 255), 0.35f);
        for (int i = 0; i < kMotes; ++i) {
            const float fi = static_cast<float>(i);
            const float seedX = std::fmod(fi * 0.61803399f + 0.09f, 1.0f);
            const float seedY = std::fmod(fi * 0.38196601f + 0.17f, 1.0f);
            const float speed = 0.014f + 0.014f * std::fmod(fi * 0.293f, 1.0f);
            float yFrac = std::fmod(seedY - t * speed, 1.0f);
            if (yFrac < 0.0f) yFrac += 1.0f;

            const float sway = std::sin(t * (0.35f + 0.08f * (i % 4)) + fi * 1.7f) * 24.0f;
            const float mx = r.min.x + w * (0.04f + 0.92f * seedX) + sway;
            const float my = r.min.y + h * yFrac;

            // Fade cleanly near top and bottom borders + gentle twinkle.
            const float edge = std::sin(yFrac * 3.14159265f);
            const float twinkle = 0.65f + 0.35f * std::sin(t * (0.9f + 0.25f * (i % 5)) + fi * 2.3f);
            const float alphaF = edge * twinkle;
            const float rad = 1.8f + 1.8f * std::fmod(fi * 0.47f, 1.0f);

            const int haloA = static_cast<int>(12.0f * alphaF);
            const int coreA = static_cast<int>(30.0f * alphaF);
            if (haloA > 1) {
                dl->AddCircleFilled(ImVec2(mx, my), rad * 3.0f,
                                    (moteTint & ~IM_COL32_A_MASK) | (static_cast<ImU32>(haloA) << IM_COL32_A_SHIFT), 14);
            }
            if (coreA > 1) {
                dl->AddCircleFilled(ImVec2(mx, my), rad,
                                    (moteTint & ~IM_COL32_A_MASK) | (static_cast<ImU32>(coreA) << IM_COL32_A_SHIFT), 12);
            }
        }
    }

    dl->PopClipRect();

    // Subtle edge depth where the curved blades frame the page.
    dl->AddRectFilledMultiColor(r.min, ImVec2(r.min.x + 24.0f, r.max.y), IM_COL32(0, 0, 0, 75), IM_COL32(0, 0, 0, 0),
                                IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 75));
    dl->AddRectFilledMultiColor(ImVec2(r.max.x - 24.0f, r.min.y), r.max, IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 75),
                                IM_COL32(0, 0, 0, 75), IM_COL32(0, 0, 0, 0));
}

void TopBar(ImDrawList* dl, const draw::Rect& r, const Palette& p) {
    // Dark Xbox forest-green header matching the app's brand/tile/splash art:
    // deep emerald horizontal + vertical depth, faint curved vortex arcs,
    // soft lime glow behind the brand orb, and a crisp dark bottom edge.
    (void)p;
    const float w = r.W();
    const float x0 = r.min.x;
    const float x1 = x0 + w * 0.16f;
    const float x2 = x0 + w * 0.56f;
    const float x3 = r.max.x;
    const ImU32 t0 = Hex(0x132815), b0 = Hex(0x0D1E0F);
    const ImU32 t1 = Hex(0x214422), b1 = Hex(0x152F17);
    const ImU32 t2 = Hex(0x173118), b2 = Hex(0x0F2211);
    const ImU32 t3 = Hex(0x102212), b3 = Hex(0x0A170C);
    dl->AddRectFilledMultiColor(ImVec2(x0, r.min.y), ImVec2(x1, r.max.y), t0, t1, b1, b0);
    dl->AddRectFilledMultiColor(ImVec2(x1, r.min.y), ImVec2(x2, r.max.y), t1, t2, b2, b1);
    dl->AddRectFilledMultiColor(ImVec2(x2, r.min.y), ImVec2(x3, r.max.y), t2, t3, b3, b2);

    // Smooth emerald glow behind the brand orb + faint vortex arcs (clipped to bar).
    dl->PushClipRect(r.min, r.max, true);
    RadialGlow(dl, ImVec2(x0 + 126.0f, r.min.y + r.H() * 0.52f), 175.0f, IM_COL32(0x74, 0xDF, 0x32, 255), 58);
    const ImVec2 vortexC(x0 + 220.0f, r.max.y + 180.0f);
    for (int i = 0; i < 7; ++i) {
        const float rad = 220.0f + i * 160.0f;
        const int al = 24 - i * 2;
        if (al > 0) dl->AddCircle(vortexC, rad, IM_COL32(0x94, 0xDC, 0x76, al), 96, 1.0f);
    }
    dl->PopClipRect();

    // Subtle lime hairline above a solid dark grounding seam so the top fade meets cleanly.
    dl->AddLine(ImVec2(r.min.x, r.max.y - 2.5f), ImVec2(r.max.x, r.max.y - 2.5f), IM_COL32(0x94, 0xDE, 0x38, 85), 1.0f);
    dl->AddRectFilled(ImVec2(r.min.x, r.max.y - 2.0f), r.max, Hex(0x060C07));
}

void BottomBar(ImDrawList* dl, const draw::Rect& r, const Palette& p) {
    // Flat dark status bar with a solid dark top edge so the bottom shadow fade
    // tucks cleanly into the bar with no colored gap.
    (void)p;
    dl->AddRectFilled(r.min, r.max, Hex(0x0D1117, 252));
    dl->AddRectFilled(r.min, ImVec2(r.max.x, r.min.y + 2.0f), Hex(0x05070A));
    dl->AddLine(ImVec2(r.min.x, r.min.y + 2.5f), ImVec2(r.max.x, r.min.y + 2.5f), IM_COL32(255, 255, 255, 16), 1.0f);
}

void Selection(ImDrawList* dl, const draw::Rect& r, float rounding) {
    // Flat focus: light fill + crisp white outline (no gloss, no glow).
    dl->AddRectFilled(r.min, r.max, IM_COL32(255, 255, 255, 0x30), rounding);
    dl->AddRect(r.min, r.max, IM_COL32(255, 255, 255, 0xE6), rounding, 3.0f);
}

float FaceButton(ImDrawList* dl, ImFont* font, ImVec2 pos, float size, char button, float alpha) {
    // Flat disc in the button's color, a faint top highlight and a thin darker rim.
    ImU32 base = Hex(0x5CB82E), letter = IM_COL32(255, 255, 255, 255);  // A
    if (button == 'B') base = Hex(0xE04A3A);
    if (button == 'X') base = Hex(0x3B7FDB);
    if (button == 'Y') { base = Hex(0xE9B92A); letter = Hex(0x2A2108); }
    const int a = static_cast<int>(255 * alpha);
    auto withA = [&](ImU32 c, int al) { return (c & ~IM_COL32_A_MASK) | (static_cast<ImU32>(al) << IM_COL32_A_SHIFT); };
    const float flash = PressFlash(button);
    const float r = size * 0.5f * (1.0f + 0.14f * flash);
    const ImVec2 c(pos.x + size * 0.5f, pos.y + size * 0.5f);
    if (flash > 0.0f) dl->AddCircleFilled(c, r + 6.0f * flash, withA(base, static_cast<int>(90 * flash * alpha)), 40);
    dl->AddCircleFilled(c, r, withA(base, a), 40);
    dl->PathArcTo(c, r - 1.0f, 3.1415926f * 1.08f, 3.1415926f * 1.92f, 24);  // top highlight arc
    dl->PathStroke(IM_COL32(255, 255, 255, static_cast<int>(70 * alpha)), 2.0f, ImDrawFlags_None);
    dl->AddCircle(c, r, IM_COL32(0, 0, 0, static_cast<int>(60 * alpha)), 40, 1.0f);
    const char txt[2] = {button, 0};
    draw::CenteredText(dl, font, size * 0.56f, c, withA(letter, a), txt);  // ink-centred (Barlow SemiBold)
    return size;
}

float Chip(ImDrawList* dl, ImFont* font, float fontSize, ImVec2 pos, const char* text, ImU32 textCol) {
    // Flat key-cap: tinted fill in the text color, no shadow.
    const ImVec2 ts = draw::Measure(font, fontSize, text);
    const float flash = PressFlash(text);
    const ImVec2 max(pos.x + ts.x + fontSize, pos.y + ts.y + fontSize * 0.3f);
    const ImU32 fill = (textCol & ~IM_COL32_A_MASK) | (static_cast<ImU32>(0x26 + 0x50 * flash) << IM_COL32_A_SHIFT);
    dl->AddRectFilled(pos, max, fill, 6.0f);
    dl->AddRect(pos, max, (textCol & ~IM_COL32_A_MASK) | (0x55u << IM_COL32_A_SHIFT), 6.0f, 1.0f);
    draw::CenteredText(dl, font, fontSize, ImVec2((pos.x + max.x) * 0.5f, (pos.y + max.y) * 0.5f), textCol, text);
    return max.x - pos.x;
}

namespace {
constexpr float kGlyphSize = 40.0f;
constexpr float kChipFont = 22.0f;
bool IsFace(const char* g) { return g && g[0] && !g[1] && strchr("ABXY", g[0]); }
float GlyphWidth(ImFont* f, const char* g) {
    return IsFace(g) ? kGlyphSize : draw::Measure(f, kChipFont, g).x + kChipFont;
}
}  // namespace

float ActionButtonWidth(ImFont* glyphFont, ImFont* labelFont, float labelSize, const char* glyph, const char* label,
                        bool primary) {
    const float pad = primary ? 16.0f : 6.0f;
    return pad + GlyphWidth(glyphFont, glyph) + 12.0f + draw::Measure(labelFont, labelSize, label).x + pad * 1.4f;
}

float ActionButton(ImDrawList* dl, ImFont* glyphFont, ImFont* labelFont, float labelSize, ImVec2 pos, const char* glyph,
                   const char* label, ImU32 ink, bool primary, bool enabled) {
    // All action buttons share the exact same vertical height (54 px) so primary
    // and secondary buttons always sit on a pixel-perfect baseline when placed at the same y.
    const float w = ActionButtonWidth(glyphFont, labelFont, labelSize, glyph, label, primary);
    const float h = kGlyphSize + 14.0f;
    if (primary) {  // sleek glass pill behind the page's main action
        dl->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + h),
                          enabled ? IM_COL32(255, 255, 255, 0x26) : IM_COL32(255, 255, 255, 0x10), h * 0.5f);
        dl->AddRect(pos, ImVec2(pos.x + w, pos.y + h),
                    enabled ? IM_COL32(255, 255, 255, 0x85) : IM_COL32(255, 255, 255, 0x30), h * 0.5f, 1.5f);
    }
    const float pad = primary ? 16.0f : 6.0f;
    const ImVec2 g(pos.x + pad, pos.y + (h - kGlyphSize) * 0.5f);
    const float alpha = enabled ? 1.0f : 0.4f;
    float gw;
    if (IsFace(glyph)) {
        gw = FaceButton(dl, glyphFont, g, kGlyphSize, glyph[0], alpha);
    } else {
        const ImVec2 cts = draw::Measure(glyphFont, kChipFont, glyph);
        const float ch = cts.y + kChipFont * 0.3f;
        gw = Chip(dl, glyphFont, kChipFont, ImVec2(g.x, pos.y + (h - ch) * 0.5f), glyph,
                  enabled ? ink : (ink & ~IM_COL32_A_MASK) | (0x70u << IM_COL32_A_SHIFT));
    }
    const ImU32 col = enabled ? ink : (ink & ~IM_COL32_A_MASK) | (0x70u << IM_COL32_A_SHIFT);
    const ImVec2 ts = draw::Measure(labelFont, labelSize, label);
    dl->AddText(labelFont, labelSize, ImVec2(g.x + gw + 12.0f, pos.y + (h - ts.y) * 0.5f), col, label);
    return w;
}

}  // namespace xbv::ui::blade
