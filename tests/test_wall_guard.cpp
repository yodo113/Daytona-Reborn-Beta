// Cars pushed by other cars and the walls (src/runtime/wall_guard.h), on a
// straight road 20 wide between two walls, without the game or its data.

#include "runtime/wall_guard.h"

#include <cstdio>

using namespace rt::wall_guard;

namespace {
int failures = 0;
void check(bool ok, const char *what) {
    if (!ok) std::fprintf(stderr, "FAIL: %s\n", what), ++failures;
}
// the road runs along z; the walls are beyond x = -10 and x = 10
bool road(float x, float, float) { return x < -10 || x > 10; }
float deepest(const Place &p) {
    float d = 0;
    for (const float v : depths(road, p)) d = std::max(d, v);
    return d;
}
bool near(float a, float b, float by = 0.03f) { return std::abs(a - b) <= by; }
} // namespace

int main() {
    const float edge = 10 - kSide; // a car's centre as its side touches the wall
    { // far from the walls: untouched, to the bit
        Push a{0.31f, 0.02f}, b{-0.31f, -0.02f};
        check(!part(road, {0, 0, 0, 0}, a, {1.5f, 0, 0, 0}, b), "in the open: the arcade's own push");
        check(a.x == 0.31f && a.z == 0.02f && b.x == -0.31f && b.z == -0.02f, "in the open: not a bit changed");
    }
    { // against the wall: it stays there, the other takes all of the overlap
        const Place held{edge - 0.05f, 0, 0, 0}, pushing{edge - 1.5f, 0, 0, 0};
        Push a{0.2f, 0}, b{-0.2f, 0};
        check(part(road, held, a, pushing, b), "at the wall: the push is shared again");
        check(deepest({held.x + a.x, 0, held.z + a.z, 0}) < 0.05f, "at the wall: the car does not go in");
        check(near(a.x - b.x, 0.4f), "at the wall: the cars part as much as before");
        check(b.x < -0.3f, "at the wall: the pushing car gives way");
        Push c{-0.2f, 0}, d{0.2f, 0};
        check(part(road, pushing, c, held, d), "the same with the cars the other way round");
        check(near(c.x, b.x, 1e-4f) && near(d.x, a.x, 1e-4f), "the same result");
    }
    { // pushed for ten seconds
        Place held{edge - 0.3f, 0, 0, 0}, pushing{edge - 1.6f, 0, 0, 0};
        float worst = 0;
        for (int i = 0; i < 575; ++i) {
            pushing.x += 0.1f;
            const float over = 2 * kSide - (held.x - pushing.x);
            if (over > 0) {
                Push a{over / 2, 0}, b{-over / 2, 0};
                part(road, held, a, pushing, b);
                held.x += a.x, pushing.x += b.x;
            }
            worst = std::max(worst, deepest(held));
        }
        check(worst < 0.05f, "pushed for ten seconds: never in the wall");
    }
    { // a car already in the wall: no deeper, free to come out and to go on
        const Place in{edge + 0.4f, 0, 0, 0};
        check(share(road, in, {0.3f, 0}) < 0.1f, "in the wall: no deeper");
        check(share(road, in, {-0.3f, 0}) == 1, "in the wall: free to come out");
        check(share(road, in, {0, 1.2f}) == 1, "in the wall: free along it");
    }
    { // both walls and any heading
        for (int yaw = -32768; yaw < 32768; yaw += 1024)
            for (const float side : {-1.f, 1.f}) {
                Place p{side * 7, 0, 0, uint16_t(yaw)};
                const float f = share(road, p, {side * 5, 0});
                p.x += side * 5 * f;
                check(deepest(p) < 0.25f && f > 0, "any heading: stopped at the wall");
            }
    }
    { // another PC's car brought forward
        const Place said{edge - 0.2f, 0, 0, 0};
        const Push none = aside(road, said, {edge - 0.1f, 0, 20, 0});
        check(none.x == 0 && none.z == 0, "another PC's car on the road: left where it is");
        const Place shown{edge + 1.5f, 0, 20, 0};
        const Push d = aside(road, said, shown);
        check(near(d.x, -1.5f, 0.1f) && near(d.z, 0), "carried into the wall: brought back beside it, no slower");
        const Place far{30, 0, 20, 0};
        const Push nothing = aside(road, said, far);
        check(nothing.x == 0 && nothing.z == 0, "far off the road: left");
    }
    { // a computer car heading for the wall at a shallow angle, for ten seconds
        Place p{edge - 1.2f, 0, 0, uint16_t(-400)};
        float worst = 0;
        for (int i = 0; i < 575; ++i) {
            const float a = 400 * 3.14159265f / 32768.f;
            Place on{p.x + 1.1f * std::sin(a), 0, p.z + 1.1f * std::cos(a), p.yaw};
            const Push d = slide(road, on, 0).move;
            on.x += d.x, on.z += d.z;
            p = on;
            worst = std::max(worst, deepest(p));
        }
        check(worst < 0.05f && p.z > 600, "driving into the wall: slides along it, no slower");
    }
    { // a car spinning beside the wall, and one already in it
        Place p{edge - 0.1f, 0, 0, 0};
        float worst = 0;
        for (int i = 0; i < 575; ++i) {
            const Push d = slide(road, p, 0).move;
            p.x += d.x, p.z += d.z;
            worst = std::max(worst, deepest(p));
            p.yaw = uint16_t(p.yaw + 300);
        }
        check(worst < 0.05f, "turning beside the wall: kept out");
        Place in{edge + 1.5f, 0, 0, 0};
        const Push first = slide(road, in, 0).move;
        check(near(first.x, -kStride), "in the wall: out a little each frame");
        for (int i = 0; i < 4; ++i) in.x += slide(road, in, 0).move.x;
        check(deepest(in) < 0.05f, "in the wall: out after a few frames");
        // 30 degrees into the wall: turned along it
        for (const float side : {1.f, -1.f}) {
            Place q{side * 8, 0, 0, uint16_t(int16_t(-side * 5461))};
            for (int i = 0; i < 60; ++i) {
                const float a = float(int16_t(q.yaw)) * 3.14159265f / 32768.f;
                q.x -= 1.0f * std::sin(a), q.z += 1.0f * std::cos(a);
                const auto s = slide(road, q, 1);
                q.x += s.move.x, q.z += s.move.z, q.yaw = uint16_t(q.yaw + s.turn);
            }
            check(deepest(q) < 0.05f && std::abs(int16_t(q.yaw)) < 300, "nose in the wall: turned along it");
        }
    }
    { // held between another car and the wall
        const Place at{edge - 0.3f, 0, 0, 0}, off{edge - 3, 0, 0, 0};
        check(pinned(road, at, Place{at.x - 1.8f, 0, 0, 0}), "pushed against the wall: pinned");
        check(!pinned(road, at, Place{at.x + 1.8f, 0, 0, 0}), "pushed away from the wall: not pinned");
        check(!pinned(road, at, Place{at.x, 0, -4.5f, 0}), "hit from behind: not pinned");
        check(!pinned(road, off, Place{off.x - 1.8f, 0, 0, 0}), "pushed in the open: not pinned");
        check(!pinned(road, at, Place{at.x - 1.8f, 0, -9, 0}), "too far: not pinned");
    }
    if (failures) return 1;
    std::printf("test_wall_guard: ok\n");
    return 0;
}
