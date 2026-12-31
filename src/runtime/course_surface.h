#pragma once

#include "runtime/geo.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <span>

namespace rt {

// RAM reflections are independent emissions, not additional chassis.
// Keep their original identities for interpolation and the shadow pass.
inline uint32_t course_glint_body(const GeoPoly &p) {
    if (p.mobile_key.part || (p.object_oba != 0x91 && p.object_oba != 0x10a)) return 0;
    if (!((p.texheader[0] == 0x4409 && p.texheader[2] == 0x1b98) ||
          (p.texheader[0] == 0x47c9 && p.texheader[2] == 0x0c0c && p.texheader[3] == 0x4680))) return 0;
    return p.object_oba == 0x91 ? 0x8808u : 0x8c00u;
}

// The converted AI lanes and the drawn banked road use different samples.
// Revision A places an opponent's model origin at tyre level. Fit a rigid
// pose to the road under the axles, without moving the simulated vehicle.
inline void finish_course_scene(std::span<GeoPoly> scene, std::span<GeoPoly> casters) {
    if (Geo::scenery_course() < 3 || scene.empty()) return;
    struct Point {
        float x, y, z;
        Point operator+(Point b) const { return {x+b.x, y+b.y, z+b.z}; }
        Point operator-(Point b) const { return {x-b.x, y-b.y, z-b.z}; }
        Point operator*(float f) const { return {f*x, f*y, f*z}; }
        Point cross(Point b) const { return {y*b.z-z*b.y, z*b.x-x*b.z, x*b.y-y*b.x}; }
    };
    // Rev A tread edges at .487 and .875, axle centres at -1.396 and +1.411.
    constexpr float side = .681f, axle = 1.4035f;
    struct Support {
        // A gap of one is outside the capture range and marks a missing hit.
        float gaps[5]{1.f,1.f,1.f,1.f,1.f};
        bool complete() const {
            return std::all_of(gaps, gaps+5, [](float g) { return std::abs(g) < 1.f; });
        }
        float mean() const { return (gaps[1]+gaps[2]+gaps[3]+gaps[4])*.25f; }
        float warp() const {
            const auto &[gap, rl, rr, fl, fr] = gaps;
            return std::max(std::abs(rl+fr-rr-fl)*.25f, std::abs(mean()-gap));
        }
    };
    struct Foot {
        const GeoPoly *body = nullptr;
        float pose[12]{};
        uint32_t generation = 0;
        Point origin{}, right{}, up{}, forward{};
        Point samples[5]{};
        Support nearest{}, road{};
        float drop = 0.f, inv = 0.f;
        Point spin{};
        Point rotate(Point v) const {
            const Point d = spin.cross(v);
            return v + d + spin.cross(d)*inv;
        }
    };
    std::array<Foot, MobileIdentity::slot_count> feet{};
    std::array<Foot *, MobileIdentity::slot_count> active{};
    unsigned count = 0;
    for (auto &p : scene) {
        // A pale solid line stays readable against the dark sides of a tunnel.
        if (p.object_oba == Geo::course_outline) {
            p.local_solid_palette = 0x7f98;
            p.luma = 192;
        }
        const auto key = p.mobile_key;
        if (!is_opponent_body_part(key.part)) continue;
        const auto i = MobileIdentity::slot_index(key.slot);
        if (!i || feet[*i].body) continue;
        const auto m = p.object_matrix;
        if (!(m[4] > .70f && m[11] > 1.f && m[11] < 135.f)) continue;
        auto &f = feet[*i];
        f.body = &p;
        std::copy_n(m, 12, f.pose);
        f.generation = key.generation;
        f.right = {m[0],m[1],m[2]};
        f.up = {m[3],m[4],m[5]};
        f.forward = {m[6],m[7],m[8]};
        f.samples[0] = f.origin = {m[9],m[10],m[11]};
        for (int n = 0; n < 4; ++n)
            f.samples[1+n] = f.origin + f.right*(n&1 ? side : -side) + f.forward*(n&2 ? axle : -axle);
        active[count++] = &f;
    }
    if (!count) return;

    for (const auto &p : scene) {
        // Only scenery inside the converter's reserved polygon block.
        if (p.object_oba <= Geo::course_outline || p.object_oba >= 0xc00000u || p.num_vertices < 3 ||
            p.mobile_key.part || !(p.object_focus_x > 0 && p.object_focus_y > 0)) continue;
        if (std::all_of(p.v, p.v+p.num_vertices, [](const auto &v) { return v.p[0] >= 137.f; })) continue;
        auto point = [&](int k) {
            return Point{p.v[k].x / p.object_focus_x, p.v[k].y / p.object_focus_y, p.v[k].p[0]};
        };
        const Point a = point(0);
        Point b = point(1);
        for (int k = 2; k < p.num_vertices; ++k) {
            const Point c = point(k);
            const float x1 = b.x-a.x, y1 = b.y-a.y, z1 = b.z-a.z;
            const float x2 = c.x-a.x, y2 = c.y-a.y, z2 = c.z-a.z;
            b = c;
            const float det = x1*z2 - z1*x2;
            if (std::abs(det) < .00001f) continue;
            const float nx = z1*y2 - y1*z2, nz = y1*x2 - x1*y2;
            const float n2 = nx*nx + det*det + nz*nz;
            if (det*det < .36f*n2) continue;
            // An elevated strip can cross the pivot and one tyre on National
            // Park. Keep a second set of hits on faces whose shortest altitude
            // in plan view spans at least the distance between the two tyres.
            const float longest2 = std::max({x1*x1+z1*z1, x2*x2+z2*z2,
                                             (x1-x2)*(x1-x2)+(z1-z2)*(z1-z2)});
            const bool broad = det*det >= 4*side*side*longest2;
            const float min_x = std::min({0.f,x1,x2})-2.f, max_x = std::max({0.f,x1,x2})+2.f;
            const float min_z = std::min({0.f,z1,z2})-2.f, max_z = std::max({0.f,z1,z2})+2.f;
            for (unsigned j = 0; j < count; ++j) {
                Foot &foot = *active[j];
                const auto m = foot.pose;
                const float x = m[9]-a.x, z = m[11]-a.z;
                if (x<min_x || x>max_x || z<min_z || z>max_z) continue;
                // Ignore walls, tilted wrecks and surfaces on another level.
                const float dot = nx*m[3] + det*m[4] + nz*m[5];
                if (dot*dot < .84f*n2) continue;
                for (int s = 0; s < 5; ++s) {
                    const Point q = foot.samples[s]-a;
                    const float u = (q.x*z2 - q.z*x2) / det;
                    if (!(u >= 0 && u <= 1)) continue;
                    const float v = (q.z*x1 - q.x*z1) / det;
                    if (!(v >= 0 && u+v <= 1)) continue;
                    const float gap = q.y - (u*y1 + v*y2);
                    if (std::abs(gap) < std::abs(foot.nearest.gaps[s])) foot.nearest.gaps[s] = gap;
                    if (broad && std::abs(gap) < std::abs(foot.road.gaps[s])) foot.road.gaps[s] = gap;
                }
            }
        }
    }

    // Opposite pairs give road pitch and bank. A disagreement between the
    // diagonals suggests an edge or a kerb. Fall back to the pivot there.
    for (unsigned j = 0; j < count; ++j) {
        auto &foot = *active[j];
        const bool axle_fit = foot.origin.z >= 4.f;
        const bool use_road = axle_fit && foot.road.complete() && foot.road.warp() < .05f;
        const auto &support = use_road ? foot.road : foot.nearest;
        const auto &[gap, rl, rr, fl, fr] = support.gaps;
        const float mean = support.mean();
        const float warp = support.warp();
        const float confidence = !axle_fit || !support.complete() ? 0.f :
                                 std::clamp((.1f-warp)/.08f, 0.f, 1.f) *
                                 std::clamp((foot.origin.z-4.f)*.5f, 0.f, 1.f);
        // On steep converted banks even an upright car can be almost a unit
        // above the rendered road. Extend the fit only for four agreeing hits.
        const float extent = std::max({std::abs(gap), std::abs(rl), std::abs(rr),
                                       std::abs(fl), std::abs(fr)});
        const float pivot_fade = std::clamp((.84f - std::abs(gap)) / .22f, 0.f, 1.f);
        const float road_fade = std::clamp((1.f - extent) / .1f, 0.f, 1.f);
        const float fade = std::max(pivot_fade, confidence*road_fade) *
                           std::clamp((135.f - foot.origin.z) / 35.f, 0.f, 1.f);
        if (fade == 0) continue;
        foot.drop = (gap - std::clamp(gap, -.045f, .018f)) * fade;
        if (confidence == 0) continue;
        const float drop = mean - std::clamp(mean, -.014f, .003f);
        foot.drop += confidence*(fade*drop-foot.drop);
        const float bank = (rr+fr-rl-fl)/(4*side), pitch = (fl+fr-rl-rr)/(4*axle);
        const float slope = std::sqrt(bank*bank+pitch*pitch);
        if (slope < .003f || slope > .23f) continue;
        // Rotate around the chassis centre, using the shortest rotation
        // from the car's up axis to the fitted normal. Never shear a wheel.
        const float weight = fade*confidence*foot.up.y*std::clamp((.23f-slope)/.10f, 0.f, 1.f);
        const float cosine = 1.f/std::sqrt(1.f+weight*weight*slope*slope);
        foot.spin = foot.up.cross(foot.right*bank + foot.forward*pitch)*(weight*cosine);
        foot.inv = 1.f/(1.f+cosine);
    }
    // Compare the pose saved before any adjustment. The body can come
    // before or after its reflection in the draw list. Never borrow another
    // car's pose at an overlap or from a different view.
    unsigned seen = 0, bound = 0, shifted = 0;
    auto owner = [&](const GeoPoly &p) -> const Foot * {
        if (p.mobile_key.part) {
            const auto i = MobileIdentity::slot_index(p.mobile_key.slot);
            if (!i || !feet[*i].body || feet[*i].generation != p.mobile_key.generation) return nullptr;
            return &feet[*i];
        }
        const auto part = course_glint_body(p);
        if (!part) return nullptr;
        ++seen;
        const Foot *match = nullptr;
        for (unsigned j = 0; j < count; ++j) {
            const auto &f = *active[j];
            const auto &b = *f.body;
            if (part != b.mobile_key.part || b.window != p.window ||
                b.object_focus_x != p.object_focus_x || b.object_focus_y != p.object_focus_y ||
                !std::equal(b.center, b.center + 2, p.center) ||
                !std::equal(b.viewport, b.viewport + 4, p.viewport) ||
                !std::equal(f.pose, f.pose + 12, p.object_matrix,
                            [](float a, float v) { return std::abs(a-v) <= 1.e-4f; })) continue;
            if (match) return nullptr;
            match = &f;
        }
        if (match) {
            ++bound;
            if (match->inv || match->drop != 0.f) ++shifted;
        }
        return match;
    };
    auto shift = [&](std::span<GeoPoly> polys) {
        for (auto &p : polys) {
            const Foot *fit = owner(p);
            if (!fit) continue;
            const auto &f = *fit;
            if (!f.inv) {
                if (f.drop == 0.f) continue;
                p.object_matrix[10] -= f.drop;
                for (int k = 0; k < p.num_vertices; ++k) p.v[k].y -= f.drop * p.object_focus_y;
                continue;
            }
            if (!(p.object_focus_x > 0 && p.object_focus_y > 0)) continue;
            auto move = [&](Point q) { return f.origin + f.rotate(q-f.origin) - Point{0,f.drop,0}; };
            for (int axis = 0; axis < 12; axis+=3) {
                float *m = p.object_matrix+axis;
                const Point q{m[0],m[1],m[2]};
                const Point r = axis == 9 ? move(q) : f.rotate(q);
                m[0]=r.x; m[1]=r.y; m[2]=r.z;
            }
            for (int k = 0; k < p.num_vertices; ++k) {
                auto &v = p.v[k];
                const Point q = move({v.x/p.object_focus_x, v.y/p.object_focus_y, v.p[0]});
                v.x = q.x*p.object_focus_x;
                v.y = q.y*p.object_focus_y;
                v.p[0] = q.z;
            }
        }
    };
    shift(scene);
    shift(casters);
    static std::FILE *trace = []() -> std::FILE * {
        const auto path = std::getenv("RUA_DC_CONTACT_REPORT");
        return path && *path ? std::fopen(path, "w") : nullptr;
    }();
    if (trace) std::fprintf(trace, "%u,%u,%u,%u\n", count, seen, bound, shifted);
}

} // namespace rt
