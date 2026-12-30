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
inline constexpr float kBladePad = 23.0f;  // container padding: 0 1.2% (reference)
inline constexpr float kFontBladeLabel = 38.0f;  // clamp(17px, 2.35vw, 39px) at 1920 px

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

// Blade palettes {color, light, mid, dark, ink}, in blade order. Browse and
// Installed reuse the reference's "games" and "marketplace" palettes verbatim
// (blades-dashboard.vercel.app); the other three keep its color and derive the
// rest the same way (light/mid lighter, dark/ink darker).
inline constexpr ImU32 kPal[5][5] = {
    {IM_COL32(0x43, 0x89, 0x24, 255), IM_COL32(0xc1, 0xeb, 0x8d, 255), IM_COL32(0x85, 0xc6, 0x4f, 255), IM_COL32(0x23, 0x55, 0x1a, 255), IM_COL32(0x21, 0x39, 0x14, 255)},  // Browse (green)
    {IM_COL32(0xc1, 0x6a, 0x25, 255), IM_COL32(0xff, 0xd0, 0x8a, 255), IM_COL32(0xe9, 0x97, 0x44, 255), IM_COL32(0x88, 0x42, 0x13, 255), IM_COL32(0x40, 0x25, 0x0c, 255)},  // Installed (orange)
    {IM_COL32(0x28, 0x69, 0xbd, 255), IM_COL32(0xa9, 0xd2, 0xff, 255), IM_COL32(0x5b, 0x97, 0xdd, 255), IM_COL32(0x15, 0x3e, 0x78, 255), IM_COL32(0x0c, 0x22, 0x40, 255)},  // Downloads (blue)
    {IM_COL32(0x67, 0x51, 0xb1, 255), IM_COL32(0xd6, 0xca, 0xff, 255), IM_COL32(0x93, 0x7e, 0xd8, 255), IM_COL32(0x3b, 0x2b, 0x75, 255), IM_COL32(0x1e, 0x15, 0x40, 255)},  // Settings (purple)
    {IM_COL32(0xcb, 0x84, 0x1e, 255), IM_COL32(0xff, 0xdc, 0x91, 255), IM_COL32(0xe8, 0xa8, 0x48, 255), IM_COL32(0x87, 0x52, 0x0f, 255), IM_COL32(0x3f, 0x27, 0x06, 255)},  // About (amber)
};
inline constexpr ImU32 kBladeColors[] = {kPal[0][0], kPal[1][0], kPal[2][0], kPal[3][0], kPal[4][0]};

// Gamepad glyph colors (A green, B red, X blue, Y yellow).
inline constexpr ImU32 kGlyphA = IM_COL32(96, 200, 64, 255);
inline constexpr ImU32 kGlyphB = IM_COL32(232, 72, 64, 255);
inline constexpr ImU32 kGlyphX = IM_COL32(56, 132, 240, 255);
inline constexpr ImU32 kGlyphY = IM_COL32(240, 196, 40, 255);

}  // namespace xbv::ui::theme
