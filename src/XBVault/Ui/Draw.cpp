#include "pch.h"
#include "Ui/Draw.h"
#include "Ui/Theme.h"

#include <cmath>

namespace xbv::ui::draw {

ImVec2 Measure(ImFont* font, float size, const char* text) { return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text); }

void Text(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 col, const char* text, float maxWidth) {
    if (!text || !*text) return;
    if (maxWidth <= 0.0f || Measure(font, size, text).x <= maxWidth) {
        dl->AddText(font, size, pos, col, text);
        return;
    }
    // Trim by UTF-8 code points until "<prefix>..." fits.
    std::string s = text;
    const float ell = Measure(font, size, "...").x;
    while (!s.empty()) {
        do {
            s.pop_back();
        } while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80);
        if (Measure(font, size, s.c_str()).x + ell <= maxWidth) break;
    }
    s += "...";
    dl->AddText(font, size, pos, col, s.c_str());
}

float Paragraph(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 col, const char* text, float wrapWidth,
                int maxLines) {
    if (!text || !*text) return 0.0f;
    const float lineH = font->CalcTextSizeA(size, FLT_MAX, 0.0f, "Ag").y;
    const float maxH = lineH * static_cast<float>(maxLines) + 2.0f;
    const ImVec2 full = font->CalcTextSizeA(size, FLT_MAX, wrapWidth, text);
    const float h = (std::min)(full.y, maxH);
    const ImVec4 clip(pos.x, pos.y, pos.x + wrapWidth, pos.y + h);
    dl->AddText(font, size, pos, col, text, nullptr, wrapWidth, &clip);
    return h;
}

void CenteredText(ImDrawList* dl, ImFont* font, float size, ImVec2 center, ImU32 col, const char* text) {
    ImFontBaked* baked = font->GetFontBaked(size);
    float minX = FLT_MAX, maxX = -FLT_MAX, minY = FLT_MAX, maxY = -FLT_MAX, pen = 0.0f;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(text);
    while (*p) {
        unsigned int cp = *p++;
        if ((cp & 0xE0u) == 0xC0u && p[0]) {
            cp = ((cp & 0x1Fu) << 6) | (p[0] & 0x3Fu);
            p += 1;
        } else if ((cp & 0xF0u) == 0xE0u && p[0] && p[1]) {
            cp = ((cp & 0x0Fu) << 12) | ((p[0] & 0x3Fu) << 6) | (p[1] & 0x3Fu);
            p += 2;
        } else if ((cp & 0xF8u) == 0xF0u && p[0] && p[1] && p[2]) {
            cp = ((cp & 0x07u) << 18) | ((p[0] & 0x3Fu) << 12) | ((p[1] & 0x3Fu) << 6) | (p[2] & 0x3Fu);
            p += 3;
        }
        const ImFontGlyph* g = baked ? baked->FindGlyph(static_cast<ImWchar>(cp)) : nullptr;
        if (!g) continue;
        if (g->Visible) {
            minX = (std::min)(minX, pen + g->X0);
            maxX = (std::max)(maxX, pen + g->X1);
            minY = (std::min)(minY, g->Y0);
            maxY = (std::max)(maxY, g->Y1);
        }
        pen += g->AdvanceX;
    }
    if (minX > maxX) {  // no glyph info: fall back to the line box
        const ImVec2 ts = Measure(font, size, text);
        dl->AddText(font, size, ImVec2(center.x - ts.x * 0.5f, center.y - ts.y * 0.5f), col, text);
        return;
    }
    dl->AddText(font, size, ImVec2(std::round(center.x - (minX + maxX) * 0.5f), std::round(center.y - (minY + maxY) * 0.5f)), col,
                text);
}

float TrackedWidth(ImFont* font, float size, const char* text, float spacing) {
    float w = 0.0f;
    int n = 0;
    for (const char* p = text; *p; ++n) {
        const char* next = p + 1;
        while (*next && (static_cast<unsigned char>(*next) & 0xC0) == 0x80) ++next;
        w += font->CalcTextSizeA(size, FLT_MAX, 0.0f, p, next).x;
        p = next;
    }
    return w + spacing * static_cast<float>((std::max)(0, n - 1));
}

float TrackedText(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 col, const char* text, float spacing) {
    float x = pos.x;
    for (const char* p = text; *p;) {
        const char* next = p + 1;
        while (*next && (static_cast<unsigned char>(*next) & 0xC0) == 0x80) ++next;
        dl->AddText(font, size, ImVec2(x, pos.y), col, p, next);
        x += font->CalcTextSizeA(size, FLT_MAX, 0.0f, p, next).x + spacing;
        p = next;
    }
    return x - pos.x - spacing;
}

void RotatedText(ImDrawList* dl, ImFont* font, float size, ImVec2 center, ImU32 col, const char* text, float radians) {
    // AddText clips glyphs against the clip rect *before* we rotate them, so lay the
    // text out at a spot that is surely on screen, then rotate + move it into place.
    const ImVec2 ts = Measure(font, size, text);
    const ImVec2 origin(8.0f + ts.x * 0.5f, 8.0f + ts.y * 0.5f);
    const int start = dl->VtxBuffer.Size;
    dl->AddText(font, size, ImVec2(8.0f, 8.0f), col, text);
    const float c = std::cos(radians), s = std::sin(radians);
    for (int i = start; i < dl->VtxBuffer.Size; ++i) {
        ImDrawVert& v = dl->VtxBuffer[i];
        const float x = v.pos.x - origin.x, y = v.pos.y - origin.y;
        v.pos = ImVec2(center.x + x * c - y * s, center.y + x * s + y * c);
    }
}

void ImageCover(ImDrawList* dl, ImTextureID tex, ImVec2 texSize, const Rect& r, float rounding, ImDrawFlags flags, ImU32 tint) {
    ImVec2 uv0(0, 0), uv1(1, 1);
    if (texSize.x > 0 && texSize.y > 0) {
        const float boxAspect = r.W() / r.H();
        const float texAspect = texSize.x / texSize.y;
        if (texAspect > boxAspect) {  // wider than the box: crop left/right
            const float keep = boxAspect / texAspect;
            uv0.x = (1.0f - keep) * 0.5f;
            uv1.x = 1.0f - uv0.x;
        } else {  // taller: crop top/bottom
            const float keep = texAspect / boxAspect;
            uv0.y = (1.0f - keep) * 0.5f;
            uv1.y = 1.0f - uv0.y;
        }
    }
    dl->AddImageRounded(ImTextureRef(tex), r.min, r.max, uv0, uv1, tint, rounding, flags);
}

Rect ImageContain(ImDrawList* dl, ImTextureID tex, ImVec2 texSize, const Rect& r, ImU32 tint) {
    if (texSize.x <= 0 || texSize.y <= 0) return r;
    const float s = (std::min)(r.W() / texSize.x, r.H() / texSize.y);
    const ImVec2 sz(texSize.x * s, texSize.y * s);
    const ImVec2 c = r.Center();
    const Rect out{ImVec2(c.x - sz.x * 0.5f, c.y - sz.y * 0.5f), ImVec2(c.x + sz.x * 0.5f, c.y + sz.y * 0.5f)};
    dl->AddImage(ImTextureRef(tex), out.min, out.max, ImVec2(0, 0), ImVec2(1, 1), tint);
    return out;
}

void Placeholder(ImDrawList* dl, ImFont* font, const Rect& r, const std::string& title, float rounding,
                 ImDrawFlags flags) {
    // Stable tint per title so the shelf does not look uniform while art loads.
    uint32_t h = 2166136261u;
    for (unsigned char ch : title) h = (h ^ ch) * 16777619u;
    const ImU32 a = IM_COL32(20 + (h & 0x3F), 40 + ((h >> 6) & 0x3F), 70 + ((h >> 12) & 0x3F), 255);
    const ImU32 b = IM_COL32(8, 18, 28, 255);
    dl->AddRectFilledMultiColor(r.min, r.max, a, a, b, b);
    dl->PushClipRect(r.min, r.max, true);
    VaultDoorWatermark(dl, ImVec2(r.max.x - r.H() * 0.2f, r.Center().y), r.H() * 0.62f, IM_COL32(255, 255, 255, 22), 0.3f);
    dl->PopClipRect();
    if (rounding > 0) dl->AddRect(r.min, r.max, theme::kStroke, rounding, 1.0f, flags);

    std::string initials;
    for (size_t i = 0; i < title.size() && initials.size() < 2; ++i)
        if (isalnum(static_cast<unsigned char>(title[i])) && (i == 0 || title[i - 1] == ' '))
            initials.push_back(static_cast<char>(toupper(static_cast<unsigned char>(title[i]))));
    const float size = (std::min)(r.H() * 0.45f, 96.0f);
    const ImVec2 ts = Measure(font, size, initials.c_str());
    const ImVec2 c = r.Center();
    dl->AddText(font, size, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), IM_COL32(255, 255, 255, 110), initials.c_str());
}

float Pill(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 bg, ImU32 fg, const char* text) {
    const ImVec2 ts = Measure(font, size, text);
    const float padX = size * 0.6f, padY = size * 0.25f;
    const ImVec2 max(pos.x + ts.x + padX * 2, pos.y + ts.y + padY * 2);
    dl->AddRectFilled(pos, max, bg, (max.y - pos.y) * 0.5f);
    CenteredText(dl, font, size, ImVec2((pos.x + max.x) * 0.5f, (pos.y + max.y) * 0.5f), fg, text);
    return max.x - pos.x;
}

float PillWidth(ImFont* font, float size, const char* text) { return Measure(font, size, text).x + size * 1.2f; }

float Glyph(ImDrawList* dl, ImFont* font, ImVec2 pos, float height, const char* label, ImU32 colorOverride) {
    const std::string_view l = label;
    ImU32 col = theme::kText;
    if (l == "A") col = theme::kGlyphA;
    else if (l == "B") col = theme::kGlyphB;
    else if (l == "X") col = theme::kGlyphX;
    else if (l == "Y") col = theme::kGlyphY;
    if (colorOverride) col = colorOverride;

    const float textSize = height * (l.size() == 1 ? 0.7f : 0.5f);
    const ImVec2 ts = Measure(font, textSize, label);
    if (l.size() == 1) {
        const ImVec2 c(pos.x + height * 0.5f, pos.y + height * 0.5f);
        dl->AddCircle(c, height * 0.46f, col, 0, 2.5f);
        dl->AddText(font, textSize, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), col, label);
        return height;
    }
    const float w = (std::max)(height * 1.3f, ts.x + height * 0.5f);
    dl->AddRect(pos, ImVec2(pos.x + w, pos.y + height), col, height * 0.3f, 2.0f, 0);
    dl->AddText(font, textSize, ImVec2(pos.x + (w - ts.x) * 0.5f, pos.y + (height - ts.y) * 0.5f), col, label);
    return w;
}

void Progress(ImDrawList* dl, const Rect& r, float t, ImU32 fill) {
    t = (std::clamp)(t, 0.0f, 1.0f);
    const float rr = r.H() * 0.5f;
    dl->AddRectFilled(r.min, r.max, IM_COL32(255, 255, 255, 30), rr);
    if (t > 0.0f) dl->AddRectFilled(r.min, ImVec2(r.min.x + (std::max)(r.H(), r.W() * t), r.max.y), fill, rr);
}

void FocusRing(ImDrawList* dl, const Rect& r, float rounding, double time) {
    const float pulse = 0.65f + 0.35f * static_cast<float>(std::sin(time * 4.0));
    const ImU32 glow = IM_COL32(94, 234, 212, static_cast<int>(70 * pulse));
    for (int i = 3; i >= 1; --i) {
        const float g = static_cast<float>(i) * 3.0f;
        dl->AddRect(ImVec2(r.min.x - g, r.min.y - g), ImVec2(r.max.x + g, r.max.y + g), glow, rounding + g, 3.0f, 0);
    }
    dl->AddRect(r.min, r.max, theme::kFocus, rounding, 3.5f, 0);
}

void VaultDial(ImDrawList* dl, ImVec2 c, float radius, ImU32 ring, ImU32 accent, float spin) {
    dl->AddCircleFilled(c, radius, IM_COL32(12, 26, 38, 255), 48);
    dl->AddCircle(c, radius, ring, 48, radius * 0.12f);
    for (int i = 0; i < 24; ++i) {  // tick marks
        const float a = spin + i * (6.2831853f / 24.0f);
        const float r0 = radius * (i % 6 == 0 ? 0.62f : 0.72f), r1 = radius * 0.82f;
        dl->AddLine(ImVec2(c.x + std::cos(a) * r0, c.y + std::sin(a) * r0), ImVec2(c.x + std::cos(a) * r1, c.y + std::sin(a) * r1),
                    i % 6 == 0 ? accent : IM_COL32(180, 200, 210, 160), i % 6 == 0 ? 3.0f : 1.5f);
    }
    for (int i = 0; i < 3; ++i) {  // handle spokes
        const float a = -spin * 0.5f + i * (6.2831853f / 3.0f);
        const ImVec2 tip(c.x + std::cos(a) * radius * 0.5f, c.y + std::sin(a) * radius * 0.5f);
        dl->AddLine(c, tip, accent, radius * 0.14f);
        dl->AddCircleFilled(tip, radius * 0.1f, accent);
    }
    dl->AddCircleFilled(c, radius * 0.18f, accent);
    dl->AddCircleFilled(c, radius * 0.08f, IM_COL32(12, 26, 38, 255));
}

void VaultDoorWatermark(ImDrawList* dl, ImVec2 c, float radius, ImU32 col, float spin) {
    dl->AddCircle(c, radius, col, 128, 18.0f);
    dl->AddCircle(c, radius * 0.86f, col, 128, 4.0f);
    dl->AddCircle(c, radius * 0.55f, col, 96, 10.0f);
    dl->AddCircle(c, radius * 0.18f, col, 64, 8.0f);
    for (int i = 0; i < 12; ++i) {  // locking bolts
        const float a = spin + i * (6.2831853f / 12.0f);
        const ImVec2 p0(c.x + std::cos(a) * radius * 0.88f, c.y + std::sin(a) * radius * 0.88f);
        const ImVec2 p1(c.x + std::cos(a) * radius * 1.02f, c.y + std::sin(a) * radius * 1.02f);
        dl->AddLine(p0, p1, col, 26.0f);
    }
    for (int i = 0; i < 4; ++i) {  // spoked wheel
        const float a = -spin * 2.0f + i * (6.2831853f / 4.0f);
        dl->AddLine(ImVec2(c.x + std::cos(a) * radius * 0.18f, c.y + std::sin(a) * radius * 0.18f),
                    ImVec2(c.x + std::cos(a) * radius * 0.55f, c.y + std::sin(a) * radius * 0.55f), col, 12.0f);
    }
}

}  // namespace xbv::ui::draw
