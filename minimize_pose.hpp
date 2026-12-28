#pragma once
#include <algorithm>
#include <cmath>
struct MinimizePose {
    float x, y, scale, opacity;
};
inline MinimizePose minimizePose(int style, float t) {
    t = std::clamp(t, 0.f, 1.f);
    float u = t * t * (3 - 2 * t);
    if (style == 2)
        return {0, 0, 1 - .135f * u, 1 - u};
    float x = style == 1 ? u : 1 - (1 - t) * (1 - t) * (1 - t);
    return {x, u, 1 - .957f * u, std::min(1.f, (1 - t) * 3.5f)};
}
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
