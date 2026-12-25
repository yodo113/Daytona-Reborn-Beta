// Two (or more) linked cabinets without a window or sound, to measure network
// play: one process per cabinet, over the app's own link (HubLink on
// 127.0.0.1), with a network delay added to what each one sends.
//
//   m2link ROM.zip --seat 1 --players 2 --port 15200 [options] --log a.csv
//   m2link ROM.zip --seat 2 --port 15200 [options] --log b.csv
//
// --solo                    one cabinet, no link: what to compare with
// --delay MS [--jitter MS]  one way, order kept (the relay: about 14 ms)
// --seconds N               how long to run, at the board's 57.5 frames a second
// --course 1|2|3            the host's choice
// --arcade-wait             the arcade's own exchange: each frame waits for data
// --drive 0..255            throttle in the race (autopilot steering); 0: parked
//
// --cars FILE               every car's structure, each frame (binary)
//
// The log has one line a frame: wall clock (us), frame, game mode and step,
// the race clock, whether fresh data came, and each car's id, x, z and speed.
// No ROM data in it beyond positions; still, logs stay local.

#include "app/hub_link.h"
#include "runtime/autopilot.h"
#include "runtime/comm_board.h"
#include "runtime/net_cabinet.h"
#include "runtime/net_opponents.h"
#include "runtime/game_loop.h"
#include "runtime/pc_solo.h"
#include "runtime/rom_import.h"
#include "runtime/wall_guard.h"

#include <bit>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <random>
#include <thread>

namespace {
using Clock = std::chrono::steady_clock;
double now_ms() { return std::chrono::duration<double, std::milli>(Clock::now().time_since_epoch()).count(); }

class Delayed : public rt::LinkTransport {
public:
    Delayed(rt::LinkTransport &link, double delay, double jitter) : link_(link), delay_(delay), jitter_(jitter) {}
    void poll() override {
        const double now = now_ms();
        while (!out_.empty() && out_.front().at <= now) {
            link_.write(out_.front().bytes.data(), int(out_.front().bytes.size()));
            out_.pop_front();
        }
        link_.poll();
    }
    bool rx_open() const override { return link_.rx_open(); }
    bool tx_open() const override { return link_.tx_open(); }
    int read(uint8_t *buf, int max) override { return link_.read(buf, max); }
    bool write(const uint8_t *buf, int n) override {
        if (delay_ <= 0 && jitter_ <= 0) return link_.write(buf, n);
        double at = now_ms() + delay_ + (jitter_ > 0 ? std::uniform_real_distribution<double>(0, jitter_)(rng_) : 0);
        at = std::max(at, last_); // TCP keeps the order
        last_ = at;
        out_.push_back({at, {buf, buf + n}});
        return link_.tx_open();
    }

private:
    struct Out { double at; std::vector<uint8_t> bytes; };
    rt::LinkTransport &link_;
    double delay_, jitter_, last_ = 0;
    std::deque<Out> out_;
    std::mt19937 rng_{12345};
};

class DelayedStates : public rt::StateChannel {
public:
    DelayedStates(rt::StateChannel &link, double delay, double jitter) : link_(link), delay_(delay), jitter_(jitter) {}
    void poll_states() override {
        const double now = now_ms();
        while (!out_.empty() && out_.front().at <= now) {
            link_.send_state(out_.front().to, out_.front().bytes.data(), int(out_.front().bytes.size()));
            out_.pop_front();
        }
        link_.poll_states();
    }
    bool states_open() const override { return link_.states_open(); }
    bool cabinet_left(int seat) const override { return link_.cabinet_left(seat); }
    bool receive_state(int &from, std::vector<uint8_t> &data) override { return link_.receive_state(from, data); }
    void send_state(int to, const uint8_t *data, int n) override {
        ++sent;
        const double at = now_ms() + delay_ + (jitter_ > 0 ? std::uniform_real_distribution<double>(0, jitter_)(rng_) : 0);
        last_ = std::max(at, last_);
        out_.push_back({last_, to, {data, data + n}});
    }
    unsigned sent = 0;

private:
    struct Out { double at; int to; std::vector<uint8_t> bytes; };
    rt::StateChannel &link_;
    double delay_, jitter_, last_ = 0;
    std::deque<Out> out_;
    std::mt19937 rng_{54321};
};
} // namespace

int main(int argc, char **argv) {
    int seat = 1, players = 2, port = 15200, seconds = 60, course = 1, drive = 0xe0;
    double delay = 0, jitter = 0;
    bool arcade_wait = false, solo = false;
    int park = 0;  // --park N: from race tick N, off the throttle, wheel to the wall, at rest
    int chase = 0; // --chase N: from race tick N, runs slowly into the other player's car
    int free_cars = 0; // --free-cars 1: each cabinet's computer cars left alone
    std::string rom, log, cars, pictures; // --pictures PREFIX: one picture (PPM) every 240 race ticks, drawn in software
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const char *v = i + 1 < argc ? argv[i + 1] : "";
        if (a == "--arcade-wait") arcade_wait = true;
        else if (a == "--solo") solo = true;
        else if (a[0] != '-') rom = a;
        else {
            if (a == "--seat") seat = std::atoi(v);
            else if (a == "--players") players = std::atoi(v);
            else if (a == "--port") port = std::atoi(v);
            else if (a == "--delay") delay = std::atof(v);
            else if (a == "--jitter") jitter = std::atof(v);
            else if (a == "--seconds") seconds = std::atoi(v);
            else if (a == "--course") course = std::atoi(v);
            else if (a == "--drive") drive = std::atoi(v);
            else if (a == "--log") log = v;
            else if (a == "--cars") cars = v;
            else if (a == "--pictures") pictures = v;
            else if (a == "--park") park = std::atoi(v);
            else if (a == "--chase") chase = std::atoi(v);
            else if (a == "--free-cars") free_cars = std::atoi(v);
            else { std::fprintf(stderr, "m2link: unknown option %s\n", a.c_str()); return 2; }
            ++i;
        }
    }
    try {
        auto hub = seat == 1 || solo ? app::HubLink::host(uint16_t(solo ? 0 : port), "m2link")
                             : app::HubLink::join("127.0.0.1:" + std::to_string(port), "m2link");
        const double begin = now_ms();
        while (!solo && hub->state() != app::HubLink::State::Started) {
            hub->poll();
            hub->set_ready(true);
            if (seat == 1 && hub->players() >= players) hub->start();
            if (hub->state() == app::HubLink::State::Failed) {
                if (now_ms() - begin > 15000) throw std::runtime_error("no host");
                hub = app::HubLink::join("127.0.0.1:" + std::to_string(port), "m2link");
            }
            if (now_ms() - begin > 20000) throw std::runtime_error("the party did not start");
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        rt::GameLoop game(rt::import_rom_set(rom), false);
        auto &board = game.board();
        if (const char *e = std::getenv("M2_WALL_GUARD"); !(e && *e == '0')) board.guard_walls = true; if (const char *e = std::getenv("M2_PIN_ROLL"); !(e && *e == '0')) board.roll_pinned = true;
        if (pictures.empty()) board.video().set_external_3d(true, true); // no drawing
        rt::PcSolo::configure(board, solo ? 0u : unsigned(hub->seat()));
        Delayed link(*hub, delay, jitter);
        DelayedStates states(*hub, delay, jitter);
        std::unique_ptr<rt::NetCabinet> net;
        rt::NetOpponents opponents;
        opponents.share_rolls = board.roll_pinned;
        float gap = 0;
        if (!solo && arcade_wait) board.set_link(&link);
        else if (!solo) {
            net = std::make_unique<rt::NetCabinet>(states, hub->seat(), hub->players(), now_ms);
            board.set_cabinet(net.get());
            if (const char *e = std::getenv("M2_LINK_TRAFFIC"); !(e && *e == '0')) board.solo_traffic = true; // as the app
            net->keep_off_walls = [&board](const float (&said)[3], uint16_t said_yaw, float (&shown)[3], uint16_t shown_yaw) { // as the app
                if (!board.guard_walls) return;
                const auto wall = [&board](float x, float y, float z) { return board.wall_at(x, y, z); };
                const auto d = rt::wall_guard::aside(wall, {said[0], said[1], said[2], said_yaw}, {shown[0], shown[1], shown[2], shown_yaw});
                shown[0] += d.x, shown[2] += d.z;
            };
        }
        rt::PcSolo menu{rt::RaceCourse(course - 1)};
        rt::Autopilot::Tuning tuning;
        if (const char *r = std::getenv("M2_AUTOPILOT_RAM")) tuning.ram = float(std::atof(r)); // units: push nearby cars aside
        if (const char *t = std::getenv("M2_AUTOPILOT_TUNING")) std::sscanf(t, "%f,%f", &tuning.steer_gain, &tuning.lookahead);
        rt::Autopilot pilot(tuning);
        std::FILE *out = log.empty() ? nullptr : std::fopen(log.c_str(), "w");
        std::FILE *ram = log.empty() ? nullptr : std::fopen((log + ".ram").c_str(), "wb");
        std::FILE *all = cars.empty() ? nullptr : std::fopen(cars.c_str(), "wb");
        const double frame_ms = 1000.0 / rt::GameLoop::kFrameHz, start = now_ms();
        double due = start;
        uint64_t raced = 0;
        int last_mode = -1, last_step = -1;
        while (now_ms() - start < seconds * 1000.0) {
            while (now_ms() < due) {
                net ? states.poll_states() : link.poll();
                std::this_thread::sleep_for(std::chrono::microseconds(500));
            }
            due = std::max(due + frame_ms, now_ms() - 3 * frame_ms);
            const rt::CommBoard *cb = nullptr;
            int due_ticks = net ? net->pace(1, rt::PcSolo::in_race(board)) : 1;
            if (out && net && due_ticks != 1 && net->phase() == rt::NetCabinet::Phase::Race)
                std::printf("seat %d: tick %lld: %d ticks\n", hub->seat(), (long long)net->tick(), due_ticks);
            for (; due_ticks > 0; --due_ticks) {
            const int mode = board.read_byte(0x5010a0), step = board.read_byte(0x5010f8);
            if (mode != last_mode || step != last_step)
                std::printf("seat %d: %7.2f s frame %5llu mode %d step %d\n", hub->seat(), (now_ms() - start) / 1000,
                            (unsigned long long)game.frames(), mode, step);
            last_mode = mode, last_step = step;
            rt::Inputs in{};
            cb = board.comm_board();
            if (mode == 22) {
                ++raced;
                if (drive > 0) in = pilot.drive(board), in.accel = uint8_t(std::min<int>(in.accel, drive));
                if (park && raced > uint64_t(park)) {
                    in = {};
                    in.steer = 0xa0;
                    if (raced > uint64_t(park) + 120) in.brake = 0xe0;
                }
                if (chase && raced > uint64_t(chase)) {
                    auto f = [&](uint32_t a) { return std::bit_cast<float>(board.read_dword(a)); };
                    const float dx = f(0x505480 + 0x1c) - f(0x505180 + 0x1c), dz = f(0x505480 + 0x24) - f(0x505180 + 0x24);
                    const float vx = f(0x505180 + 0xa8), vz = f(0x505180 + 0xb0), v = std::hypot(vx, vz);
                    static float hx = 1, hz = 0;
                    if (v > 0.03f) hx = vx / v, hz = vz / v;
                    const float angle = std::atan2(hx * dz - hz * dx, hx * dx + hz * dz), d = std::hypot(dx, dz);
                    if (d < 60 && std::fabs(angle) < 1.2f) {
                        in.steer = uint8_t(std::clamp(128.f - angle * 57.3f * 2.f, 32.f, 224.f));
                        const float want = d > 25 ? 0.5f : 0.25f;
                        in.accel = v < want ? 0x80 : 0, in.brake = v > want + 0.1f ? 0xe0 : 0;
                    }
                }
            } else if (!raced && !cb) {
                in = menu.input(board);
            } else if (!raced && cb->link() == rt::CommBoard::Link::Up) {
                in = menu.input(board);
                if (mode != 18 && game.frames() % 32 < 5) in.in0 &= 0xef;
            }
            game.run_frame(in);
            if (net && free_cars < 1) opponents.after_frame(board, *net), gap = std::max(gap, opponents.last_gap());
            (void)board.take_sound_bytes();
            if (!pictures.empty() && mode == 22 && raced % 240 == 1) {
                const auto &px = game.screen();
                const size_t w = px.size() / 384;
                if (std::FILE *f = std::fopen((pictures + "-" + std::to_string(raced) + ".ppm").c_str(), "wb")) {
                    std::fprintf(f, "P6 %zu 384 255\n", w);
                    for (size_t i = 0; i < w * 384; ++i) {
                        const uint8_t rgb[3] = {uint8_t(px[i] >> 16), uint8_t(px[i] >> 8), uint8_t(px[i])};
                        std::fwrite(rgb, 3, 1, f);
                    }
                    std::fclose(f);
                }
            }
            if (all && mode == 22 && raced < 2400) { // every car's whole structure
                const uint32_t head[4] = {uint32_t(net ? net->tick() : raced), board.read_dword(0x501080), board.read_dword(0x540058), 0};
                std::fwrite(head, 16, 1, all);
                for (uint32_t a = 0; a < 0x300 * 20; a += 4) { const uint32_t v = board.read_dword(0x505180 + a); std::fwrite(&v, 4, 1, all); }
            }
            if (out && mode == 22) {
                std::fprintf(out, "%.3f,%llu,%d,%d,%u,%u,%d", now_ms(), (unsigned long long)(net ? net->tick() : game.frames()), mode, step,
                             board.read_dword(0x5010b0), board.read_dword(0x501090), cb ? int(cb->link()) : 0);
                for (unsigned k = 0; k < 40; ++k) {
                    const uint32_t car = 0x505180 + 0x300 * k;
                    auto f = [&](uint32_t o) { return std::bit_cast<float>(board.read_dword(car + o)); };
                    std::fprintf(out, ",%u,%.3f,%.3f,%.4f,%x", board.read_byte(car + 4), f(0x1c), f(0x24), f(0x34),
                                 board.read_dword(car));
                }
                std::fputc('\n', out);
                // the exchange itself: own block (0x1a12000) and the received ones
                if (ram) {
                    const double t = now_ms();
                    const uint32_t mark[4] = {uint32_t(game.frames()), board.read_dword(0x540000), board.read_dword(0x540030), board.read_dword(0x540058)};
                    std::fwrite(&t, 8, 1, ram);
                    std::fwrite(mark, 16, 1, ram);
                    for (uint32_t a = 0; a < 0x380; a += 4) { const uint32_t v = board.read_dword(0x1a12000 + a); std::fwrite(&v, 4, 1, ram); }
                    for (uint32_t a = 0; a < 0x600; a += 4) { const uint32_t v = board.read_dword(0x505180 + a); std::fwrite(&v, 4, 1, ram); }
                }
            }
            }
            if (net && net->lost()) { std::printf("seat %d: party lost\n", hub->seat()); break; }
            cb = board.comm_board();
            if (cb && cb->link() == rt::CommBoard::Link::Lost) { std::printf("seat %d: link lost\n", hub->seat()); break; }
        }
        std::printf("seat %d: %llu frames in %.1f s, %llu in the race\n", hub->seat(), (unsigned long long)game.frames(),
                    (now_ms() - start) / 1000, (unsigned long long)raced);
        if (out) std::fclose(out);
        if (ram) std::fclose(ram);
        if (all) std::fclose(all);
        board.set_link(nullptr);
    } catch (const std::exception &e) {
        std::fprintf(stderr, "m2link: %s\n", e.what());
        return 1;
    }
    return 0;
}
