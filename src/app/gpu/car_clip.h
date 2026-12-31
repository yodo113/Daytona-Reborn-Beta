#pragma once
#include "runtime/geo.h"
#include <algorithm>

namespace app::car_clip {

constexpr float near_z = .1f;

// Sutherland-Hodgman against z = near_z; a quad gives at most five corners.
inline unsigned clip_near(rt::GeoVertex (&v)[8], unsigned count) {
    if (count>4) return 0;
    if (std::all_of(v, v + count, [](const auto &p) { return p.p[0] > near_z; })) return count;
    rt::GeoVertex out[8];
    unsigned n = 0;
    for (unsigned i = 0; i < count; ++i) {
        const auto &a = v[i], &b = v[(i + 1) % count];
        const bool ain = a.p[0] > near_z, bin = b.p[0] > near_z;
        if (ain) out[n++] = a;
        if (ain != bin) {
            const float t = (near_z - a.p[0]) / (b.p[0] - a.p[0]);
            auto &c = out[n++];
            c.x = a.x + (b.x - a.x) * t;
            c.y = a.y + (b.y - a.y) * t;
            c.ox = a.ox + (b.ox - a.ox) * t;
            c.oy = a.oy + (b.oy - a.oy) * t;
            c.oz = a.oz + (b.oz - a.oz) * t;
            c.p[0] = near_z;
            c.p[1] = a.p[1] + (b.p[1] - a.p[1]) * t;
            c.p[2] = a.p[2] + (b.p[2] - a.p[2]) * t;
        }
    }
    std::copy_n(out, n, v);
    return n;
}

} // namespace app::car_clip
