#include "pch.h"
#include "Ui/BladeArt.h"

#include "imgui_internal.h"

#include <cmath>
#include <vector>

namespace xbv::ui::blade {

namespace {

// ---------------------------------------------------------------- tiny SVG path sampler

struct Pt {
    float x, y;
};

class Path {
public:
    explicit Path(Pt start) { m_pts.push_back(start); }
    Path& C(Pt c1, Pt c2, Pt p) {
        const ImVec2 a(Last().x, Last().y);
        for (int i = 1; i <= kSteps; ++i) {
            const ImVec2 v = ImBezierCubicCalc(a, ImVec2(c1.x, c1.y), ImVec2(c2.x, c2.y), ImVec2(p.x, p.y), i / float(kSteps));
            m_pts.push_back({v.x, v.y});
        }
        return *this;
    }
    Path& Q(Pt c, Pt p) {
        const ImVec2 a(Last().x, Last().y);
        for (int i = 1; i <= kSteps; ++i) {
            const ImVec2 v = ImBezierQuadraticCalc(a, ImVec2(c.x, c.y), ImVec2(p.x, p.y), i / float(kSteps));
            m_pts.push_back({v.x, v.y});
        }
        return *this;
    }
    Path& L(Pt p) {
        m_pts.push_back(p);
        return *this;
    }
    Path& H(float x) {
        m_pts.push_back({x, Last().y});
        return *this;
    }
    const std::vector<Pt>& Points() const { return m_pts; }

    // x as a function of y (the paths used here run top to bottom). On a
    // horizontal run the last point wins, which picks the inner corner of the slot.
    float XAt(float y) const {
        const Pt* prev = &m_pts.front();
        if (y <= prev->y) return prev->x;
        for (size_t i = 1; i < m_pts.size(); ++i) {
            const Pt& p = m_pts[i];
            if (p.y >= y && p.y > prev->y) {
                const float t = (y - prev->y) / (p.y - prev->y);
                return prev->x + (p.x - prev->x) * t;
            }
            if (p.y > prev->y || p.y == y) prev = &p;
            else if (p.y == prev->y) prev = &p;
        }
        return m_pts.back().x;
    }

private:
    static constexpr int kSteps = 18;
    const Pt& Last() const { return m_pts.back(); }
    std::vector<Pt> m_pts;
};

// Paths verbatim from the reference SVG (viewBox 0 0 100 720).
const Path& BodyEdge() {  // path 1: "M0 0 H73 C84 56 97 106 92 182 L80 419 C78 463 97 506 96 544 C95 594 78 655 81 720 H0 Z"
    static const Path p = [] {
        Path q({73, 0});
        q.C({84, 56}, {97, 106}, {92, 182}).L({80, 419}).C({78, 463}, {97, 506}, {96, 544}).C({95, 594}, {78, 655}, {81, 720});
        return q;
    }();
    return p;
}
const Path& SlotEdge() {  // path 2 inner boundary: "M60 0 C64 32 75 66 73 84 Q74 95 58 95 H41 Q27 95 27 110 L29 434 C30 484 74 505 74 546 C73 606 58 662 59 720"
    static const Path p = [] {
        Path q({60, 0});
        q.C({64, 32}, {75, 66}, {73, 84}).Q({74, 95}, {58, 95}).H(41).Q({27, 95}, {27, 110}).L({29, 434});
        q.C({30, 484}, {74, 505}, {74, 546}).C({73, 606}, {58, 662}, {59, 720});
        return q;
    }();
    return p;
}
const Path& Highlight() {  // path 3: "M55 0 C59 33 70 67 68 83 Q69 90 56 90 H39 Q22 90 22 110 L24 432 C26 483 68 507 69 546 C68 605 53 663 54 720"
    static const Path p = [] {
        Path q({55, 0});
        q.C({59, 33}, {70, 67}, {68, 83}).Q({69, 90}, {56, 90}).H(39).Q({22, 90}, {22, 110}).L({24, 432});
        q.C({26, 483}, {68, 507}, {69, 546}).C({68, 605}, {53, 663}, {54, 720});
        return q;
    }();
    return p;
}
const Path& GlossLeft() {  // path 4, left side: "M30 442 C30 494 71 510 73 548 C72 607 57 667 58 720"
    static const Path p = [] {
        Path q({30, 442});
        q.C({30, 494}, {71, 510}, {73, 548}).C({72, 607}, {57, 667}, {58, 720});
        return q;
    }();
    return p;
}
const Path& GlossRight() {  // path 4, right side reversed: "... L78 720 C75 647 95 580 92 546 C89 499 55 489 30 442"
    static const Path p = [] {
        Path q({30, 442});
        q.C({55, 489}, {89, 499}, {92, 546}).C({95, 580}, {75, 647}, {78, 720});
        return q;
    }();
    return p;
}

// ---------------------------------------------------------------- gradients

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

ImU32 Eval(const std::vector<Stop>& s, float t) {
    if (t <= s.front().at) return s.front().col;
    for (size_t i = 1; i < s.size(); ++i)
        if (t <= s[i].at) return Lerp(s[i - 1].col, s[i].col, (t - s[i - 1].at) / (s[i].at - s[i - 1].at));
    return s.back().col;
}

ImU32 Hex(uint32_t rgb, int a = 255) { return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, a); }

// metal: #747a7c 0, #dce0e1 .2, #fafbfc .55, #d1d3d6 .78, #70767a 1
const std::vector<Stop> kMetal = {{0.0f, Hex(0x747a7c)}, {0.2f, Hex(0xdce0e1)}, {0.55f, Hex(0xfafbfc)},
                                  {0.78f, Hex(0xd1d3d6)}, {1.0f, Hex(0x70767a)}};
// inactive tint: #8a9195 0, #d1d5d7 .5, #9fa5aa 1
const std::vector<Stop> kSilverTint = {{0.0f, Hex(0x8a9195)}, {0.5f, Hex(0xd1d5d7)}, {1.0f, Hex(0x9fa5aa)}};

// ---------------------------------------------------------------- tessellation

struct Xf {
    float slotX, y0, sx, sy;
    bool mirrored;
    ImVec2 operator()(float x, float y) const {
        return ImVec2(mirrored ? slotX + kRail - x * sx : slotX + x * sx, y0 + y * sy);
    }
};

// Fills the region between left(y) and right(y) (svg units) for y in [ya, yb],
// with a horizontal gradient defined over the object's bounding box [bx0, bx1].
template <typename FL, typename FR>
void FillBetween(ImDrawList* dl, const Xf& xf, FL left, FR right, float ya, float yb, const std::vector<Stop>& grad,
                 float bx0, float bx1, int rows) {
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    const int bands = static_cast<int>(grad.size()) - 1;
    dl->PrimReserve(rows * bands * 6, rows * bands * 4);
    for (int i = 0; i < rows; ++i) {
        const float y0 = ya + (yb - ya) * i / rows, y1 = ya + (yb - ya) * (i + 1) / rows;
        const float l0 = left(y0), r0 = right(y0), l1 = left(y1), r1 = right(y1);
        for (int k = 0; k < bands; ++k) {
            const float s0 = bx0 + (bx1 - bx0) * grad[k].at, s1 = bx0 + (bx1 - bx0) * grad[k + 1].at;
            float a0 = (std::max)(l0, s0), a1 = (std::min)(r0, s1);
            float b0 = (std::max)(l1, s0), b1 = (std::min)(r1, s1);
            if (a1 < a0) a1 = a0 = (std::clamp)(a0, l0, r0);
            if (b1 < b0) b1 = b0 = (std::clamp)(b0, l1, r1);
            auto col = [&](float x) { return Eval(grad, (x - bx0) / (bx1 - bx0)); };
            const auto base = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
            dl->PrimWriteVtx(xf(a0, y0), uv, col(a0));
            dl->PrimWriteVtx(xf(a1, y0), uv, col(a1));
            dl->PrimWriteVtx(xf(b1, y1), uv, col(b1));
            dl->PrimWriteVtx(xf(b0, y1), uv, col(b0));
            dl->PrimWriteIdx(base); dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1)); dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2));
            dl->PrimWriteIdx(base); dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2)); dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 3));
        }
    }
}

void Stroke(ImDrawList* dl, const Xf& xf, const Path& p, ImU32 col, float thickness) {
    std::vector<ImVec2> pts;
    pts.reserve(p.Points().size());
    for (const Pt& q : p.Points()) pts.push_back(xf(q.x, q.y));
    dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), col, thickness, ImDrawFlags_None);
}

void Text(ImDrawList* dl, ImFont* f, float size, ImVec2 pos, ImU32 col, const char* t) { dl->AddText(f, size, pos, col, t); }

// Approximate CSS radial-gradient with concentric fills drifting toward `hl`.
void RadialCircle(ImDrawList* dl, ImVec2 c, float r, ImU32 inner, ImU32 outer, ImVec2 hlOffset) {
    constexpr int kSteps = 12;
    for (int i = 0; i < kSteps; ++i) {
        const float t = static_cast<float>(i) / (kSteps - 1);  // 0 outer -> 1 inner
        const float rr = r * (1.0f - 0.82f * t);
        const ImVec2 cc(c.x + hlOffset.x * t, c.y + hlOffset.y * t);
        dl->AddCircleFilled(cc, rr, Lerp(outer, inner, t), 32);
    }
}

double g_now = 0.0;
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

void Draw(ImDrawList* dl, float slotX, float y0, float y1, bool mirrored, const Palette* tint, ImFont* font,
          float fontSize, const char* label) {
    const float H = y1 - y0;
    const Xf xf{slotX, y0, (kRail + kOverflow) / 100.0f, H / 720.0f, mirrored};
    const int rows = 72;
    auto zero = [](float) { return 0.0f; };
    auto body = [](float y) { return BodyEdge().XAt(y); };
    auto slot = [](float y) { return SlotEdge().XAt(y); };

    // drop-shadow(5px 0 4px #00000075): a soft band just outside the body edge.
    {
        const Xf sh{xf.slotX + (mirrored ? -5.0f : 5.0f), y0, xf.sx, xf.sy, mirrored};
        const std::vector<Stop> fade = {{0.0f, IM_COL32(0, 0, 0, 0x75)}, {1.0f, IM_COL32(0, 0, 0, 0)}};
        FillBetween(dl, sh, [&](float y) { return body(y) - 4.0f; }, [&](float y) { return body(y) + 8.0f; }, 0.0f, 720.0f,
                    fade, 0.0f, 1.0f, 36);
        FillBetween(dl, sh, zero, [&](float y) { return body(y) - 4.0f; }, 0.0f, 720.0f,
                    {{0.0f, IM_COL32(0, 0, 0, 0x50)}, {1.0f, IM_COL32(0, 0, 0, 0x50)}}, 0.0f, 100.0f, 36);
    }

    // 1. metal body (bbox x 0..97)
    FillBetween(dl, xf, zero, body, 0.0f, 720.0f, kMetal, 0.0f, 97.0f, rows);
    Stroke(dl, xf, BodyEdge(), Hex(0x464e52), 2.0f);

    // 2. tint band around the label slot (bbox x 27..97)
    std::vector<Stop> tintGrad = kSilverTint;
    ImU32 tintStroke = Hex(0x777e85);
    if (tint) {
        tintGrad = {{0.0f, tint->dark}, {0.5f, tint->mid}, {1.0f, tint->color}};
        tintStroke = tint->dark;
    }
    FillBetween(dl, xf, slot, body, 0.0f, 720.0f, tintGrad, 27.0f, 97.0f, rows);
    Stroke(dl, xf, SlotEdge(), tintStroke, 2.0f);

    // 3. highlight line, 4. gloss on the lower swell
    Stroke(dl, xf, Highlight(), IM_COL32(255, 255, 255, 0xB5), 2.0f);
    FillBetween(dl, xf, [](float y) { return GlossLeft().XAt(y); }, [](float y) { return GlossRight().XAt(y); }, 442.0f,
                720.0f, {{0.0f, IM_COL32(255, 255, 255, 0x75)}, {1.0f, IM_COL32(255, 255, 255, 0x75)}}, 0.0f, 100.0f, 36);

    // Label: writing-mode vertical-rl, left 41% / top 18% (mirrored: left 30% / top 22%),
    // letter-spacing .035em, text-shadow 0 1px 1px #ffffffa0, color #343737 (active: ink).
    if (label && *label) {
        const ImU32 col = tint ? tint->ink : Hex(0x343737);
        const float lineH = fontSize * 1.25f;
        const float left = slotX + kRail * (mirrored ? 0.30f : 0.41f);
        const float top = y0 + H * (mirrored ? 0.22f : 0.18f);
        const float len = draw::Measure(font, fontSize, label).x * 1.035f;
        const ImVec2 c(left + lineH * 0.5f, top + len * 0.5f);
        draw::RotatedText(dl, font, fontSize, ImVec2(c.x, c.y + 1.0f), IM_COL32(255, 255, 255, 0xA0), label, 1.5707963f);
        draw::RotatedText(dl, font, fontSize, c, col, label, 1.5707963f);
    }
}

void Page(ImDrawList* dl, const draw::Rect& r, const Palette& p) {
    // Modern flat page (only the blades follow the reference): a soft vertical
    // gradient from the palette's mid tone to a slightly deeper one.
    const ImU32 top = Lerp(p.mid, p.light, 0.18f) | IM_COL32_A_MASK;
    const ImU32 bottom = Lerp(p.mid, p.color, 0.45f) | IM_COL32_A_MASK;
    dl->AddRectFilledMultiColor(r.min, r.max, top, top, bottom, bottom);
    // Thin shade where the page meets the blades, so they read as in front.
    dl->AddRectFilledMultiColor(r.min, ImVec2(r.min.x + 14.0f, r.max.y), IM_COL32(0, 0, 0, 60), IM_COL32(0, 0, 0, 0),
                                IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 60));
    dl->AddRectFilledMultiColor(ImVec2(r.max.x - 12.0f, r.min.y), r.max, IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 50),
                                IM_COL32(0, 0, 0, 50), IM_COL32(0, 0, 0, 0));
}

void TopBar(ImDrawList* dl, const draw::Rect& r, const Palette& p) {
    // Same as the desktop app's title bar: flat horizontal gradient #447F3E -> #9ACA3C
    // (xb-homebrew-vault XBVault/Assets/Themes/BladesTheme.axaml:58-61), square ends.
    (void)p;
    const ImU32 a = Hex(0x447F3E), b = Hex(0x9ACA3C);
    dl->AddRectFilledMultiColor(r.min, r.max, a, b, b, a);
    dl->AddLine(ImVec2(r.min.x, r.max.y - 0.5f), ImVec2(r.max.x, r.max.y - 0.5f), IM_COL32(0, 0, 0, 70), 1.0f);
}

void BottomBar(ImDrawList* dl, const draw::Rect& r, const Palette& p) {
    // Flat status bar like the desktop app's (BladesTheme BladesBg #0D1117), with a
    // 2 px line in the active blade's color.
    dl->AddRectFilled(r.min, r.max, Hex(0x0D1117, 245));
    dl->AddRectFilled(r.min, ImVec2(r.max.x, r.min.y + 2.0f), p.color);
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
    const float fs = size * 0.58f;
    const ImVec2 ts = draw::Measure(font, fs, txt);
    Text(dl, font, fs, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), withA(letter, a), txt);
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
    Text(dl, font, fontSize, ImVec2(pos.x + fontSize * 0.5f, pos.y + fontSize * 0.15f), textCol, text);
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
    const float pad = primary ? 14.0f : 0.0f;
    return pad + GlyphWidth(glyphFont, glyph) + 12.0f + draw::Measure(labelFont, labelSize, label).x + pad * 1.6f;
}

float ActionButton(ImDrawList* dl, ImFont* glyphFont, ImFont* labelFont, float labelSize, ImVec2 pos, const char* glyph,
                   const char* label, ImU32 ink, bool primary, bool enabled) {
    const float w = ActionButtonWidth(glyphFont, labelFont, labelSize, glyph, label, primary);
    const float h = kGlyphSize + (primary ? 16.0f : 0.0f);
    if (primary) {  // flat pill behind the page's main action
        dl->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + h), (ink & ~IM_COL32_A_MASK) | (0x22u << IM_COL32_A_SHIFT), h * 0.5f);
        dl->AddRect(pos, ImVec2(pos.x + w, pos.y + h), (ink & ~IM_COL32_A_MASK) | (0x60u << IM_COL32_A_SHIFT), h * 0.5f, 1.5f);
    }
    const float pad = primary ? 14.0f : 0.0f;
    const ImVec2 g(pos.x + pad, pos.y + (h - kGlyphSize) * 0.5f);
    const float alpha = enabled ? 1.0f : 0.4f;
    float gw;
    if (IsFace(glyph)) gw = FaceButton(dl, glyphFont, g, kGlyphSize, glyph[0], alpha);
    else gw = Chip(dl, glyphFont, kChipFont, ImVec2(g.x, g.y + 4.0f), glyph, enabled ? ink : (ink & ~IM_COL32_A_MASK) | (0x70u << IM_COL32_A_SHIFT));
    const ImU32 col = enabled ? ink : (ink & ~IM_COL32_A_MASK) | (0x70u << IM_COL32_A_SHIFT);
    const ImVec2 ts = draw::Measure(labelFont, labelSize, label);
    dl->AddText(labelFont, labelSize, ImVec2(g.x + gw + 12.0f, pos.y + (h - ts.y) * 0.5f), col, label);
    return w;
}

}  // namespace xbv::ui::blade
