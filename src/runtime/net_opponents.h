// The computer cars of a network race are the host's (NetCabinet): the host
// says where each one is, and a guest pulls its own program's copies onto
// them. Both programs move these cars by the same rules from the same start,
// so the copies only need a light, steady correction.
//
// A state is late by the network's delay: it is compared with where this
// cabinet's copy was at that same tick, and the difference is applied to
// where the copy is now. Only the cars' data is written, between two frames.
#pragma once

#include "runtime/net_cabinet.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace rt {

class NetOpponents {
public:
    // After each frame of a network race, on every cabinet.
    template <class Board> void after_frame(Board &board, NetCabinet &net) {
        if (net.phase() != NetCabinet::Phase::Race) {
            net.own_rank.fill(-1);
            for (auto &k : past_) k.tick = -1;
            return;
        }
        Keys &now = past_[size_t(net.tick()) % past_.size()];
        read(board, now);
        now.tick = net.tick();
        // ranks for the program's own catching up: the copies have nothing to
        // catch up with (two ticks pass before it reads them)
        const Keys &before = past_[size_t(net.tick() + int64_t(past_.size()) - 2) % past_.size()];
        for (int id = 0; id < kCars; ++id) {
            const Car &c = now.car[size_t(id)];
            if (!c.here) { net.own_rank[size_t(id)] = -1; continue; }
            int ahead = 0;
            if (before.tick == now.tick - 2 && before.car[size_t(id)].here) ahead = turn(c.rank - before.car[size_t(id)].rank, c.lap_ranks);
            net.own_rank[size_t(id)] = wrap(c.rank + (ahead > 0 && ahead <= 4 * kNode ? ahead : 0), c.lap_ranks);
        }
        if (net.seat() == 1) {
            if (!net.opponents_out)
                net.opponents_out = [this](std::vector<uint8_t> &m) { pack(m); };
            latest_ = now.tick;
            return;
        }
        if (net.opponents_in.empty()) return;
        const auto heard = std::move(net.opponents_in.back());
        net.opponents_in.clear();
        correct(board, now, heard.bytes);
    }

    float last_gap() const { return gap_; } // the widest difference found by the last correction

private:
    static constexpr int kCars = 40, kNode = 28; // a node of the track's path: 28 bytes
    static constexpr uint32_t kBase = 0x501220, kTotal = 0x501080, kRiders = 0x540027;
    struct Car {
        bool here = false;
        uint32_t at = 0;
        float x = 0, z = 0, speed = 0;
        uint16_t heading = 0, yaw = 0, body = 0;
        int rank = 0, lap_ranks = 0, lap = 0;
        uint32_t lane[2] = {}; // the line it chose and for how long
    };
    struct Keys { int64_t tick = -1; std::array<Car, kCars> car; };
    std::array<Keys, 128> past_;
    int64_t latest_ = -1;
    float gap_ = 0;
    static constexpr int kPacked = 34;

    static int wrap(int r, int total) { return total > 0 ? ((r % total) + total) % total : r; }
    static int turn(int d, int total) { // the short way round the track
        if (total <= 0) return d;
        d = wrap(d, total);
        return d > total / 2 ? d - total : d;
    }
    template <class Board> static uint16_t half(Board &b, uint32_t a) { return uint16_t(b.read_byte(a) | b.read_byte(a + 1) << 8); }

    template <class Board> static void read(Board &b, Keys &k) {
        for (auto &c : k.car) c.here = false;
        const uint32_t base = b.read_dword(kBase);
        const uint32_t total = b.read_dword(kTotal), riders = b.read_byte(kRiders);
        if (base < 0x500000 || base >= 0x600000 || total > kCars) return;
        for (uint32_t i = riders, at = base + 0x300 * riders; i < total; ++i, at += 0x300) {
            const unsigned id = b.read_byte(at + 4);
            if (id >= kCars) continue;
            Car &c = k.car[id];
            c.at = at;
            c.x = std::bit_cast<float>(b.read_dword(at + 0x1c)), c.z = std::bit_cast<float>(b.read_dword(at + 0x24));
            c.speed = std::bit_cast<float>(b.read_dword(at + 0x34));
            c.heading = half(b, at + 0x48), c.yaw = half(b, at + 0x4e), c.body = half(b, at + 0x2a);
            c.rank = half(b, at + 0x138), c.lap_ranks = half(b, at + 0x130) * kNode;
            c.lap = b.read_byte(at + 0x71);
            c.lane[0] = b.read_dword(at + 0x140), c.lane[1] = b.read_dword(at + 0x144);
            c.here = std::isfinite(c.x) && std::isfinite(c.z) && std::isfinite(c.speed);
        }
    }

    template <class T> static void add(std::vector<uint8_t> &m, T v) {
        const auto *p = reinterpret_cast<const uint8_t *>(&v);
        m.insert(m.end(), p, p + sizeof v);
    }
    void pack(std::vector<uint8_t> &m) const {
        if (latest_ < 0) return;
        const Keys &k = past_[size_t(latest_) % past_.size()];
        add(m, k.tick);
        for (int id = 0; id < kCars; ++id) {
            const Car &c = k.car[size_t(id)];
            if (!c.here) continue;
            add(m, uint8_t(id)), add(m, uint8_t(c.lap));
            add(m, c.x), add(m, c.z), add(m, c.speed);
            add(m, c.heading), add(m, c.yaw), add(m, c.body), add(m, uint16_t(c.rank));
            add(m, c.lane[0]), add(m, c.lane[1]);
            add(m, uint32_t(0)); // room
        }
    }

    template <class Board> void correct(Board &b, Keys &now, const std::vector<uint8_t> &bytes) {
        if (bytes.size() < 8) return;
        int64_t tick;
        std::memcpy(&tick, bytes.data(), 8);
        if (tick < 0 || tick > now.tick || now.tick - tick >= int64_t(past_.size())) return;
        const Keys &then = past_[size_t(tick) % past_.size()];
        if (then.tick != tick) return;
        gap_ = 0;
        for (size_t o = 8; o + kPacked <= bytes.size(); o += kPacked) {
            const uint8_t *p = bytes.data() + o;
            const unsigned id = p[0];
            if (id >= kCars || !then.car[id].here || !now.car[id].here) continue;
            const Car old = then.car[id];
            float f[3];
            uint16_t h[4];
            uint32_t lane[2];
            std::memcpy(f, p + 2, 12), std::memcpy(h, p + 14, 8), std::memcpy(lane, p + 22, 8);
            float dx = f[0] - old.x, dz = f[1] - old.z, dv = f[2] - old.speed;
            if (!std::isfinite(dx) || !std::isfinite(dz) || !std::isfinite(dv)) continue;
            const float gap = std::sqrt(dx * dx + dz * dz);
            gap_ = std::max(gap_, gap);
            // gently; a car far from its place (a crash on one side only) at once
            const float part = gap > 25 ? 1.f : 0.2f;
            dx *= part, dz *= part, dv *= part;
            const int dh = int(std::lround(float(int16_t(h[0] - old.heading)) * part)),
                      dy = int(std::lround(float(int16_t(h[1] - old.yaw)) * part)),
                      db = int(std::lround(float(int16_t(h[2] - old.body)) * part));
            int dr = turn(int(h[3]) - old.rank, old.lap_ranks);
            if (std::abs(dr) < 2 * kNode) dr = 0; // it finds the next node by itself
            const int dl = int(p[1]) - old.lap;
            for (auto &k : past_) // what was corrected is not corrected again
                if (k.tick >= tick && k.car[id].here) shift(k.car[id], dx, dz, dv, dh, dy, db, dr, dl);
            const Car &c = now.car[id];
            b.write_dword(c.at + 0x1c, std::bit_cast<uint32_t>(c.x));
            b.write_dword(c.at + 0x24, std::bit_cast<uint32_t>(c.z));
            b.write_dword(c.at + 0x34, std::bit_cast<uint32_t>(c.speed));
            b.write_word(c.at + 0x48, c.heading), b.write_word(c.at + 0x4e, c.yaw), b.write_word(c.at + 0x2a, c.body);
            if (dr) b.write_word(c.at + 0x138, uint16_t(c.rank));
            if (dl) b.write_byte(c.at + 0x71, uint8_t(c.lap));
            // the line to follow: the host's choice
            if (lane[0] != old.lane[0] || lane[1] != old.lane[1]) {
                b.write_word(c.at + 0x142, uint16_t(lane[0] >> 16));
                b.write_dword(c.at + 0x144, lane[1]);
            }
        }
    }
    static void shift(Car &c, float dx, float dz, float dv, int dh, int dy, int db, int dr, int dl) {
        c.x += dx, c.z += dz, c.speed += dv;
        c.heading = uint16_t(c.heading + dh), c.yaw = uint16_t(c.yaw + dy), c.body = uint16_t(c.body + db);
        c.rank = wrap(c.rank + dr, c.lap_ranks), c.lap += dl;
    }
};

} // namespace rt
