// Visual constants for the blade shell. Layout units are pixels of the fixed
// 1920x1080 back buffer (CoreWindow always reports 1080p on Xbox, even at 4K).
// Colors were sampled from docs/images/concept*.jpeg; see docs/ui-design.md.
#pragma once

#include "imgui.h"

namespace xbv::ui::theme {

// ---- canvas
inline constexpr float kWidth = 1920.0f;
inline constexpr float kHeight = 1080.0f;
// TV title-safe inset: 48x27 effective px at 960x540 => 96x54 at 1080p
// (Microsoft Learn, "Designing for Xbox and TV"). Backgrounds bleed past it, text never does.
inline constexpr float kSafeX = 96.0f;
inline constexpr float kSafeY = 54.0f;

// ---- fixed full-width bars; the blades live between them
inline constexpr float kTopBarH = 108.0f;
inline constexpr float kBottomBarH = 62.0f;  // half of the first version (maintainer)
inline constexpr float kBladePad = 0.0f;     // outer curved blades bleed flush to the screen edges
inline constexpr float kFontBladeLabel = 30.0f;

// ---- tiles / cards
inline constexpr float kTileW = 300.0f;
inline constexpr float kTileH = 276.0f;
inline constexpr float kTileImageH = 168.0f;
inline constexpr float kTileGap = 24.0f;
inline constexpr float kCardRounding = 14.0f;

// ---- type scale (Roboto Medium, dynamic atlas)
inline constexpr float kFontTitle = 44.0f;
inline constexpr float kFontHero = 40.0f;
inline constexpr float kFontHeading = 28.0f;
inline constexpr float kFontBody = 24.0f;
inline constexpr float kFontSmall = 20.0f;
inline constexpr float kFontBlade = 32.0f;

// ---- palette
inline constexpr ImU32 kBgTop = IM_COL32(10, 26, 38, 255);
inline constexpr ImU32 kBgBottom = IM_COL32(6, 14, 22, 255);
inline constexpr ImU32 kPanel = IM_COL32(18, 40, 56, 235);
inline constexpr ImU32 kPanelHi = IM_COL32(26, 56, 76, 245);
inline constexpr ImU32 kStroke = IM_COL32(60, 110, 140, 160);
inline constexpr ImU32 kFocus = IM_COL32(94, 234, 212, 255);  // teal glow around the focused tile
inline constexpr ImU32 kText = IM_COL32(240, 244, 248, 255);
inline constexpr ImU32 kTextMuted = IM_COL32(150, 170, 186, 255);
inline constexpr ImU32 kSuccess = IM_COL32(76, 175, 80, 255);
inline constexpr ImU32 kWarning = IM_COL32(243, 156, 18, 255);
inline constexpr ImU32 kDanger = IM_COL32(231, 76, 60, 255);
inline constexpr ImU32 kAccent = IM_COL32(93, 194, 30, 255);  // primary button green

// Modern jewel-tone blade palettes {color, light, mid, dark, ink}:
//   color / light : vibrant curved blade rail & highlight rim
//   mid   / dark  : deep rich page gradient (top -> bottom)
//   ink           : high-contrast light text on the dark-tinted page
inline constexpr ImU32 kPal[5][5] = {
    {IM_COL32(0x3E, 0xA6, 0x2F, 255), IM_COL32(0x8C, 0xE8, 0x6B, 255), IM_COL32(0x1B, 0x47, 0x21, 255), IM_COL32(0x0D, 0x24, 0x11, 255), IM_COL32(0xF2, 0xF8, 0xF2, 255)},  // Browse (green)
    {IM_COL32(0xDE, 0x7A, 0x22, 255), IM_COL32(0xFF, 0xB9, 0x66, 255), IM_COL32(0x4E, 0x2B, 0x12, 255), IM_COL32(0x28, 0x14, 0x08, 255), IM_COL32(0xFA, 0xF5, 0xF0, 255)},  // Installed (orange)
    {IM_COL32(0x2B, 0x7A, 0xD4, 255), IM_COL32(0x7C, 0xC0, 0xFF, 255), IM_COL32(0x16, 0x37, 0x60, 255), IM_COL32(0x0B, 0x1D, 0x36, 255), IM_COL32(0xF2, 0xF7, 0xFC, 255)},  // Downloads (blue)
    {IM_COL32(0x7D, 0x52, 0xC8, 255), IM_COL32(0xBF, 0xA2, 0xFF, 255), IM_COL32(0x31, 0x20, 0x54, 255), IM_COL32(0x19, 0x10, 0x2E, 255), IM_COL32(0xF6, 0xF3, 0xFC, 255)},  // Settings (purple)
    {IM_COL32(0x23, 0x94, 0x8B, 255), IM_COL32(0x6E, 0xE6, 0xDB, 255), IM_COL32(0x13, 0x41, 0x42, 255), IM_COL32(0x09, 0x22, 0x24, 255), IM_COL32(0xF0, 0xFA, 0xF9, 255)},  // About (teal)
};
inline constexpr ImU32 kBladeColors[] = {kPal[0][0], kPal[1][0], kPal[2][0], kPal[3][0], kPal[4][0]};

// Gamepad glyph colors (A green, B red, X blue, Y yellow).
inline constexpr ImU32 kGlyphA = IM_COL32(96, 200, 64, 255);
inline constexpr ImU32 kGlyphB = IM_COL32(232, 72, 64, 255);
inline constexpr ImU32 kGlyphX = IM_COL32(56, 132, 240, 255);
inline constexpr ImU32 kGlyphY = IM_COL32(240, 196, 40, 255);

}  // namespace xbv::ui::theme
