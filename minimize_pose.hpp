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
