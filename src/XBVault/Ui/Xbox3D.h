// Low-poly 3D rotating Xbox Series X rendered directly onto an ImDrawList
// (inspired by gopher64's logo3d.cpp: perspective camera, painter's sort,
// directional + emerald rim lighting, concave glowing top vents).
#pragma once

#include "imgui.h"

namespace xbv::ui {

void DrawXboxSeriesX3D(ImDrawList* dl, ImVec2 center, float size, double time, ImU32 accentGlow);

}  // namespace xbv::ui
