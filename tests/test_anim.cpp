#include "pch.h"
#include "TestRunner.h"
#include "Ui/Anim.h"

#include "imgui.h"

using namespace xbv::ui;
using namespace xbv::ui::anim;

TEST_CASE("Anim", "CubicBezier hits endpoints and triggers Newton and bisection paths") {
    CHECK_NEAR(CubicBezier(0.22f, 1.0f, 0.36f, 1.0f, -0.5f), 0.0f, 1e-4f);
    CHECK_NEAR(CubicBezier(0.22f, 1.0f, 0.36f, 1.0f, 0.0f), 0.0f, 1e-4f);
    CHECK_NEAR(CubicBezier(0.22f, 1.0f, 0.36f, 1.0f, 1.0f), 1.0f, 1e-4f);
    CHECK_NEAR(CubicBezier(0.22f, 1.0f, 0.36f, 1.0f, 1.5f), 1.0f, 1e-4f);

    const float mid = CubicBezier(0.22f, 1.0f, 0.36f, 1.0f, 0.5f);
    CHECK_TRUE(mid > 0.5f && mid < 1.0f);

    // Steep/zero-slope curve exercises bisection fallback.
    const float steep = CubicBezier(0.0f, 0.0f, 0.0f, 1.0f, 0.5f);
    CHECK_TRUE(steep > 0.0f && steep <= 1.0f);
}

TEST_CASE("Anim", "Damp, Tween, and Glide interpolate smoothly toward targets") {
    CHECK_NEAR(Damp(0.0f, 10.0f, 10.0f, 0.0f), 0.0f, 1e-5f);
    const float half = Damp(0.0f, 10.0f, 10.0f, 0.1f);
    CHECK_TRUE(half > 5.0f && half < 10.0f);

    Tween tw;
    tw.duration = 0.5f;
    CHECK_NEAR(tw.Progress(1.0), 1.0f, 1e-5f);  // before first Set
    tw.Set(100.0f, 1.0);
    CHECK_NEAR(tw.Value(1.0), 0.0f, 1e-3f);
    CHECK_TRUE(tw.Value(1.25) > 0.0f && tw.Value(1.25) < 100.0f);
    CHECK_NEAR(tw.Value(2.0), 100.0f, 1e-3f);
    // Calling Set again with same target is a no-op.
    tw.Set(100.0f, 2.0);
    CHECK_NEAR(tw.start, 1.0, 1e-5);

    Glide g;
    const draw::Rect r1{ImVec2(0, 0), ImVec2(100, 50)};
    const draw::Rect r2{ImVec2(200, 100), ImVec2(300, 150)};
    g.To(r1, 8.0f, 0.016f);  // first call snaps
    CHECK_TRUE(g.valid);
    CHECK_NEAR(g.r.min.x, 0.0f, 1e-4f);
    g.To(r2, 16.0f, 0.1f, 20.0f);
    CHECK_TRUE(g.r.min.x > 0.0f && g.r.min.x < 200.0f);
    CHECK_TRUE(g.rounding > 8.0f && g.rounding < 16.0f);
}

TEST_CASE("Anim", "Transform moves, scales, and fades ImDrawList vertices") {
    ImDrawList dl(nullptr);
    ImDrawVert v{};
    v.pos = ImVec2(10.0f, 20.0f);
    v.col = IM_COL32(255, 128, 64, 200);
    dl.VtxBuffer.push_back(v);

    // Out-of-range vtxStart and no-op transform leave vertices unchanged.
    Transform(&dl, 5, ImVec2(10, 10), 0.5f, 2.0f, ImVec2(0, 0));
    Transform(&dl, 0, ImVec2(0, 0), 1.0f, 1.0f, ImVec2(0, 0));
    CHECK_NEAR(dl.VtxBuffer[0].pos.x, 10.0f, 1e-4f);

    // Scale 2x around pivot (0,0), offset (+5, -4), alpha 0.5.
    Transform(&dl, 0, ImVec2(5.0f, -4.0f), 0.5f, 2.0f, ImVec2(0.0f, 0.0f));
    CHECK_NEAR(dl.VtxBuffer[0].pos.x, 25.0f, 1e-4f);
    CHECK_NEAR(dl.VtxBuffer[0].pos.y, 36.0f, 1e-4f);
    const int alpha = (dl.VtxBuffer[0].col >> IM_COL32_A_SHIFT) & 0xFF;
    CHECK_EQ(alpha, 100);
}
