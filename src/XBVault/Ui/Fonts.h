// Font set (all SIL OFL 1.1, licenses in Assets/Fonts/licenses/):
//   display / displayBold      Oxanium           titles, blade labels, buttons, tabs, badges
//   body / bodyBold            Barlow            descriptions and list text (reads well at 3 m)
//   condensed / condensedBold  Barlow Condensed  card details, author lines, URLs & paths
//   mono                       Share Tech Mono   versions, sizes, progress, "vault readouts"
// ImGui 1.92+ has a dynamic atlas, so every font renders crisply at any size.
#pragma once

#include "imgui.h"

#include <string>

namespace xbv::ui {

struct Fonts {
    ImFont* display = nullptr;
    ImFont* displayBold = nullptr;
    ImFont* body = nullptr;
    ImFont* bodyBold = nullptr;
    ImFont* condensed = nullptr;
    ImFont* condensedBold = nullptr;
    ImFont* mono = nullptr;
};

// `dir` is the folder holding the .ttf files (UTF-8). Missing files fall back to
// ImGui's built-in font so the app still starts.
Fonts LoadFonts(const std::string& dir, float baseSize);

}  // namespace xbv::ui
