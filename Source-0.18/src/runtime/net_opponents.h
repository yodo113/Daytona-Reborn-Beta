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
            last_roll_.fill(-1000), was_rolling_.fill(false), host_rolling_.fill(false);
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
        for (int id = 0; id < kCars; ++id)
            if (now.car[size_t(id)].here && now.car[size_t(id)].rolling) last_roll_[size_t(id)] = now.tick;
        if (net.seat() == 1) {
            if (!net.opponents_out)
                net.opponents_out = [this](std::vector<uint8_t> &m) { pack(m); };
            // the guests' knocks: checked, taken once, answered
            while (!net.hits_in.empty()) {
                const auto in = net.hits_in.front();
                net.hits_in.pop_front();
                const char *why = "applique";
                float dist = -1;
                const int64_t at = take_hit(board, now, in.hit, why, dist);
                net.note_knock(why, in.seat, in.hit.seq, in.hit.car, dist, at);
                net.answer_hit(in.seat, in.hit.seq, at);
            }
            latest_ = now.tick;
            return;
        }
        if (!gave_up_) gave_up_ = [&net](uint32_t seq, int car) { net.note_knock("abandon", net.seat(), seq, car); };
        feel_hits(board, now, net);
        if (!net.opponents_in.empty()) {
            const auto heard = std::move(net.opponents_in.back());
            net.opponents_in.clear();
            correct(board, now, heard.bytes);
        }
        tell_rolls(board, now, net);
    }

    bool share_rolls = true; // a computer car that rolls over does so on every cabinet
    float last_gap() const { return gap_; } // the widest difference found by the last correction
    static constexpr float kTouch = 7;  // a guest's car this near a computer car whose speed jumps: a knock
    static constexpr float kKnock = 0.04f; // ... by this much in a tick
    // ... while this game's own car's speed jumps too, by this much (a computer
    // car braking by itself beside it is no knock: 2-PC race, its own car -0.008)
    static constexpr float kSelfKnock = 0.02f;
    static constexpr float kReach = 12; // the host takes a knock only if its car was this near the guest's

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
        bool rolling = false;
    };
    struct Keys { int64_t tick = -1; std::array<Car, kCars> car; };
    std::array<Keys, 128> past_;
    // a guest's knock on a computer car: the host's state of that car is not
    // pulled onto until it has the knock too (or refused it)
    struct Hold { bool on = false; uint32_t seq = 0; int64_t since = 0, until = -1; };
    std::array<Hold, 40> hold_{};
    std::function<void(uint32_t, int)> gave_up_; // measurements only
    float own_speed_ = 0, own_x_ = NAN, own_z_ = NAN;
    int64_t own_tick_ = -1;
    std::array<int64_t, 40> last_knock_ = [] { std::array<int64_t, 40> a; a.fill(-1000); return a; }();
    // Rolling over is not in a car's place: the host says which cars roll, a
    // guest says when one began to beside its own car. Each program then
    // rolls its copy by its own order, once.
    static constexpr int64_t kRollAgain = 120; // ticks since its last roll ended: more than the line takes
    std::array<int64_t, 40> last_roll_ = [] { std::array<int64_t, 40> a; a.fill(-1000); return a; }();
    std::array<bool, 40> was_rolling_{}, host_rolling_{};
    template <class Board> bool order_roll(Board &b, const Car &c, unsigned id, int64_t tick) {
        if (tick - last_roll_[id] < kRollAgain) return false; // it has, or just had, that roll
        b.write_dword(c.at, b.read_dword(c.at) | 0x10);
        last_roll_[id] = tick;
        was_rolling_[id] = true; // heard, not to be told back
        return true;
    }
    template <class Board> void tell_rolls(Board &b, const Keys &now, NetCabinet &net) {
        const float px = std::bit_cast<float>(b.read_dword(0x505180 + 0x1c)), pz = std::bit_cast<float>(b.read_dword(0x505180 + 0x24));
        for (unsigned id = 0; id < kCars; ++id) {
            const Car &c = now.car[id];
            const bool rolls = c.here && c.rolling, began = rolls && !was_rolling_[id];
            if (rolls || now.tick - last_roll_[id] > 4) was_rolling_[id] = rolls; // an order takes a tick or two
            if (!share_rolls || !began || host_rolling_[id] || !(std::hypot(c.x - px, c.z - pz) < kReach)) continue;
            NetCabinet::Hit h;
            h.car = uint8_t(id), h.tick = now.tick, h.x = c.x, h.z = c.z, h.speed = c.speed;
            h.heading = c.heading, h.yaw = c.yaw, h.px = px, h.pz = pz, h.roll = true;
            net.note_knock("tonneau_envoye", net.seat(), net.send_hit(h), int(id), -1, now.tick);
        }
    }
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
            c.rolling = half(b, at + 0x278) != 0;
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
            add(m, uint32_t(c.rolling && share_rolls)); // the rest is room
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
            uint32_t flags;
            std::memcpy(&flags, p + 30, 4);
            const bool rolls = flags & 1;
            if (rolls && !host_rolling_[id] && share_rolls) order_roll(b, now.car[id], id, now.tick);
            host_rolling_[id] = rolls;
            if (Hold &h = hold_[id]; h.on) { // its knock, not yet in the host's states
                if (h.until >= 0 && tick >= h.until) h.on = false;
                else if (h.until < 0 && now.tick - h.since > 120) { // no answer: given up
                    h.on = false;
                    if (gave_up_) gave_up_(h.seq, int(id));
                }
                else continue;
            }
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
    template <class Board> static void write(Board &b, const Car &c) {
        b.write_dword(c.at + 0x1c, std::bit_cast<uint32_t>(c.x));
        b.write_dword(c.at + 0x24, std::bit_cast<uint32_t>(c.z));
        b.write_dword(c.at + 0x34, std::bit_cast<uint32_t>(c.speed));
        b.write_word(c.at + 0x48, c.heading), b.write_word(c.at + 0x4e, c.yaw);
    }
    // guest: its own car (the first) against the computer cars, this tick
    template <class Board> void feel_hits(Board &b, const Keys &now, NetCabinet &net) {
        while (!net.hit_answers.empty()) {
            const auto a = net.hit_answers.front();
            net.hit_answers.pop_front();
            for (auto &h : hold_)
                if (h.on && h.seq == a.seq) {
                    if (a.applied_at < 0) h.on = false; // refused: the host's car stands
                    else h.until = a.applied_at;
                }
        }
        const float own = std::bit_cast<float>(b.read_dword(0x505180 + 0x34));
        const float px = std::bit_cast<float>(b.read_dword(0x505180 + 0x1c)), pz = std::bit_cast<float>(b.read_dword(0x505180 + 0x24));
        const bool jolted = own_tick_ == now.tick - 1 && std::abs(own - own_speed_) >= kSelfKnock;
        const float ox = own_x_, oz = own_z_; // where this game's car was a tick ago
        own_speed_ = own, own_tick_ = now.tick, own_x_ = px, own_z_ = pz;
        const Keys &prev = past_[size_t(now.tick + int64_t(past_.size()) - 1) % past_.size()];
        if (prev.tick != now.tick - 1 || !jolted) return;
        if (!std::isfinite(px) || !std::isfinite(pz)) return;
        for (int id = 0; id < kCars; ++id) {
            const Car &c = now.car[size_t(id)], &p = prev.car[size_t(id)];
            if (!c.here || !p.here || hold_[size_t(id)].on || now.tick - last_knock_[size_t(id)] < 20) continue;
            // the nearest of the tick before and this one: a knock throws the cars apart
            const float near = std::min(std::hypot(c.x - px, c.z - pz), std::isfinite(ox) ? std::hypot(p.x - ox, p.z - oz) : 1e9f);
            if (near > kTouch || std::abs(c.speed - p.speed) < kKnock) continue;
            NetCabinet::Hit h;
            h.car = uint8_t(id), h.tick = now.tick, h.x = c.x, h.z = c.z, h.speed = c.speed;
            h.heading = c.heading, h.yaw = c.yaw, h.px = px, h.pz = pz;
            hold_[size_t(id)] = {true, net.send_hit(h), now.tick, -1};
            net.note_knock("detecte_envoye", net.seat(), hold_[size_t(id)].seq, id, near, now.tick);
            last_knock_[size_t(id)] = now.tick;
        }
    }
    // host: a guest's knock, taken once if its car was there; the tick it
    // is in this program's car from, -1 refused
    template <class Board> int64_t take_hit(Board &b, Keys &now, const NetCabinet::Hit &h, const char *&why, float &dist) {
        const unsigned id = h.car;
        if (id >= kCars) return why = "refuse_voiture", -1;
        if (h.tick < 0 || h.tick > now.tick || now.tick - h.tick >= int64_t(past_.size())) return why = "refuse_tic", -1;
        const Keys &then = past_[size_t(h.tick) % past_.size()];
        if (then.tick != h.tick || !then.car[id].here || !now.car[id].here) return why = "refuse_absente", -1;
        const Car old = then.car[id];
        dist = std::hypot(old.x - h.px, old.z - h.pz);
        if (dist > kReach) return why = "refuse_loin", -1; // the guest's car was not by it here
        const float dx = h.x - old.x, dz = h.z - old.z, dv = h.speed - old.speed;
        if (h.roll) return why = share_rolls && order_roll(b, now.car[id], id, now.tick) ? "tonneau" : "tonneau_deja_la", now.tick;
        if (!std::isfinite(dx) || !std::isfinite(dz) || !std::isfinite(dv) || std::hypot(dx, dz) > kReach) return why = "refuse_saut", -1;
        // this program's car already took that knock (it runs the guest's car
        // too): taken again, it would count twice. Answered all the same, so
        // that the guest lets its copy follow again
        if (const Keys &before = past_[size_t(h.tick + int64_t(past_.size()) - 4) % past_.size()];
            before.tick == h.tick - 4 && before.car[id].here) {
            const float way = h.speed - before.car[id].speed;
            for (int64_t t = h.tick - 3; t <= std::min(h.tick + 3, now.tick); ++t) {
                const Keys &k = past_[size_t(t) % past_.size()], &p = past_[size_t(t - 1) % past_.size()];
                if (k.tick != t || p.tick != t - 1 || !k.car[id].here || !p.car[id].here) continue;
                const float jump = k.car[id].speed - p.car[id].speed;
                if (std::abs(jump) >= kKnock && (jump > 0) == (way > 0)) return why = "deja_simule", h.tick;
            }
        }
        const int dh = int16_t(h.heading - old.heading), dy = int16_t(h.yaw - old.yaw);
        for (auto &k : past_)
            if (k.tick >= h.tick && k.car[id].here) shift(k.car[id], dx, dz, dv, dh, dy, 0, 0, 0);
        write(b, now.car[id]);
        return now.tick;
    }
    static void shift(Car &c, float dx, float dz, float dv, int dh, int dy, int db, int dr, int dl) {
        c.x += dx, c.z += dz, c.speed += dv;
        c.heading = uint16_t(c.heading + dh), c.yaw = uint16_t(c.yaw + dy), c.body = uint16_t(c.body + db);
        c.rank = wrap(c.rank + dr, c.lap_ranks), c.lap += dl;
    }
};

} // namespace rt
