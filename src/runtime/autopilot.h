#pragma once

// A driver for test runs (and, later, a base for AI players): it reads the
// cars' positions from work RAM and gives ordinary board inputs (wheel,
// pedals), nothing written to the game. No track model: it follows the trail
// left by an opponent that started ahead (the race's own racing line), kept
// as one lap once that car comes back to where the trail began.
//
// Revision A work RAM (found by tracing runs, 09/12/2026): the player's car
// at 0x505180, the 39 opponents from 0x505480, 0x300 bytes each; floats x at
// +0x1c, height +0x20, z at +0x24, the velocity per frame (x, z) at +0xa8,
// +0xb0.

#include "runtime/m2_board.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

namespace rt {

class Autopilot {
public:
    struct Tuning {
        float lookahead = 14.f;      // units ahead on the trail at rest
        float lookahead_speed = 6.f; // more per unit of speed (units per frame; ~1.4 at full speed)
        float steer_gain = 2.f;      // ADC steps per degree off the target
        float brake_angle = 0.6f;    // radians the trail turns ahead: lift; twice that: brake
        float brake_speed = 0.9f;    // ... only above this speed
        float gain_speed = 0.f;      // the gain divided by 1 + this x speed (less wheel when fast)
        bool facing = false;         // steer from the car's facing (+0x1c6) rather than its velocity
        float ram = 0.f;             // tests only: leave the trail to push cars nearer than this sideways, toward the wall
        int steer_sign = -1;         // the wheel below 0x80 turns the car counter-clockwise (x, z)
    };

    static constexpr uint32_t player = 0x505180, first_opponent = 0x505480, stride = 0x300;
    static constexpr unsigned max_opponents = 39; // 0x505480..0x50c680 (the player's car stops without throttle)

    Autopilot() {}
    explicit Autopilot(Tuning tuning) : t_(tuning) {}

    template <class Board> Inputs drive(Board &board) {
        Inputs in{};
        const Vec p = position(board, player);
        const Vec v = {fl(board, player + 0xa8), fl(board, player + 0xb0)};
        const float speed = std::hypot(v.x, v.z);
        if (t_.facing) {
            const float yaw = float(int16_t(board.read_byte(player + 0x1c6) | (board.read_byte(player + 0x1c7) << 8))) *
                              (6.2831853f / 65536.f) + 1.5707963f;
            heading_ = {std::cos(yaw), std::sin(yaw)};
        } else if (speed > 0.05f) heading_ = {v.x / speed, v.z / speed};
        follow(board, p);
        in.accel = 0xe0;
        if (trail_.size() < 8) return in;
        // nearest trail point, searched near the last one (the trail is a loop
        // once closed, so the search wraps)
        const size_t n = trail_.size();
        auto dist2 = [&](size_t i) { const Vec d = trail_[i % n] - p; return d.x * d.x + d.z * d.z; };
        if (!nearest_) {
            size_t best = 0;
            for (size_t i = 1; i < n; ++i) if (dist2(i) < dist2(best)) best = i;
            nearest_ = best;
        } else {
            size_t best = *nearest_;
            const size_t span = closed_ ? std::min<size_t>(n, 200) : n - best;
            for (size_t k = 0; k < span; ++k) {
                const size_t i = closed_ ? (*nearest_ + k) % n : *nearest_ + k;
                if (i >= n) break;
                if (dist2(i) < dist2(best)) best = i;
            }
            nearest_ = best;
        }
        // the target: lookahead units along the trail (pure pursuit)
        const size_t at = along(*nearest_, t_.lookahead + t_.lookahead_speed * speed);
        Vec to = trail_[at] - p;
        if (t_.ram > 0 && speed > 0.3f) {
            const Vec right = {-heading_.z, heading_.x};
            float best = t_.ram;
            for (unsigned k = 0; k < max_opponents; ++k) {
                const Vec c = position(board, first_opponent + k * stride);
                if (!sane(c)) continue;
                const Vec d = c - p;
                const float ahead = d.x * heading_.x + d.z * heading_.z, side = d.x * right.x + d.z * right.z;
                const float far = std::hypot(ahead, side);
                if (ahead < -2.5f || far >= best || std::fabs(side) > 10) continue;
                best = far;
                // come up beside it first, then lean on it from there
                const float beside = std::fabs(ahead) < 4 ? side : side - (side > 0 ? 2.2f : -2.2f);
                const float reach = std::max(ahead + 6.f, 10.f);
                to = {heading_.x * reach + right.x * beside, heading_.z * reach + right.z * beside};
            }
        }
        const float angle = std::atan2(heading_.x * to.z - heading_.z * to.x, heading_.x * to.x + heading_.z * to.z);
        last_angle_ = angle;
        const float steer = 128.f + float(t_.steer_sign) * angle * (180.f / 3.14159265f) * t_.steer_gain /
                            (1.f + t_.gain_speed * speed);
        in.steer = uint8_t(std::clamp(steer, 32.f, 224.f));
        // the bend ahead: how far the trail turns over the next stretch; lift
        // (then brake) before a sharp one at speed, as a driver would
        const size_t near_a = along(*nearest_, 6.f), far_a = along(near_a, 30.f + 45.f * speed);
        const Vec d0 = trail_[std::min(near_a + 1, n - 1) % n] - trail_[near_a];
        const Vec d1 = trail_[(far_a + 1) % n] - trail_[far_a];
        const float bend = std::fabs(std::atan2(d0.x * d1.z - d0.z * d1.x, d0.x * d1.x + d0.z * d1.z));
        last_bend_ = bend;
        if (speed > t_.brake_speed && (bend > t_.brake_angle || std::fabs(angle) > 0.5f)) {
            in.accel = 0x20;
            if (bend > 2 * t_.brake_angle) in.brake = 0xe0;
        }
        return in;
    }

    bool trail_closed() const { return closed_; }
    size_t trail_size() const { return trail_.size(); }
    float last_angle() const { return last_angle_; }
    float last_bend() const { return last_bend_; }

private:
    struct Vec {
        float x = 0, z = 0;
        Vec operator-(const Vec &o) const { return {x - o.x, z - o.z}; }
    };
    template <class Board> static float fl(Board &board, uint32_t a) {
        return std::bit_cast<float>(board.read_dword(a));
    }
    template <class Board> static Vec position(Board &board, uint32_t car) {
        return {fl(board, car + 0x1c), fl(board, car + 0x24)};
    }
    static bool sane(Vec v) { return std::isfinite(v.x) && std::isfinite(v.z) && std::fabs(v.x) < 1e5f && std::fabs(v.z) < 1e5f; }

    // The leader of the trail: the opponent nearest ahead of the player at
    // the first frame its cars have moved. Its path is recorded until it
    // comes back near the first point (one lap), then the trail is closed.
    template <class Board> void follow(Board &board, Vec p) {
        if (closed_) return;
        if (!leader_) {
            if (heading_.x == 0 && heading_.z == 0) return;
            float best = 1e9f;
            for (unsigned k = 0; k < max_opponents; ++k) {
                const uint32_t car = first_opponent + k * stride;
                const Vec c = position(board, car);
                if (!sane(c)) continue;
                const Vec d = c - p;
                const float ahead = d.x * heading_.x + d.z * heading_.z, d2 = d.x * d.x + d.z * d.z;
                if (ahead > 2 && d2 < best && d2 > 1) best = d2, leader_ = car;
            }
            if (!leader_) return;
            trail_.push_back(p); // from the player's own place on the grid
        }
        const Vec c = position(board, *leader_);
        if (!sane(c)) return;
        const Vec last = trail_.back() - c;
        if (last.x * last.x + last.z * last.z < 16) return; // a point every 4 units
        if (trail_.size() > 200) {
            const Vec first = trail_.front() - c;
            if (first.x * first.x + first.z * first.z < 64) { closed_ = true; return; }
        }
        trail_.push_back(c);
    }

    Tuning t_;
    std::vector<Vec> trail_;
    std::optional<uint32_t> leader_;
    std::optional<size_t> nearest_;
    bool closed_ = false;
    Vec heading_{};
    float last_angle_ = 0, last_bend_ = 0;

    // the trail index `distance` units after `from` (stops at the open end)
    size_t along(size_t from, float distance) const {
        const size_t n = trail_.size();
        float done = 0;
        size_t i = from;
        while (done < distance) {
            const size_t j = i + 1;
            if (j >= n && !closed_) break;
            const Vec a = trail_[i % n], b = trail_[j % n];
            done += std::hypot(b.x - a.x, b.z - a.z);
            i = j % n;
            if (i == from) break;
        }
        return i;
    }
};

} // namespace rt
