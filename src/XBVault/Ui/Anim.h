// Small animation toolkit for the immediate-mode shell.
//   - EaseBlade: cubic-bezier(.22,.68,.2,1), the reference's blade slide curve
//   - Tween: time-based value animation (blade slide, page enter)
//   - Damp / Glide: frame-rate independent smoothing (focus highlight, hover, progress)
//   - Transform: moves / fades / scales vertices already emitted into a draw list,
//     which is how whole pages or single tiles are animated without re-layout.
#pragma once

#include "Ui/Draw.h"

namespace xbv::ui::anim {

// cubic-bezier(x1, y1, x2, y2) evaluated at progress t in [0, 1].
float CubicBezier(float x1, float y1, float x2, float y2, float t);
inline float EaseBlade(float t) { return CubicBezier(0.22f, 0.68f, 0.2f, 1.0f, t); }  // reference: 420 ms blade slide
inline float EaseOut(float t) { return CubicBezier(0.0f, 0.0f, 0.2f, 1.0f, t); }      // CSS ease-out-ish

// Exponential approach: `rate` ~ 1/time-constant in seconds.
float Damp(float current, float target, float rate, float dt);

struct Tween {
    float from = 0.0f, to = 0.0f;
    double start = -1.0;
    float duration = 0.42f;
    float (*ease)(float) = &EaseBlade;

    void Snap(float v) { from = to = v; start = -1.0; }
    void Set(float target, double now);
    float Value(double now) const;
    float Progress(double now) const;  // 0..1 eased
    bool Running(double now) const { return start >= 0.0 && now - start < duration; }
};

// A rectangle that glides toward its target (the focus highlight).
struct Glide {
    draw::Rect r{};
    float rounding = 12.0f;
    bool valid = false;
    void To(const draw::Rect& target, float targetRounding, float dt, float rate = 20.0f);
    void Snap(const draw::Rect& target, float targetRounding);
};

// Applies to vertices [vtxStart, end): scale about `pivot`, then translate, then alpha multiply.
void Transform(ImDrawList* dl, int vtxStart, ImVec2 offset, float alpha, float scale = 1.0f, ImVec2 pivot = ImVec2(0, 0));

}  // namespace xbv::ui::anim
