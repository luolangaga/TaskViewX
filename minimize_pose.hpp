#pragma once
#include <algorithm>
#include <cmath>
// Keep the persisted Genie ID so old profiles and shared settings remain compatible.
inline constexpr int genieStyle = 3;
constexpr bool useGenie(bool enabled, int style) { return enabled && style == genieStyle; }
// v runs from the trailing edge to the edge nearest the taskbar. Both edges
// use the same monotone mapping so adjacent strips share a rounded boundary.
struct Funnel {
    float top, bottom, bend, opacity;
    static float ease(float p) {
        p = std::clamp(p, 0.f, 1.f);
        return p * p * (3 - 2 * p);
    }
    explicit Funnel(float t)
        : top(ease((t - .22f) / .78f)), bottom(ease(t / .63f)), bend(ease(t / .48f)),
          opacity(1 - ease((t - .83f) / .17f)) {}
    float pinch(float v) const { return std::lerp(top, 1.f, bend * ease(v)); }
    float edge(float v, float begin, float end, float target) const {
        return std::lerp(std::lerp(begin, target, top), std::lerp(end, target, bottom), v);
    }
};
