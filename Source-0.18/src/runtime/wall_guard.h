// Cars pushed by other cars stay out of the walls.
//
// Revision A parts two touching cars by moving each of them half of the
// overlap (0x150d4 and 0x151ac), then lets a knock carry them on for a few
// frames (0x158f8, 0x159d0). It never looks at the ground there: a car that
// rubs a wall while another pushes it goes into that wall. Only the player's
// own car is checked against the walls (0x16574), on the next frame, and that
// turns the car, it does not move it back; a computer car never is.
//
// Here a push stops where it would take a corner of the car (deeper) into a
// wall, and the car that pushes takes what is left of it. Cars away from the
// walls move exactly as before, to the bit.
//
// Pure geometry, with no game data: `wall(x, y, z)` says whether a point of
// the plane is off the drivable ground.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace rt::wall_guard {

struct Push { float x = 0, z = 0; };
struct Place { float x = 0, y = 0, z = 0; uint16_t yaw = 0; };

// The body's corners, from the program's own table (0x230d24).
inline constexpr float kSide = 0.8525f, kEnd = 2.4375f;
// Touching is not being in the wall. A fixed margin, never added to where the
// car already is: a car pushed frame after frame must not creep in.
inline constexpr float kTouch = 0.01f, kNoise = 1e-4f;

struct Turn {
    float c, s;
    explicit Turn(uint16_t yaw) {
        const float a = float(int16_t(yaw)) * 3.14159265f / 32768.f;
        c = std::cos(a), s = std::sin(a);
    }
};

// How far a corner is into a wall: the way back from it towards the car's
// centre until the ground is drivable again. 0: outside.
template <class Wall> float depth(Wall &&wall, const Place &p, const Turn &t, int corner) {
    const float ox = corner & 1 ? kSide : -kSide, oz = corner & 2 ? -kEnd : kEnd;
    const float x = p.x + ox * t.c - oz * t.s, z = p.z + ox * t.s + oz * t.c;
    if (!wall(x, p.y, z)) return 0;
    const float length = std::hypot(p.x - x, p.z - z);
    float in = 0, out = 1;
    constexpr int kSteps = 8;
    for (int i = 1; i <= kSteps; ++i) {
        const float f = float(i) / kSteps;
        if (!wall(x + (p.x - x) * f, p.y, z + (p.z - z) * f)) { out = f; break; }
        in = f;
    }
    if (in == 1) return length; // the centre too
    for (int i = 0; i < 6; ++i) {
        const float f = (in + out) / 2;
        (wall(x + (p.x - x) * f, p.y, z + (p.z - z) * f) ? in : out) = f;
    }
    return out * length;
}

template <class Wall> std::array<float, 4> depths(Wall &&wall, const Place &p) {
    const Turn t(p.yaw);
    std::array<float, 4> d;
    for (int i = 0; i < 4; ++i) d[size_t(i)] = depth(wall, p, t, i);
    return d;
}

template <class Wall> bool deeper(Wall &&wall, const Place &p, const std::array<float, 4> &than) {
    const Turn t(p.yaw);
    for (int i = 0; i < 4; ++i)
        if (depth(wall, p, t, i) > std::max(than[size_t(i)], kTouch) + kNoise) return true;
    return false;
}

// The share of a push the car can take: 1 is all of it.
template <class Wall> float share(Wall &&wall, const Place &p, Push d) {
    if (d.x == 0 && d.z == 0) return 1;
    const auto moved = [&](float f) { return Place{p.x + d.x * f, p.y, p.z + d.z * f, p.yaw}; };
    const auto before = depths(wall, p);
    if (!deeper(wall, moved(1), before)) return 1;
    float ok = 0, bad = 1;
    for (int i = 0; i < 6; ++i) {
        const float f = (ok + bad) / 2;
        (deeper(wall, moved(f), before) ? bad : ok) = f;
    }
    return ok;
}

// Two cars being parted. False: nothing to change.
template <class Wall> bool part(Wall &&wall, const Place &a, Push &da, const Place &b, Push &db) {
    const float fa = share(wall, a, da), fb = share(wall, b, db);
    if (fa == 1 && fb == 1) return false;
    const Push ra{da.x * (1 - fa), da.z * (1 - fa)}, rb{db.x * (1 - fb), db.z * (1 - fb)};
    da = {da.x * fa, da.z * fa}, db = {db.x * fb, db.z * fb};
    // what one could not take, the other takes the opposite way, as far as its
    // own side is free (both held: the cars stay as close as they are)
    const auto hand_over = [&](const Place &p, Push &d, Push rest) {
        const Push more{-rest.x, -rest.z};
        const float f = share(wall, {p.x + d.x, p.y, p.z + d.z, p.yaw}, more);
        d.x += more.x * f, d.z += more.z * f;
    };
    if (fa < 1 && fb == 1) hand_over(b, db, ra);
    else if (fb < 1 && fa == 1) hand_over(a, da, rb);
    return true;
}

// The nearest place to the side of the car where no corner is deeper than
// `limit`: how far, to its right (> 0) or left, 0 if there is none near.
inline constexpr float kWidest = 4;
template <class Wall> float beside(Wall &&wall, const Place &p, const std::array<float, 4> &limit) {
    const Turn t(p.yaw);
    const auto at = [&](float w) { return Place{p.x + w * t.c, p.y, p.z + w * t.s, p.yaw}; };
    constexpr float kStep = 0.25f;
    for (float w = kStep; w <= kWidest; w += kStep)
        for (const float sign : {1.f, -1.f}) {
            if (deeper(wall, at(sign * w), limit)) continue;
            float ok = w, bad = w - kStep;
            for (int i = 0; i < 6; ++i) {
                const float f = (ok + bad) / 2;
                (deeper(wall, at(sign * f), limit) ? bad : ok) = f;
            }
            return sign * ok;
        }
    return 0;
}

// Another PC's car, brought forward from its last word (NetCabinet): on a
// bend that can carry it into a wall the real car follows. The nearest place
// to the side where it is no deeper than its own PC said it was.
template <class Wall> Push aside(Wall &&wall, const Place &said, const Place &shown) {
    if (!deeper(wall, shown, {})) return {}; // clear of the walls: the usual case
    const auto before = depths(wall, said);
    const float allowed = *std::max_element(before.begin(), before.end());
    const std::array<float, 4> limit{allowed, allowed, allowed, allowed};
    if (!deeper(wall, shown, limit)) return {};
    const Turn t(shown.yaw);
    const float w = beside(wall, shown, limit);
    return {w * t.c, w * t.s};
}

// A computer car's own step (0x11780, 0x11934). Off its line after a contact,
// or thrown into a slide, it can drive or turn into the wall: it slides along
// it instead, and one that is in comes back out, a little each frame. Nose
// against the wall it also turns along it: the program steers a car that
// touches a wall slowly (0x115e4), too slowly for a bend.
inline constexpr float kStride = 0.5f, kTurn = 400; // 65536 a turn
struct Slide { Push move; int16_t turn = 0; };
template <class Wall> Slide slide(Wall &&wall, const Place &p, float speed) {
    if (!deeper(wall, p, {})) return {};
    const Turn t(p.yaw);
    const float w = std::clamp(beside(wall, p, {}), -kStride, kStride);
    const bool nose = std::max(depth(wall, p, t, 0), depth(wall, p, t, 1)) >= std::max(depth(wall, p, t, 2), depth(wall, p, t, 3));
    const float along = nose && speed > 0.1f ? std::clamp(-w / speed * 32768.f / 3.14159265f, -kTurn, kTurn) : 0;
    return {{w * t.c, w * t.s}, int16_t(along)};
}

// Is this car held between the one that pushes it and a wall? Its corners
// would be in the wall a little further away from `by`, across its own body.
inline constexpr float kPinned = 1.0f, kReach = 6.0f, kAcross = 3.0f;
template <class Wall> bool pinned(Wall &&wall, const Place &p, const Place &by) {
    const float dx = p.x - by.x, dz = p.z - by.z;
    if (!(std::hypot(dx, dz) < kReach)) return false;
    const Turn t(p.yaw);
    const float across = dx * t.c + dz * t.s;
    if (std::fabs(across) < 0.3f || std::fabs(across) > kAcross) return false; // in line, or not touching
    const float w = across > 0 ? kPinned : -kPinned;
    return deeper(wall, Place{p.x + w * t.c, p.y, p.z + w * t.s, p.yaw}, {});
}

} // namespace rt::wall_guard
