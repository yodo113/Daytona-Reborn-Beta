#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace rt {
struct HudPoint {
    int x = -1, y = -1;
    bool operator==(const HudPoint &) const = default;
};
struct HudBounds { int x, y, w, h; };
struct HudLayout {
    enum Item { Times, Position, Map, Count };
    static constexpr int units = 10000;
    // Bounds in the arcade foreground plane, including space for longer lap times.
    static constexpr std::array<HudBounds, Count> bounds = {{
        {0, 0, 125, 130}, {343, 0, 153, 78}, {325, 178, 171, 180}
    }};
    std::array<HudPoint, Count> anchors{};
    bool operator==(const HudLayout &) const = default;
    bool custom() const {
        return std::any_of(anchors.begin(), anchors.end(), [](auto p) { return p.x >= 0 && p.y >= 0; });
    }
    HudPoint offset(int item, int margin, bool edges) const {
        const auto b = bounds[item];
        const auto p = anchors[item];
        if (p.x < 0 || p.y < 0)
            return {edges ? (item == Times ? -margin : margin) : 0, 0};
        return {int(std::lround((496 + 2 * margin - b.w) * (p.x / double(units)))) - margin - b.x,
                int(std::lround((384 - b.h) * (p.y / double(units)))) - b.y};
    }
};
} // namespace rt
