// The network cabinet (src/runtime/net_cabinet.h) without sockets, game or
// real time: two cabinets whose clocks are 5 s apart, over a line that takes
// 80 ms each way. Checks that the board never waits (the flag turns at every
// frame), that the race starts at the same instant on both, that each sees the
// other's car where it is and without jumps, that no change of the header is
// skipped, that the computer cars follow the host's, and that silence ends it.

#include "runtime/comm_board.h"
#include "runtime/net_cabinet.h"
#include "runtime/net_opponents.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <deque>
#include <map>
#include <memory>

namespace {
int failures = 0;
void check(bool ok, const char *what) {
    if (!ok) std::fprintf(stderr, "FAIL: %s\n", what), ++failures;
}
double world = 0; // ms
bool results_pose = false; // seat 2's program shows its results

struct Line : rt::StateChannel {
    struct Message { double at; int from; std::vector<uint8_t> data; };
    std::deque<Message> in;
    Line *other = nullptr;
    int seat = 0, sent = 0;
    double delay = 80;
    bool cut = false;
    void poll_states() override {}
    bool states_open() const override { return true; }
    bool left = false;
    bool cabinet_left(int) const override { return left; }
    void send_state(int, const uint8_t *d, int n) override {
        ++sent;
        if (!cut) other->in.push_back({world + delay, seat, {d, d + n}});
    }
    bool receive_state(int &from, std::vector<uint8_t> &data) override {
        if (in.empty() || in.front().at > world) return false;
        from = in.front().from, data = in.front().data;
        in.pop_front();
        return true;
    }
};

void put(uint8_t *p, float v) { std::memcpy(p, &v, 4); }
float get(const uint8_t *p) { float v; std::memcpy(&v, p, 4); return v; }

// the guest program's memory, as NetOpponents reads it: one computer car
struct Ram {
    std::map<uint32_t, uint8_t> m;
    uint8_t read_byte(uint32_t a) { return m[a]; }
    uint32_t read_dword(uint32_t a) { uint32_t v = 0; for (int i = 0; i < 4; ++i) v |= uint32_t(m[a + i]) << 8 * i; return v; }
    void write_byte(uint32_t a, uint8_t v) { m[a] = v; }
    void write_word(uint32_t a, uint16_t v) { m[a] = uint8_t(v), m[a + 1] = uint8_t(v >> 8); }
    void write_dword(uint32_t a, uint32_t v) { for (int i = 0; i < 4; ++i) m[a + i] = uint8_t(v >> 8 * i); }
};
constexpr uint32_t kCars = 0x505180, kOpponent = kCars + 0x600;

struct Side {
    Line line;
    double skew;
    std::vector<uint8_t> shared = std::vector<uint8_t>(0x4000);
    rt::CommBoard board{shared.data()};
    std::unique_ptr<rt::NetCabinet> net;
    rt::NetOpponents opponents;
    Ram ram;
    int event = 0, seen_event = 0, skipped = 0, still = 0, ran = 0;
    double started = 0, worst = 0, jump = 0;
    float lx = 0, lz = 0;
    uint8_t flag = 0;
};

// where seat s is at race tick t: a wide bend at 1.3 a tick
void place(int s, double t, float &x, float &z) {
    const double r = 120 + 8 * s, a = 1.3 * t / r;
    x = float(r * std::cos(a)), z = float(r * std::sin(a));
}

void write_block(Side &me, int seat) {
    uint8_t *b = me.shared.data() + 0x2000;
    std::memset(b, 0, 0x1c0);
    b[0x0a] = uint8_t(me.net->tick());
    b[0x1c] = uint8_t(me.event);
    uint32_t sum = 0, w;
    for (int i = 0; i < 0x3c; i += 4) std::memcpy(&w, b + i, 4), sum += w;
    std::memcpy(b + 0x3c, &sum, 4);
    float x, z;
    place(seat, double(me.net->tick()), x, z);
    if (seat == 2 && results_pose) x = -194.3f, z = -11.0f; // its results: the arcade puts the car there
    put(b + 0x40 + 0x1c, x), put(b + 0x40 + 0x24, z), put(b + 0x40 + 0x34, 1.3f);
}
} // namespace

int main() {
    Side a, b;
    a.line.seat = 1, b.line.seat = 2;
    a.line.other = &b.line, b.line.other = &a.line;
    a.skew = 0, b.skew = 5000;
    Side *both[2] = {&a, &b};
    for (int i = 0; i < 2; ++i) {
        Side &s = *both[i];
        s.net = std::make_unique<rt::NetCabinet>(s.line, i + 1, 2, [&s] { return world + s.skew; });
        s.board.set_cabinet(s.net.get());
        s.board.cn_w(1);
        s.ram.write_dword(0x501220, kCars);
        s.ram.write_dword(0x501080, 3);
        s.ram.write_byte(0x540027, 2);
        s.ram.write_byte(kOpponent + 4, 2);
        s.ram.write_word(kOpponent + 0x130, 1000);
    }
    const double tick = rt::NetCabinet::kTickMs;
    double due[2] = {3, 11}; // the two displays are not in step
    float opponent[2] = {0, 40}; // the guest's copy starts 40 away
    for (int step = 0; step < 2000 * 16; ++step) {
        world = step * tick / 16;
        for (int i = 0; i < 2; ++i) {
            Side &s = *both[i];
            if (world < due[i]) continue;
            due[i] += tick;
            const bool in_race = s.ran >= (i ? 300 : 400); // the guest is ready 100 frames before the host
            for (int n = s.net->pace(1, in_race); n > 0; --n) {
                ++s.ran;
                if (s.ran % 7 == 0) s.event = (s.event + 1) % 250;
                write_block(s, i + 1);
                s.board.vblank();
                const uint8_t noted = s.board.fg_r() & 0x80; // the vertical blank handler
                bool turned = false;
                for (int k = 0; k < 4 && !turned; ++k) turned = (s.board.fg_r() & 0x80) != noted;
                s.still += !turned;
                const uint8_t *r = s.shared.data() + 0x21c0;
                if (r[0x1c] != s.seen_event) {
                    if (s.seen_event && r[0x1c] != (s.seen_event + 1) % 250) ++s.skipped;
                    s.seen_event = r[0x1c];
                }
                // the opponent: both programs move it 1 a tick
                opponent[i] = std::bit_cast<float>(s.ram.read_dword(kOpponent + 0x1c));
                if (s.net->phase() == rt::NetCabinet::Phase::Race) {
                    if (!s.started) {
                        s.started = world;
                        s.ram.write_dword(kOpponent + 0x1c, std::bit_cast<uint32_t>(i ? 10.f : 0.f));
                    }
                    s.ram.write_dword(kOpponent + 0x1c,
                                      std::bit_cast<uint32_t>(std::bit_cast<float>(s.ram.read_dword(kOpponent + 0x1c)) + 1.f));
                    const float x = get(r + 0x40 + 0x1c), z = get(r + 0x40 + 0x24);
                    float tx, tz;
                    place(2 - i, double(s.net->tick() - 2), tx, tz); // a block says where its car was before the tick, and shows a tick later
                    if (s.net->tick() > 60) {
                        s.worst = std::max(s.worst, double(std::hypot(x - tx, z - tz)));
                        s.jump = std::max(s.jump, std::abs(std::hypot(x - s.lx, z - s.lz) - 1.3));
                    }
                    s.lx = x, s.lz = z;
                }
                s.opponents.after_frame(s.ram, *s.net);
            }
        }
    }
    check(a.board.link() == rt::CommBoard::Link::Up && a.board.id() == 1 && b.board.id() == 2 && b.board.count() == 2, "the boards are linked, by seat");
    check(a.still == 0 && b.still == 0, "no frame waits for the line");
    check(a.started > 0 && std::abs(a.started - b.started) < 2 * tick, "the race starts at the same instant");
    check(std::llabs(a.net->tick() - b.net->tick()) <= 1 && a.net->tick() > 1400, "the two clocks stay together");
    std::printf("test_net_cabinet: start %.0f / %.0f ms, other car off by %.2f / %.2f at most, jumps %.2f / %.2f\n", a.started, b.started,
                a.worst, b.worst, a.jump, b.jump);
    check(a.worst < 0.5 && b.worst < 0.5, "the other car is where it is, 80 ms away");
    check(a.jump < 0.2 && b.jump < 0.2, "and moves smoothly");
    check(a.skipped == 0 && b.skipped == 0, "every change of the header is shown");
    check(a.line.sent < 2000, "about one message every two frames");
    const float gap = std::bit_cast<float>(a.ram.read_dword(kOpponent + 0x1c)) - float(a.net->tick()) -
                      (std::bit_cast<float>(b.ram.read_dword(kOpponent + 0x1c)) - float(b.net->tick()));
    check(std::abs(gap) < 0.1f, "the guest's computer car joined the host's");
    // ---- late words, other races, an old start, knocks on computer cars ----
    std::function<void(Side &, int)> hook; // before the computer cars are read
    auto run = [&](int frames) {
        for (int f = 0; f < frames; ++f) {
            world += tick;
            for (int i = 0; i < 2; ++i) {
                Side &s = *both[i];
                for (int n = s.net->pace(1, true); n > 0; --n) {
                    write_block(s, i + 1);
                    s.board.vblank();
                    s.ram.write_dword(kOpponent + 0x1c,
                                      std::bit_cast<uint32_t>(std::bit_cast<float>(s.ram.read_dword(kOpponent + 0x1c)) + 1.f));
                    if (hook) hook(s, i);
                    s.opponents.after_frame(s.ram, *s.net);
                }
            }
        }
    };
    // a state of seat 2, as the line would bring it, late
    auto late_word = [&](uint32_t round, int64_t t, float at) {
        std::vector<uint8_t> m(10 + 0x1c0);
        m[0] = 1, m[1] = uint8_t(1 | 2 | (round & 15) << 4);
        std::memcpy(m.data() + 2, &t, 8);
        std::memcpy(m.data() + 10, b.shared.data() + 0x2000, 0x40); // its real header
        put(m.data() + 10 + 0x40 + 0x1c, at), put(m.data() + 10 + 0x40 + 0x24, at);
        a.line.in.push_back({world, 2, m});
    };
    auto other_x = [&] { return get(a.shared.data() + 0x21c0 + 0x40 + 0x1c); };
    late_word(a.net->round(), b.net->tick() - 40, 9999);
    run(12);
    check(other_x() < 5000, "a state older than the last one taken is passed over");
    late_word(a.net->round() + 1, b.net->tick() + 3, 9999);
    run(12);
    check(other_x() < 5000, "a state of another race is passed over");
    { // a start of this race again (sent after a reconnection): not taken
        uint8_t g[13] = {4};
        const double old_start = 0;
        const uint32_t r = b.net->round();
        std::memcpy(g + 1, &old_start, 8), std::memcpy(g + 9, &r, 4);
        b.line.in.push_back({world, 1, {g, g + 13}});
        run(30);
        check(std::llabs(a.net->tick() - b.net->tick()) <= 1, "an old start changes nothing");
    }
    // knocks: the guest's car pushed the computer car 3 ahead
    const auto host_x = [&] { return std::bit_cast<float>(a.ram.read_dword(kOpponent + 0x1c)) - float(a.net->tick()); };
    const auto knock = [&](int64_t back, float push, float reach) {
        rt::NetCabinet::Hit h;
        h.car = 2, h.tick = a.net->tick() - back;
        const float x = host_x() + float(h.tick);
        h.x = x + push, h.z = 0, h.speed = 0, h.px = x + reach, h.pz = 0;
        return h;
    };
    auto knock_word = [&](const rt::NetCabinet::Hit &h, uint32_t seq) {
        uint8_t m[42] = {5};
        const uint32_t r = b.net->round();
        std::memcpy(m + 1, &r, 4), std::memcpy(m + 5, &seq, 4), m[9] = h.car, std::memcpy(m + 10, &h.tick, 8);
        std::memcpy(m + 18, &h.x, 4), std::memcpy(m + 22, &h.z, 4), std::memcpy(m + 26, &h.speed, 4);
        std::memcpy(m + 30, &h.heading, 2), std::memcpy(m + 32, &h.yaw, 2), std::memcpy(m + 34, &h.px, 4), std::memcpy(m + 38, &h.pz, 4);
        a.line.in.push_back({world, 2, {m, m + 42}});
    };
    float before = host_x();
    const auto first = knock(5, 3, 1);
    const uint32_t seq = b.net->send_hit(first);
    run(20);
    float after = host_x();
    check(std::abs(after - before - 3) < 0.3f && b.net->pending_hits() == 0, "a knock of the guest is taken by the host and answered");
    knock_word(first, seq); // the same knock again
    run(20);
    check(std::abs(host_x() - after) < 0.01f, "a knock is taken once");
    before = host_x();
    b.line.cut = true; // the line is down when it is sent
    b.net->send_hit(knock(5, 3, 1));
    run(15);
    b.line.cut = false;
    run(30);
    check(std::abs(host_x() - before - 3) < 0.3f && b.net->pending_hits() == 0, "a knock lost on the way is sent again, taken once");
    before = host_x();
    b.net->send_hit(knock(5, 3, 60));
    run(20);
    check(std::abs(host_x() - before) < 0.01f && b.net->pending_hits() == 0, "a knock far from the guest's car is refused");
    std::printf("test_net_cabinet: knocks, the host's computer car moved %.2f\n", host_x() - before);
    { // a knock the host's own race already had (it runs the guest's car too) is not taken again
        int64_t jolted_at = -1;
        hook = [&](Side &s, int i) {
            if (i != 0 || jolted_at >= 0) return;
            s.ram.write_dword(kOpponent + 0x34, std::bit_cast<uint32_t>(std::bit_cast<float>(s.ram.read_dword(kOpponent + 0x34)) + 0.3f));
            jolted_at = s.net->tick();
        };
        run(1);
        hook = nullptr;
        run(4);
        auto h = knock(a.net->tick() - jolted_at, 3, 1);
        h.speed = std::bit_cast<float>(a.ram.read_dword(kOpponent + 0x34));
        before = host_x();
        a.net->knock_notes.clear();
        b.net->send_hit(h);
        run(20);
        bool simulated = false;
        for (const auto &k : a.net->knock_notes) simulated |= !std::strcmp(k.what, "deja_simule");
        check(simulated && std::abs(host_x() - before) < 0.01f && b.net->pending_hits() == 0,
              "a knock the host already had is answered, not taken twice");
    }
    { // the guest's own detection: its car by a computer car whose speed jumps
        int step = 0;
        float own_jolt = 0, its_jolt = 0;
        hook = [&](Side &s, int i) {
            if (i != 1) return;
            ++step;
            for (int o : {0x1c, 0x24}) s.ram.write_dword(kCars + o, s.ram.read_dword(kOpponent + o)); // side by side
            const auto bump = [&](uint32_t at, float by) { s.ram.write_dword(at, std::bit_cast<uint32_t>(std::bit_cast<float>(s.ram.read_dword(at)) + by)); };
            if (step == 5) bump(kOpponent + 0x34, its_jolt), bump(kCars + 0x34, own_jolt);
        };
        const auto sent = [&] {
            int n = 0;
            for (const auto &k : b.net->knock_notes) n += !std::strcmp(k.what, "detecte_envoye");
            b.net->knock_notes.clear();
            return n;
        };
        sent();
        its_jolt = -0.05f, own_jolt = -0.008f; // a computer car braking alone beside it
        run(30);
        check(sent() == 0, "a computer car slowing beside the guest's car, which did not feel it, is no knock");
        step = 0, its_jolt = 0.3f, own_jolt = -0.1f; // both cars jolted
        run(30);
        check(sent() == 1, "a knock felt by both cars is sent once");
        step = 0;
        hook = [&](Side &s, int i) { // 1.7 apart, then thrown 7.5 apart by the knock
            if (i != 1) return;
            ++step;
            const float gap = step < 25 ? 1.7f : 7.5f;
            s.ram.write_dword(kCars + 0x1c, std::bit_cast<uint32_t>(std::bit_cast<float>(s.ram.read_dword(kOpponent + 0x1c)) + gap));
            s.ram.write_dword(kCars + 0x24, s.ram.read_dword(kOpponent + 0x24));
            const auto bump = [&](uint32_t at, float by) { s.ram.write_dword(at, std::bit_cast<uint32_t>(std::bit_cast<float>(s.ram.read_dword(at)) + by)); };
            if (step == 25) bump(kOpponent + 0x34, 0.3f), bump(kCars + 0x34, -0.1f);
        };
        run(30);
        check(sent() == 1, "a knock that throws the cars apart (1.7 then 7.5) is sent");
        hook = nullptr;
    }
    { // a computer car that rolls over does so on both cabinets, once
        hook = nullptr;
        int orders[2] = {}, left[2] = {};
        const auto roll = [&](Side &s) { s.ram.write_dword(kOpponent, s.ram.read_dword(kOpponent) | 0x10); };
        hook = [&](Side &s, int i) { // the program: an order becomes a roll of 100 ticks
            if (i == 1) for (int o : {0x1c, 0x24}) s.ram.write_dword(kCars + o, s.ram.read_dword(kOpponent + o)); // beside the guest
            if (left[i]) --left[i];
            else if (s.ram.read_dword(kOpponent) & 0x10) left[i] = 100, ++orders[i];
            s.ram.write_dword(kOpponent, s.ram.read_dword(kOpponent) & ~0x10u);
            s.ram.write_word(kOpponent + 0x278, uint16_t(left[i]));
        };
        run(300);
        check(orders[0] == 0 && orders[1] == 0, "no roll without an order");
        roll(b);
        run(300);
        check(orders[0] == 1 && orders[1] == 1 && b.net->pending_hits() == 0, "a car rolled by the guest rolls on the host, once");
        roll(a);
        run(300);
        check(orders[0] == 2 && orders[1] == 2, "a car rolled on the host rolls on the guest, once");
        roll(a), roll(b);
        run(300);
        check(orders[0] == 3 && orders[1] == 3, "a roll both had is not taken again");
        hook = nullptr;
    }
    { // seat 2 goes to its results while seat 1 still races: its car must not leap there
        b.net->race_shown = [] { return !results_pose; };
        float lx = get(a.shared.data() + 0x21c0 + 0x40 + 0x1c), lz = get(a.shared.data() + 0x21c0 + 0x40 + 0x24);
        double leap = 0, last_x = lx, last_z = lz;
        for (int f = 0; f < 240; ++f) {
            if (f == 40) results_pose = true;
            world += tick;
            for (int i = 0; i < 2; ++i) {
                Side &s = *both[i];
                for (int n = s.net->pace(1, i == 0 || !results_pose); n > 0; --n) write_block(s, i + 1), s.board.vblank();
            }
            const float x = get(a.shared.data() + 0x21c0 + 0x40 + 0x1c), z = get(a.shared.data() + 0x21c0 + 0x40 + 0x24);
            leap = std::max(leap, double(std::hypot(x - last_x, z - last_z)));
            last_x = x, last_z = z;
        }
        std::printf("test_net_cabinet: results of the other cabinet, its car moved %.2f at most in a frame, ends %.1f from the pose\n", leap,
                    std::hypot(last_x + 194.3, last_z + 11.0));
        check(leap < 5, "a cabinet that goes to its results: its car does not leap");
        check(std::hypot(last_x + 194.3, last_z + 11.0) > 50, "and is never put on the results' pose");
        results_pose = false;
    }
    b.net->finish();
    for (int i = 0; i < 8; ++i) world += tick, a.net->pace(1, true);
    check(a.net->finished() == 1, "a race over is told to the others");
    b.line.cut = true;
    for (int i = 0; i < 700 && !a.net->lost(); ++i) world += tick, a.net->pace(1, true);
    check(!a.net->lost() && a.net->gone(2) && a.net->present() == 1, "a silent cabinet is given up, the race goes on");
    const int64_t alone = a.net->tick();
    for (int i = 0; i < 100; ++i) {
        world += tick;
        for (int n = a.net->pace(1, true); n > 0; --n) write_block(a, 1), a.board.vblank();
    }
    check(a.net->tick() > alone + 90, "this cabinet still runs");
    check(get(a.shared.data() + 0x21c0 + 0x40 + 0x1c) > 3000, "the car of the cabinet that left is off the track");
    late_word(a.net->round(), a.net->tick() + 5, 10);
    for (int i = 0; i < 20; ++i) {
        world += tick;
        for (int n = a.net->pace(1, true); n > 0; --n) write_block(a, 1), a.board.vblank();
    }
    check(get(a.shared.data() + 0x21c0 + 0x40 + 0x1c) > 3000, "late words of a cabinet that left are not heard");
    { // before the start, the last other cabinet leaving ends the party
        Line l, m;
        l.seat = 1, l.other = &m;
        rt::NetCabinet n(l, 1, 2, [] { return world; });
        l.left = true;
        n.pace(1, false);
        check(n.lost(), "nobody left before the race: the party is over");
    }
    if (failures) return 1;
    std::printf("test_net_cabinet: ok\n");
    return 0;
}
