#include "runtime/net_cabinet.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace rt {

namespace {
enum : uint8_t { State = 1, Ping = 2, Pong = 3, Go = 4, Knock = 5, KnockAnswer = 6 };
enum : uint8_t { Ready = 1, Racing = 2, Finished = 4 };
constexpr int kCar = 0x40, kTable = 0x120, kCounter = 0x0a, kSum = 0x3c;
// A block is shown one tick after it is written (a local cable's delay), so
// that this cabinet sees its neighbour as two real cabinets side by side do.
constexpr int kCable = 1;
constexpr int64_t kQueued = -2; // a knock being checked
constexpr double kKnockAgain = 250; // ms before a knock not answered is sent again
constexpr float kLeap = 30; // between two states of a race, farther than any car goes
constexpr double kFullAge = 15;  // ticks brought forward entirely (a quarter of a second)
constexpr double kCoast = 12;    // beyond: the car coasts to a halt over about this many

template <class T> T get(const uint8_t *p) { T v; std::memcpy(&v, p, sizeof v); return v; }
template <class T> void put(uint8_t *p, T v) { std::memcpy(p, &v, sizeof v); }
template <class T> void add(std::vector<uint8_t> &b, T v) {
    const auto *p = reinterpret_cast<const uint8_t *>(&v);
    b.insert(b.end(), p, p + sizeof v);
}

void seal(uint8_t *header) { // the guest takes a block whose words add up to twice this one
    uint32_t sum = 0;
    for (int i = 0; i < kSum; i += 4) sum += get<uint32_t>(header + i);
    put(header + kSum, sum);
}
} // namespace

NetCabinet::NetCabinet(StateChannel &channel, int seat, int count, std::function<double()> clock_ms, uint32_t last_round)
    : channel_(channel), seat_(seat), count_(std::clamp(count, 1, kMaxSeats)), clock_(std::move(clock_ms)),
      round_(seat == 1 ? last_round + 1 : last_round) {
    own_rank.fill(-1);
    for (auto &c : cab_) c.heard = clock_();
}

bool NetCabinet::linked() const {
    for (int s = 1; s <= count_; ++s)
        if (s != seat_ && !cab_[size_t(s)].spoke) return false;
    return true;
}

int NetCabinet::ready() const {
    int n = phase_ != Phase::Menus;
    for (int s = 1; s <= count_; ++s) n += s != seat_ && cab_[size_t(s)].ready && !cab_[size_t(s)].gone;
    return n;
}

int NetCabinet::present() const {
    int n = 1;
    for (int s = 1; s <= count_; ++s) n += s != seat_ && !cab_[size_t(s)].gone;
    return n;
}

int NetCabinet::finished() const {
    int n = finished_;
    for (int s = 1; s <= count_; ++s) n += s != seat_ && cab_[size_t(s)].finished && !cab_[size_t(s)].gone;
    return n;
}

// The header's fields that are events or choices: all but the frame counter,
// the running clocks and the sum.
bool NetCabinet::same_events(const uint8_t *a, const uint8_t *b) {
    for (int i = 0; i < kSum; ++i) {
        if (i == kCounter || (i >= 0x28 && i < 0x2e)) continue;
        if (a[i] != b[i]) return false;
    }
    return true;
}

void NetCabinet::say() {
    std::vector<uint8_t> m;
    m.reserve(1024);
    m.push_back(State);
    // high nibble: the race's number, so that a late word of another race is known
    m.push_back(uint8_t((phase_ != Phase::Menus ? Ready : 0) | (phase_ == Phase::Race && racing_ ? Racing : 0) | (finished_ ? Finished : 0) |
                        (round_ & 15) << 4));
    add<int64_t>(m, tick_);
    m.insert(m.end(), own_.begin(), own_.end());
    if (seat_ == 1 && phase_ == Phase::Race && opponents_out) opponents_out(m);
    channel_.send_state(0, m.data(), int(m.size()));
    since_sent_ = 0;
    last_sent_ = clock_();
}

void NetCabinet::listen() {
    channel_.poll_states();
    const double now = clock_();
    int from = 0;
    std::vector<uint8_t> m;
    while (channel_.receive_state(from, m)) {
        if (from < 1 || from > count_ || from == seat_ || m.empty()) continue;
        Cabinet &c = cab_[size_t(from)];
        if (c.gone) continue; // a cabinet that left is not heard again (late words)
        c.heard = now;
        const uint8_t *p = m.data();
        const int n = int(m.size());
        if (p[0] == State && n >= 10 + kBlock) {
            Sample s;
            s.tick = get<int64_t>(p + 2);
            // in the race, only this race's words, each newer than the last taken
            if (phase_ == Phase::Race) {
                if ((p[1] >> 4) != int(round_ & 15)) continue;
                c.received = std::max(c.received, s.tick);
                if (c.applied >= 0 && s.tick <= c.applied) { // its car: no older than taken
                    c.finished = c.finished || (p[1] & Finished); // but the end of its race still counts
                    continue;
                }
                c.applied = s.tick;
            }
            std::memcpy(s.block.data(), p + 10, size_t(kBlock));
            const bool racing = p[1] & Racing;
            c.ready = p[1] & Ready;
            c.finished = p[1] & Finished;
            // a program that leaves the race puts its car on the results'
            // pose: from then on its car keeps its last place of the race
            if (phase_ == Phase::Race && racing) c.raced = true;
            if (phase_ == Phase::Race && !racing && c.raced && !c.out && c.samples) {
                c.out = true;
                // the newest state of the race; one already on the results'
                // pose (a leap from the one before) is passed over
                const auto at = [&](int i, int o) { return get<float>(c.last[i].block.data() + kCar + o); };
                int keep = 0;
                while (keep + 1 < std::min(c.samples, 3) &&
                       std::hypot(at(keep, 0x1c) - at(keep + 1, 0x1c), at(keep, 0x24) - at(keep + 1, 0x24)) > kLeap)
                    ++keep;
                c.kept = c.last[keep].block;
            }
            if (c.out) std::memcpy(s.block.data() + kCar, c.kept.data() + kCar, size_t(kTable - kCar));
            std::array<uint8_t, 64> head;
            std::memcpy(head.data(), s.block.data(), 64);
            c.headers.push_back(head);
            c.header_ticks.push_back(s.tick);
            for (size_t i = 0; i < 40; ++i) c.events[i] |= get<uint16_t>(s.block.data() + kTable + 4 * i);
            if (c.samples && s.tick == c.last[0].tick) c.last[0] = s; // before the race: the tick stands still
            else {
                c.last[2] = c.last[1], c.last[1] = c.last[0], c.last[0] = s;
                c.samples = racing ? std::min(c.samples + 1, 3) : 1;
            }
            c.spoke = true;
            if (from == 1 && n > 10 + kBlock) {
                opponents_in.push_back({s.tick, {p + 10 + kBlock, p + n}});
                while (opponents_in.size() > 8) opponents_in.pop_front();
            }
        } else if (p[0] == Ping && n >= 9 && seat_ == 1) {
            uint8_t r[17] = {Pong};
            std::memcpy(r + 1, p + 1, 8);
            put(r + 9, now);
            channel_.send_state(from, r, sizeof r);
        } else if (p[0] == Pong && n >= 17 && from == 1) {
            const double sent = get<double>(p + 1), host = get<double>(p + 9), rtt = std::max(0.0, now - sent);
            pings_.push_back({rtt, host + rtt / 2 - now});
            if (pings_.size() > 24) pings_.pop_front();
            const auto best = std::min_element(pings_.begin(), pings_.end(), [](auto &a, auto &b) { return a.rtt < b.rtt; });
            offset_goal_ = best->offset, rtt_ = best->rtt;
            if (phase_ != Phase::Race) offset_ = offset_goal_;
            clock_known_ = pings_.size() >= 4;
        } else if (p[0] == Go && n >= 9 && from == 1) {
            // a start of an earlier race (late, or sent again after a
            // reconnection) is not this one's
            if (n >= 13) {
                const uint32_t r = get<uint32_t>(p + 9);
                if (r <= round_ || phase_ == Phase::Race) continue;
                round_ = r;
            }
            start_ = get<double>(p + 1);
            start_known_ = true;
        } else if (p[0] == Knock && n >= 42 && seat_ == 1) {
            Hit h;
            const uint32_t r = get<uint32_t>(p + 1);
            h.seq = get<uint32_t>(p + 5), h.car = p[9], h.tick = get<int64_t>(p + 10);
            h.x = get<float>(p + 18), h.z = get<float>(p + 22), h.speed = get<float>(p + 26);
            h.heading = get<uint16_t>(p + 30), h.yaw = get<uint16_t>(p + 32);
            h.px = get<float>(p + 34), h.pz = get<float>(p + 38);
            h.roll = n >= 43 && p[42];
            if (r != round_ || phase_ != Phase::Race) {
                note_knock("refuse_manche", from, h.seq, h.car);
                answer_hit(from, h.seq, -1);
                continue;
            }
            const auto done = c.hits.find(h.seq);
            if (done == c.hits.end()) c.hits[h.seq] = kQueued, hits_in.push_back({from, h}), note_knock("recu", from, h.seq, h.car, -1, h.tick);
            else {
                note_knock("deja_vu", from, h.seq, h.car, -1, done->second);
                if (done->second != kQueued) answer_hit(from, h.seq, done->second); // its answer was lost
            }
        } else if (p[0] == KnockAnswer && n >= 17 && from == 1) {
            if (get<uint32_t>(p + 1) != round_) continue;
            const uint32_t seq = get<uint32_t>(p + 5);
            const auto it = std::find_if(pending_hits_.begin(), pending_hits_.end(), [&](const Pending &q) { return q.hit.seq == seq; });
            if (it == pending_hits_.end()) continue; // answered already
            note_knock("reponse", 1, seq, it->hit.car, -1, get<int64_t>(p + 9));
            pending_hits_.erase(it);
            hit_answers.push_back({seq, get<int64_t>(p + 9)});
        }
    }
    if (seat_ != 1 && now >= next_ping_) {
        uint8_t q[9] = {Ping};
        put(q + 1, now);
        channel_.send_state(1, q, sizeof q);
        next_ping_ = now + (clock_known_ ? 500 : 60);
    }
    for (auto &q : pending_hits_) // not answered yet: lost, or the line was down
        if (now - q.sent > kKnockAgain) send_hit_message(q.hit), q.sent = now, note_knock("renvoi", seat_, q.hit.seq, q.hit.car);
    if (!channel_.states_open()) lost_ = true;
    const bool all_spoke = linked();
    for (int s = 1; s <= count_; ++s) {
        Cabinet &c = cab_[size_t(s)];
        if (s == seat_ || c.gone) continue;
        if (!channel_.cabinet_left(s) && !(all_spoke && now - c.heard > kSilence)) continue;
        c.gone = true, c.gone_at = tick_;
        // before the start: the arcade needs a block of every cabinet, and
        // the host to say when; alone, there is no one to race
        if (phase_ != Phase::Race && (!c.spoke || s == 1 || present() < 2)) lost_ = true;
    }
}

int NetCabinet::pace(int due, bool in_race) {
    listen();
    if (phase_ == Phase::Race && racing_ && !in_race) racing_ = false, say(); // its results: the others are told now
    if (lost_) return due;
    if (phase_ == Phase::Menus) {
        if (!in_race || !linked()) return due;
        phase_ = Phase::Waiting;
        say();
    }
    if (phase_ == Phase::Waiting) {
        if (seat_ == 1 && !start_known_ && ready() == present()) {
            // far enough for the word to reach everyone
            start_ = clock_() + 400;
            start_known_ = true;
            uint8_t g[13] = {Go};
            put(g + 1, start_);
            put(g + 9, round_);
            channel_.send_state(0, g, sizeof g);
        }
        if (!start_known_ || host_now() < start_) {
            if (clock_() - last_sent_ > 250) say();
            return 0;
        }
        phase_ = Phase::Race;
        tick_ = 0;
        racing_ = true;
        // nothing of an earlier race is carried into this one
        for (auto &c : cab_) c.samples = 0, c.placed = false, c.raced = c.out = false, c.received = c.applied = -1, c.hits.clear();
        pending_hits_.clear(), hit_answers.clear(), hits_in.clear();
    }
    // the host's clock, followed gently: no tick may run twice for a jitter
    offset_ += std::clamp(offset_goal_ - offset_, -0.1, 0.1);
    const double behind = (host_now() - start_) / kTickMs - double(tick_) - due;
    if (behind > 8) return due + 3; // after a hitch: caught up in a moment
    if (behind > 1.5) return due + 1;
    if (behind < -0.75) return std::max(0, due - 1);
    return due;
}

void NetCabinet::exchange(const uint8_t *own, uint8_t *received, int slots) {
    listen();
    uint32_t sum = 0;
    for (int i = 0; i < 64; i += 4) sum += get<uint32_t>(own + i);
    const bool whole = sum == 2 * get<uint32_t>(own + kSum);
    bool news = !own_valid_;
    if (whole || !own_valid_) {
        news |= !same_events(own, own_.data());
        for (int i = kTable; !news && i < kTable + 160; i += 4) news = get<uint16_t>(own + i) != get<uint16_t>(own_.data() + i);
        std::memcpy(own_.data(), own, size_t(kBlock));
        own_valid_ = true;
    }
    if (phase_ == Phase::Race && racing_ && race_shown && !race_shown()) racing_ = false, news = true;
    if (phase_ == Phase::Race) ++tick_;
    if (++since_sent_ >= kSendEvery || news) say();

    worst_age_ = 0;
    for (int slot = 0; slot < slots; ++slot) {
        const int s = (seat_ + slot) % count_ + 1;
        uint8_t *to = received + slot * kBlock;
        if (slot >= count_) std::memcpy(to, received + (slot - count_) * kBlock, size_t(kBlock));
        else if (s == seat_) std::memcpy(to, own_.data(), size_t(kBlock));
        else build(cab_[size_t(s)], to);
    }
}

uint32_t NetCabinet::send_hit(Hit hit) {
    hit.seq = ++hit_seq_;
    pending_hits_.push_back({hit, clock_()});
    send_hit_message(hit);
    return hit.seq;
}

void NetCabinet::send_hit_message(const Hit &h) {
    uint8_t m[43] = {Knock};
    put(m + 1, round_), put(m + 5, h.seq), m[9] = h.car, put(m + 10, h.tick);
    put(m + 18, h.x), put(m + 22, h.z), put(m + 26, h.speed);
    put(m + 30, h.heading), put(m + 32, h.yaw), put(m + 34, h.px), put(m + 38, h.pz);
    m[42] = h.roll;
    channel_.send_state(1, m, sizeof m);
}

void NetCabinet::answer_hit(int seat, uint32_t seq, int64_t applied_at) {
    if (seat < 1 || seat > count_) return;
    if (applied_at != -1 || cab_[size_t(seat)].hits.count(seq)) cab_[size_t(seat)].hits[seq] = applied_at;
    uint8_t m[17] = {KnockAnswer};
    put(m + 1, round_), put(m + 5, seq), put(m + 9, applied_at);
    channel_.send_state(seat, m, sizeof m);
}

void NetCabinet::build(Cabinet &c, uint8_t *b) {
    if (!c.spoke) return;
    // header: every change is shown for a tick at least, in order
    bool changed = false;
    while (!c.headers.empty()) {
        const bool event = !same_events(c.headers.front().data(), c.header.data());
        if (event && changed) break;
        changed |= event;
        c.header = c.headers.front(), c.header_tick = c.header_ticks.front();
        c.headers.pop_front(), c.header_ticks.pop_front();
    }
    const Sample &s = c.last[0];
    std::memcpy(b, s.block.data(), size_t(kBlock));
    std::memcpy(b, c.header.data(), 64);
    for (size_t i = 0; i < 40; ++i) {
        // the computer cars as a cabinet that left would see them: as here
        // (its last word, kept, would have them wait for it for ever)
        if (c.gone) std::memcpy(b + kTable + 4 * i, own_.data() + kTable + 4 * i, 4);
        else put(b + kTable + 4 * i, c.events[i]);
        if (own_rank[i] >= 0 && (seat_ != 1 || c.gone)) put(b + kTable + 4 * i + 2, uint16_t(own_rank[i]));
        c.events[i] = 0;
    }
    if (phase_ == Phase::Race) {
        const double want = double(tick_ - kCable);
        b[kCounter] = uint8_t(b[kCounter] + int(want - double(c.header_tick)) + 1); // the guest takes one off
        double age = std::max(0.0, want - double(s.tick));
        worst_age_ = std::max(worst_age_, age);
        if (age > kFullAge) age = kFullAge + kCoast * (1 - std::exp(-(age - kFullAge) / kCoast));
        uint8_t *car = b + kCar;
        const uint8_t *now = s.block.data() + kCar;
        float x = get<float>(now + 0x1c), y = get<float>(now + 0x20), z = get<float>(now + 0x24);
        const double span = c.samples > 1 ? double(s.tick - c.last[1].tick) : 0;
        Seen &seen = seen_[size_t(&c - cab_.data())];
        seen = {};
        seen.tick = tick_, seen.from_tick = s.tick, seen.age = std::max(0.0, want - double(s.tick)), seen.samples = c.samples, seen.gone = c.gone;
        seen.rx = x, seen.ry = y, seen.rz = z, seen.rspeed = get<float>(now + 0x34);
        seen.r28 = get<uint16_t>(now + 0x28), seen.r2a = get<uint16_t>(now + 0x2a), seen.r2c = get<uint16_t>(now + 0x2c);
        if (span > 0) {
            const uint8_t *was0 = c.last[1].block.data() + kCar;
            seen.rvx = float((x - get<float>(was0 + 0x1c)) / span), seen.rvz = float((z - get<float>(was0 + 0x24)) / span);
        }
        if (span > 0) {
            const uint8_t *was = c.last[1].block.data() + kCar;
            double vx = (x - get<float>(was + 0x1c)) / span, vy = (y - get<float>(was + 0x20)) / span,
                   vz = (z - get<float>(was + 0x24)) / span;
            if (vx * vx + vz * vz > 25) vx = vy = vz = 0; // put back on the track: not a speed
            // the bend: how the direction of travel turned between the last samples
            double turn = 0;
            const double span2 = c.samples > 2 ? double(c.last[1].tick - c.last[2].tick) : 0;
            if (span2 > 0) {
                const uint8_t *old = c.last[2].block.data() + kCar;
                const double ux = (get<float>(was + 0x1c) - get<float>(old + 0x1c)) / span2,
                             uz = (get<float>(was + 0x24) - get<float>(old + 0x24)) / span2;
                if (vx * vx + vz * vz > 0.04 && ux * ux + uz * uz > 0.04 && ux * ux + uz * uz < 25)
                    turn = std::clamp(std::atan2(ux * vz - uz * vx, ux * vx + uz * vz) / ((span + span2) / 2), -0.04, 0.04);
            }
            const double a = turn * (age + span) / 2; // mean direction over the way to go
            x += float((vx * std::cos(a) - vz * std::sin(a)) * age);
            z += float((vx * std::sin(a) + vz * std::cos(a)) * age);
            y += float(vy * std::min(age, 6.0));
            // angles (65536 a turn) and the progress keep their pace for a short while
            for (int at : {0x28, 0x2a, 0x2c, 0x48, 0x4c, 0x4e, 0x50}) {
                const double rate = double(int16_t(get<uint16_t>(now + at) - get<uint16_t>(was + at))) / span;
                if (std::abs(rate) < 600) put(car + at, uint16_t(get<uint16_t>(now + at) + int(std::lround(rate * std::min(age, 8.0)))));
            }
            const double along = double(get<int16_t>(now + 0x60) - get<int16_t>(was + 0x60)) / span;
            if (along > 0 && along < 8) put(car + 0x60, int16_t(get<int16_t>(now + 0x60) + int(along * age)));
        }
        // a new state never makes the car jump: the difference melts away
        if (c.placed) {
            const float jx = c.px + c.vx - x, jy = c.py + c.vy - y, jz = c.pz + c.vz - z;
            if (jx * jx + jz * jz < 144) { c.ex = jx * 0.85f, c.ey = jy * 0.85f, c.ez = jz * 0.85f; }
            else c.ex = c.ey = c.ez = 0;
        } else c.ex = c.ey = c.ez = 0;
        seen.px = x, seen.pz = z, seen.ex = c.ex, seen.ez = c.ez;
        float nx = x + c.ex, ny = y + c.ey, nz = z + c.ez;
        if (keep_off_walls && !c.gone) {
            const float said[3] = {seen.rx, seen.ry, seen.rz};
            float shown[3] = {nx, ny, nz};
            keep_off_walls(said, get<uint16_t>(now + 0x4e), shown, get<uint16_t>(car + 0x4e));
            nx = shown[0], nz = shown[2];
        }
        seen.nx = nx, seen.nz = nz;
        // a cabinet that left: its car has coasted to a halt, then is far away
        // (not drawn, no contact)
        const bool away = c.gone && tick_ - c.gone_at > kVanish;
        if (c.placed) {
            const float dx = nx - c.px, dz = nz - c.pz;
            const bool sane = dx * dx + dz * dz < 25;
            c.vx = sane ? dx : 0, c.vy = sane ? ny - c.py : 0, c.vz = sane ? dz : 0;
        } else c.vx = c.vy = c.vz = 0;
        c.px = nx, c.py = ny, c.pz = nz, c.placed = true;
        put(car + 0x1c, away ? nx + 4096 : nx), put(car + 0x20, ny), put(car + 0x24, away ? nz + 4096 : nz);
    }
    seal(b);
}

} // namespace rt
