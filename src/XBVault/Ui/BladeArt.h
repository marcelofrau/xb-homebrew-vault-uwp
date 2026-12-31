// Blade artwork, ported from the reference implementation at
// https://blades-dashboard.vercel.app/ (inspected 2026-12-30; see
// docs/ui-design.md#reference-blades-dashboard). Each blade there is an SVG
// (viewBox 0 0 100 720, preserveAspectRatio="none") made of four paths:
//   1. metal body      fill: horizontal "metal" gradient, stroke #464e52
//   2. tint band       the colored frame around the label slot (silver when inactive)
//   3. highlight line  white 2 px stroke, alpha 0xB5
//   4. gloss           white fill, alpha 0x75, on the lower swell
// The SVG is 17 px wider than its rail so it overlaps the next blade, has a
// drop-shadow(5px 0 4px #00000075), and is mirrored (scaleX(-1)) on the right.
// Here the same paths are sampled and tessellated into ImDrawList triangles.
#pragma once

#include "imgui.h"
#include "Input/Gamepad.h"
#include "Ui/Draw.h"

namespace xbv::ui::blade {

// Per-blade palette, same fields as the reference's blade table
// (e.g. games = {#438924, light #c1eb8d, mid #85c64f, dark #23551a, ink #213914}).
struct Palette {
    ImU32 color, light, mid, dark, ink;
};

inline constexpr float kRail = 76.0f;      // sleek modern curved ribbon width
inline constexpr float kOverflow = 34.0f;  // smooth convex bow depth at mid-height

// Draws one modern curved blade ribbon in [slotX, slotX + kRail] x [y0, y1].
//   mirrored  right-hand stack (curves left toward page center)
//   pal       each blade always wears its own color (active is brighter/crisper)
//   active    true for the currently open blade
void Draw(ImDrawList* dl, float slotX, float y0, float y1, bool mirrored, const Palette& pal, bool active,
          ImFont* font, float fontSize, const char* label);

// Active page background: animated ambient light pools, flowing silk ribbons,
// faint orbital arcs, drifting bokeh motes, and inset side shadows.
// When `animated` is false, draws a clean static gradient + light pool.
void Page(ImDrawList* dl, const draw::Rect& r, const Palette& p, double time = 0.0, bool animated = true);

// Full-width bars in the reference's header/footer style, tinted with the palette.
void TopBar(ImDrawList* dl, const draw::Rect& r, const Palette& p);
void BottomBar(ImDrawList* dl, const draw::Rect& r, const Palette& p);

// Glossy white selection highlight used for the focused item (reference:
// linear-gradient(100deg, #ffffff90, #ffffff35 60%, #ffffff08) + 1 px rims).
void Selection(ImDrawList* dl, const draw::Rect& r, float rounding);

// Round face-button glyph with the reference's radial gradients
// (A green, B red, X blue, Y yellow). Returns the width used.
float FaceButton(ImDrawList* dl, ImFont* font, ImVec2 pos, float size, char button, float alpha = 1.0f);

// On-screen action = its gamepad glyph + a label. Never focusable: the glyph's
// button triggers it (docs/ui-design.md#gamepad-rules). `glyph` is "A"/"B"/"X"/"Y"
// (face button) or a chip label ("Menu", "View", "LT", ...). `primary` adds the
// glossy pill used for the main action of a page. Returns the width used.
float ActionButton(ImDrawList* dl, ImFont* glyphFont, ImFont* labelFont, float labelSize, ImVec2 pos, const char* glyph,
                   const char* label, ImU32 ink, bool primary = false, bool enabled = true);
float ActionButtonWidth(ImFont* glyphFont, ImFont* labelFont, float labelSize, const char* glyph, const char* label,
                        bool primary = false);

// Records which pad buttons were pressed this frame, so the matching on-screen
// glyphs/chips pulse briefly (press feedback). Call once per frame.
void NotePresses(const input::Actions& in, double now);

// Flat key-cap chip for LB / RB / LT / RT / Menu / View.
float Chip(ImDrawList* dl, ImFont* font, float fontSize, ImVec2 pos, const char* text, ImU32 textCol);

}  // namespace xbv::ui::blade
