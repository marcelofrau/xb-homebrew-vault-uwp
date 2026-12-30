#include "pch.h"
#include "Ui/Anim.h"

#include <cmath>

namespace xbv::ui::anim {

float CubicBezier(float x1, float y1, float x2, float y2, float t) {
    t = (std::clamp)(t, 0.0f, 1.0f);
    // Solve x(s) = t for s with a few Newton steps (bisection fallback), then return y(s).
    auto bx = [&](float s) { const float u = 1.0f - s; return 3 * u * u * s * x1 + 3 * u * s * s * x2 + s * s * s; };
    auto by = [&](float s) { const float u = 1.0f - s; return 3 * u * u * s * y1 + 3 * u * s * s * y2 + s * s * s; };
    auto dx = [&](float s) { const float u = 1.0f - s; return 3 * u * u * x1 + 6 * u * s * (x2 - x1) + 3 * s * s * (1.0f - x2); };
    float s = t;
    for (int i = 0; i < 6; ++i) {
        const float d = dx(s);
        if (std::fabs(d) < 1e-5f) break;
        s -= (bx(s) - t) / d;
        s = (std::clamp)(s, 0.0f, 1.0f);
    }
    if (std::fabs(bx(s) - t) > 1e-3f) {  // bisection
        float lo = 0.0f, hi = 1.0f;
        for (int i = 0; i < 24; ++i) {
            s = (lo + hi) * 0.5f;
            (bx(s) < t ? lo : hi) = s;
        }
    }
    return by(s);
}

float Damp(float current, float target, float rate, float dt) {
    return current + (target - current) * (1.0f - std::exp(-rate * dt));
}

void Tween::Set(float target, double now) {
    if (target == to && start >= 0.0) return;
    from = Value(now);
    to = target;
    start = now;
}

float Tween::Progress(double now) const {
    if (start < 0.0 || duration <= 0.0f) return 1.0f;
    const float t = static_cast<float>((now - start) / duration);
    return t >= 1.0f ? 1.0f : ease(t);
}

float Tween::Value(double now) const { return from + (to - from) * Progress(now); }

void Glide::To(const draw::Rect& t, float targetRounding, float dt, float rate) {
    if (!valid) return Snap(t, targetRounding);
    r.min.x = Damp(r.min.x, t.min.x, rate, dt);
    r.min.y = Damp(r.min.y, t.min.y, rate, dt);
    r.max.x = Damp(r.max.x, t.max.x, rate, dt);
    r.max.y = Damp(r.max.y, t.max.y, rate, dt);
    rounding = Damp(rounding, targetRounding, rate, dt);
}

void Glide::Snap(const draw::Rect& t, float targetRounding) {
    r = t;
    rounding = targetRounding;
    valid = true;
}

void Transform(ImDrawList* dl, int vtxStart, ImVec2 offset, float alpha, float scale, ImVec2 pivot) {
    if (vtxStart >= dl->VtxBuffer.Size) return;
    const bool doScale = std::fabs(scale - 1.0f) > 1e-4f;
    const bool doMove = offset.x != 0.0f || offset.y != 0.0f;
    const bool doAlpha = alpha < 0.999f;
    if (!doScale && !doMove && !doAlpha) return;
    const float a = (std::clamp)(alpha, 0.0f, 1.0f);
    for (int i = vtxStart; i < dl->VtxBuffer.Size; ++i) {
        ImDrawVert& v = dl->VtxBuffer[i];
        if (doScale) v.pos = ImVec2(pivot.x + (v.pos.x - pivot.x) * scale, pivot.y + (v.pos.y - pivot.y) * scale);
        if (doMove) v.pos = ImVec2(v.pos.x + offset.x, v.pos.y + offset.y);
        if (doAlpha) {
            const ImU32 va = (v.col >> IM_COL32_A_SHIFT) & 0xFF;
            v.col = (v.col & ~IM_COL32_A_MASK) | (static_cast<ImU32>(va * a + 0.5f) << IM_COL32_A_SHIFT);
        }
    }
}

}  // namespace xbv::ui::anim
