// ImDrawList helpers for the custom-drawn shell (no ImGui windows needed).
#pragma once

#include "imgui.h"

#include <string>

namespace xbv::ui::draw {

struct Rect {
    ImVec2 min, max;
    float W() const { return max.x - min.x; }
    float H() const { return max.y - min.y; }
    ImVec2 Center() const { return ImVec2((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f); }
};

ImVec2 Measure(ImFont* font, float size, const char* text);

// Single line, trimmed with "..." to fit maxWidth.
void Text(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 col, const char* text, float maxWidth = 0.0f);

// Wrapped paragraph clipped to `maxLines`. Returns the height used.
float Paragraph(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 col, const char* text, float wrapWidth,
                int maxLines);

// Text rotated around its center (blade labels use -90 degrees).
void RotatedText(ImDrawList* dl, ImFont* font, float size, ImVec2 center, ImU32 col, const char* text, float radians);

// Image scaled to fill `r` (center crop), with rounded corners.
void ImageCover(ImDrawList* dl, ImTextureID tex, ImVec2 texSize, const Rect& r, float rounding,
                ImDrawFlags flags = ImDrawFlags_RoundAll, ImU32 tint = IM_COL32_WHITE);

// Text centred on `center` by its *ink* bounds (the real glyph boxes), not by the
// line box, so a letter sits optically centred in a circle or key-cap.
void CenteredText(ImDrawList* dl, ImFont* font, float size, ImVec2 center, ImU32 col, const char* text);

// Letter-spaced text (the desktop brand uses LetterSpacing 2-3). Returns the width.
float TrackedText(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 col, const char* text, float spacing);
float TrackedWidth(ImFont* font, float size, const char* text, float spacing);

// Image scaled to fit inside `r` (letterboxed, never cropped). Returns the rect used.
Rect ImageContain(ImDrawList* dl, ImTextureID tex, ImVec2 texSize, const Rect& r, ImU32 tint = IM_COL32_WHITE);

// Placeholder art while an image loads or when decode fails: tinted panel + initials.
void Placeholder(ImDrawList* dl, ImFont* font, const Rect& r, const std::string& title, float rounding,
                 ImDrawFlags flags = ImDrawFlags_RoundAll);

// Rounded label ("Installed", "RECOMMENDED · EMULATION").
float Pill(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 bg, ImU32 fg, const char* text);
float PillWidth(ImFont* font, float size, const char* text);

// Gamepad face button glyph: colored ring with a letter (A/B/X/Y) or a small
// rounded box for LB/RB/LT/RT/Menu/View. Returns the width used.
float Glyph(ImDrawList* dl, ImFont* font, ImVec2 pos, float height, const char* label, ImU32 colorOverride = 0);

// Progress bar 0..1.
void Progress(ImDrawList* dl, const Rect& r, float t, ImU32 fill);

// Vault dial mark used as the app logo: ring, tick marks, three-spoke handle.
void VaultDial(ImDrawList* dl, ImVec2 center, float radius, ImU32 ring, ImU32 accent, float spin);

// Huge, faint vault-door watermark (concentric rings + locking bolts).
void VaultDoorWatermark(ImDrawList* dl, ImVec2 center, float radius, ImU32 col, float spin);

// Soft outer glow used for the focused element.
void FocusRing(ImDrawList* dl, const Rect& r, float rounding, double time);

}  // namespace xbv::ui::draw
