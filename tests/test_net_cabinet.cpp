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
#include <deque>
#include <map>
#include <memory>

namespace {
int failures = 0;
void check(bool ok, const char *what) {
    if (!ok) std::fprintf(stderr, "FAIL: %s\n", what), ++failures;
}
double world = 0; // ms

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
