#include "runtime/net_cabinet.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace rt {

namespace {
enum : uint8_t { State = 1, Ping = 2, Pong = 3, Go = 4 };
enum : uint8_t { Ready = 1, Racing = 2, Finished = 4 };
constexpr int kCar = 0x40, kTable = 0x120, kCounter = 0x0a, kSum = 0x3c;
// A block is shown one tick after it is written (a local cable's delay), so
// that this cabinet sees its neighbour as two real cabinets side by side do.
constexpr int kCable = 1;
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

NetCabinet::NetCabinet(StateChannel &channel, int seat, int count, std::function<double()> clock_ms)
    : channel_(channel), seat_(seat), count_(std::clamp(count, 1, kMaxSeats)), clock_(std::move(clock_ms)) {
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
    m.push_back(uint8_t((phase_ != Phase::Menus ? Ready : 0) | (phase_ == Phase::Race ? Racing : 0) | (finished_ ? Finished : 0)));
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
        c.heard = now;
        const uint8_t *p = m.data();
        const int n = int(m.size());
        if (p[0] == State && n >= 10 + kBlock) {
            Sample s;
            s.tick = get<int64_t>(p + 2);
            std::memcpy(s.block.data(), p + 10, size_t(kBlock));
            const bool racing = p[1] & Racing;
            c.ready = p[1] & Ready;
            c.finished = p[1] & Finished;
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
            start_ = get<double>(p + 1);
            start_known_ = true;
        }
    }
    if (seat_ != 1 && now >= next_ping_) {
        uint8_t q[9] = {Ping};
        put(q + 1, now);
        channel_.send_state(1, q, sizeof q);
        next_ping_ = now + (clock_known_ ? 500 : 60);
    }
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
            uint8_t g[9] = {Go};
            put(g + 1, start_);
            channel_.send_state(0, g, sizeof g);
        }
        if (!start_known_ || host_now() < start_) {
            if (clock_() - last_sent_ > 250) say();
            return 0;
        }
        phase_ = Phase::Race;
        tick_ = 0;
        for (auto &c : cab_) c.samples = std::min(c.samples, 1), c.placed = false;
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
        const float nx = x + c.ex, ny = y + c.ey, nz = z + c.ez;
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
