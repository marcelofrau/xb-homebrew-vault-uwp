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

}  // namespace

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
    // linear-gradient(110deg, color, mid 17%, mid 82%, color) - horizontal bands.
    const float x0 = r.min.x, w = r.W();
    const float cuts[] = {0.0f, 0.17f, 0.82f, 1.0f};
    const ImU32 cols[] = {p.color, p.mid, p.mid, p.color};
    for (int i = 0; i < 3; ++i)
        dl->AddRectFilledMultiColor(ImVec2(x0 + w * cuts[i], r.min.y), ImVec2(x0 + w * cuts[i + 1], r.max.y), cols[i], cols[i + 1],
                                    cols[i + 1], cols[i]);
    // radial-gradient(ellipse at 48% 69%, light 0%, transparent 68%)
    const ImVec2 c(x0 + w * 0.48f, r.min.y + r.H() * 0.69f);
    constexpr int kLayers = 18;
    for (int i = 0; i < kLayers; ++i) {
        const float t = static_cast<float>(i) / (kLayers - 1);
        const float k = 0.68f * (1.0f - t) + 0.04f;
        const ImU32 col = (p.light & ~IM_COL32_A_MASK) | (static_cast<ImU32>(16 + 10 * t) << IM_COL32_A_SHIFT);
        dl->AddEllipseFilled(c, ImVec2(w * k, r.H() * k), col, 0.0f, 64);
    }
    // inset 10px 0 16px -12px #000, inset -8px 0 13px -10px #000
    dl->AddRectFilledMultiColor(r.min, ImVec2(r.min.x + 18.0f, r.max.y), IM_COL32(0, 0, 0, 90), IM_COL32(0, 0, 0, 0),
                                IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 90));
    dl->AddRectFilledMultiColor(ImVec2(r.max.x - 14.0f, r.min.y), r.max, IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 80),
                                IM_COL32(0, 0, 0, 80), IM_COL32(0, 0, 0, 0));
}

void TopBar(ImDrawList* dl, const draw::Rect& r, const Palette& p) {
    // linear-gradient(105deg, dark b8, color 38%, color c9); radius 0 0 28 28 / 22; inset 0 -2px 4px #00000035
    const ImU32 a = (p.dark & ~IM_COL32_A_MASK) | (0xF0u << IM_COL32_A_SHIFT);
    const ImU32 b = (p.color & ~IM_COL32_A_MASK) | (0xFFu << IM_COL32_A_SHIFT);
    const ImU32 c = (p.color & ~IM_COL32_A_MASK) | (0xF0u << IM_COL32_A_SHIFT);
    dl->AddRectFilled(r.min, r.max, c, 26.0f, ImDrawFlags_RoundBottom);
    const float split = r.min.x + r.W() * 0.38f;
    dl->AddRectFilledMultiColor(ImVec2(r.min.x, r.min.y), ImVec2(split, r.max.y - 26.0f), a, b, b, a);
    dl->AddRectFilledMultiColor(ImVec2(r.min.x + 26.0f, r.max.y - 26.0f), ImVec2(split, r.max.y), a, b, b, a);
    dl->AddRectFilledMultiColor(ImVec2(r.min.x, r.max.y - 6.0f), ImVec2(r.max.x, r.max.y), IM_COL32(0, 0, 0, 0),
                                IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0x35), IM_COL32(0, 0, 0, 0x35));
    dl->AddLine(ImVec2(r.min.x + 26.0f, r.max.y + 1.0f), ImVec2(r.max.x - 26.0f, r.max.y + 1.0f), IM_COL32(255, 255, 255, 0x2b), 2.0f);
}

void BottomBar(ImDrawList* dl, const draw::Rect& r, const Palette& p) {
    // linear-gradient(110deg, color aa, mid 99 50%, color cc); radius 35 35 0 0 / 21; border-top 1px #ffffff50
    const ImU32 a = (p.color & ~IM_COL32_A_MASK) | (0xF2u << IM_COL32_A_SHIFT);
    const ImU32 m = Lerp(p.color, p.mid, 0.55f) | IM_COL32_A_MASK;
    dl->AddRectFilled(r.min, r.max, a, 30.0f, ImDrawFlags_RoundTop);
    const float mid = r.min.x + r.W() * 0.5f;
    dl->AddRectFilledMultiColor(ImVec2(r.min.x + 30.0f, r.min.y), ImVec2(mid, r.max.y), a, m, m, a);
    dl->AddRectFilledMultiColor(ImVec2(mid, r.min.y), ImVec2(r.max.x - 30.0f, r.max.y), m, a, a, m);
    dl->AddLine(ImVec2(r.min.x + 30.0f, r.min.y + 0.5f), ImVec2(r.max.x - 30.0f, r.min.y + 0.5f), IM_COL32(255, 255, 255, 0x50), 1.0f);
    dl->AddRectFilledMultiColor(ImVec2(r.min.x + 30.0f, r.min.y - 6.0f), ImVec2(r.max.x - 30.0f, r.min.y), IM_COL32(0, 0, 0, 0),
                                IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0x2b), IM_COL32(0, 0, 0, 0x2b));
}

void Selection(ImDrawList* dl, const draw::Rect& r, float rounding) {
    // background: linear-gradient(100deg, #ffffff90, #ffffff35 60%, #ffffff08)
    // box-shadow: inset 0 1px 1px #ffffffd9, 0 0 0 1px #ffffff70, 0 2px 5px #00000040
    dl->AddRectFilled(ImVec2(r.min.x, r.min.y + 2.0f), ImVec2(r.max.x, r.max.y + 4.0f), IM_COL32(0, 0, 0, 0x30), rounding);
    const float split = r.min.x + r.W() * 0.6f;
    dl->PushClipRect(r.min, r.max, true);
    dl->AddRectFilledMultiColor(r.min, ImVec2(split, r.max.y), IM_COL32(255, 255, 255, 0x90), IM_COL32(255, 255, 255, 0x35),
                                IM_COL32(255, 255, 255, 0x35), IM_COL32(255, 255, 255, 0x90));
    dl->AddRectFilledMultiColor(ImVec2(split, r.min.y), r.max, IM_COL32(255, 255, 255, 0x35), IM_COL32(255, 255, 255, 0x08),
                                IM_COL32(255, 255, 255, 0x08), IM_COL32(255, 255, 255, 0x35));
    dl->PopClipRect();
    dl->AddRect(r.min, r.max, IM_COL32(255, 255, 255, 0x70), rounding, 1.5f);
    dl->AddLine(ImVec2(r.min.x + rounding, r.min.y + 1.5f), ImVec2(r.max.x - rounding, r.min.y + 1.5f), IM_COL32(255, 255, 255, 0xD9), 1.5f);
}

float FaceButton(ImDrawList* dl, ImFont* font, ImVec2 pos, float size, char button, float alpha) {
    // radial-gradient(circle at 36% 23%, light, dark 80%) + 1px #30413055 border, text #20321e
    ImU32 light = Hex(0xdcf7a0), dark = Hex(0x4c991f);  // A
    if (button == 'B') { light = Hex(0xffb1a0); dark = Hex(0xb93824); }
    if (button == 'X') { light = Hex(0xb4e9ff); dark = Hex(0x2369b9); }
    if (button == 'Y') { light = Hex(0xfff4b3); dark = Hex(0xcda424); }
    const int a = static_cast<int>(255 * alpha);
    auto withA = [&](ImU32 c) { return (c & ~IM_COL32_A_MASK) | (static_cast<ImU32>(a) << IM_COL32_A_SHIFT); };
    const float r = size * 0.5f;
    const ImVec2 c(pos.x + r, pos.y + r);
    dl->AddCircleFilled(ImVec2(c.x, c.y + 2.0f), r, IM_COL32(0, 0, 0, static_cast<int>(0x60 * alpha)));
    RadialCircle(dl, c, r, withA(light), withA(dark), ImVec2(-r * 0.28f, -r * 0.54f));
    dl->AddCircle(c, r, IM_COL32(0x30, 0x41, 0x30, static_cast<int>(0x55 * alpha)), 32, 1.0f);
    const char txt[2] = {button, 0};
    const float fs = size * 0.62f;
    const ImVec2 ts = draw::Measure(font, fs, txt);
    Text(dl, font, fs, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f + 1.0f), IM_COL32(255, 255, 255, static_cast<int>(0x70 * alpha)), txt);
    Text(dl, font, fs, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), withA(Hex(0x20321e)), txt);
    return size;
}

float Chip(ImDrawList* dl, ImFont* font, float fontSize, ImVec2 pos, const char* text, ImU32 textCol) {
    const ImVec2 ts = draw::Measure(font, fontSize, text);
    const ImVec2 max(pos.x + ts.x + fontSize, pos.y + ts.y + fontSize * 0.3f);
    dl->AddRect(pos, max, IM_COL32(255, 255, 255, 0x50), 6.0f, 1.0f);
    Text(dl, font, fontSize, ImVec2(pos.x + fontSize * 0.5f, pos.y + fontSize * 0.15f + 2.0f), IM_COL32(0, 0, 0, 0x70), text);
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
    if (primary) {
        const draw::Rect r{pos, ImVec2(pos.x + w, pos.y + h)};
        Selection(dl, r, h * 0.5f);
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
