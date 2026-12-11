// Tests of the network race without a hand on the PC: M2_NET_TEST=FOLDER.
// The host hosts, writes its party code to FOLDER/code.txt and starts when
// M2_NET_TEST_PLAYERS (2) are there; an autopilot drives; each window saves a
// picture of what it shows every 4 seconds (2 s in menus) and a line of
// figures a second. M2_NET_TEST_LEAVE=N: this game closes N seconds into the
// second race (M2_NET_TEST_LEAVE_RACE). M2_NET_TEST_END=N: closes N seconds after the launch anyway.
// M2_NET_TEST_HAND=1: a person drives this game, not the autopilot.
// M2_NET_TEST_PICTURES=0: figures only, no picture.
// Only the window's own picture is saved; nothing outside this game is read.
#pragma once

#include "runtime/autopilot.h"
#include "runtime/net_cabinet.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

namespace app {

struct NetTest {
    static std::unique_ptr<NetTest> from_environment(bool guest) {
        const char *dir = std::getenv("M2_NET_TEST");
        if (!dir || !*dir) return nullptr;
        auto t = std::make_unique<NetTest>();
        const auto number = [](const char *name, int otherwise) { const char *v = std::getenv(name); return v && *v ? std::atoi(v) : otherwise; };
        t->length = std::clamp(number("M2_NET_TEST_LENGTH", 0), 0, 2);
        t->guest = guest, t->dir = dir;
        t->players = number("M2_NET_TEST_PLAYERS", 2), t->leave = number("M2_NET_TEST_LEAVE", 0), t->leave_race = number("M2_NET_TEST_LEAVE_RACE", 2), t->end = number("M2_NET_TEST_END", 600);
        t->hand = number("M2_NET_TEST_HAND", 0) != 0, t->pictures = number("M2_NET_TEST_PICTURES", 1) != 0;
        t->name = std::string(guest ? "invite" : "hote") + (std::getenv("M2_NET_TEST_NAME") ? std::getenv("M2_NET_TEST_NAME") : "");
        t->log = std::fopen((t->dir + "/" + t->name + ".csv").c_str(), "w");
        if (t->log) std::fprintf(t->log, "s,ecran,course,tic,mode,images,tics,moi_x,moi_z,autre_x,autre_z,distance,detail,arretes,age,aller_retour\n");
        return t;
    }
    ~NetTest() { if (log) std::fclose(log); if (all) std::fclose(all); }

    void code(const std::string &c) {
        if (guest || c.empty() || c == told_) return;
        told_ = c;
        if (std::FILE *f = std::fopen((dir + "/code.txt").c_str(), "w")) std::fputs(c.c_str(), f), std::fclose(f);
    }
    void invitation(const std::string &url) {
        if (url.empty() || url == saved_invite_) return;
        if (std::FILE *f = std::fopen((dir + "/invitation.txt").c_str(), "w")) {
            std::fputs(url.c_str(), f);
            std::fclose(f);
            saved_invite_ = url;
        }
    }
    bool picture_due(double s, bool menus) {
        if (!pictures || s < next_picture_) return false;
        next_picture_ = s + (menus ? 2 : 4);
        return true;
    }
    std::string picture_path(double s) const {
        char n[32];
        std::snprintf(n, sizeof n, "-%04d.bmp", int(s));
        return dir + "/" + name + n;
    }
    // every car, once a second: FOLDER/NAME-voitures.csv
    template <class Board> void cars(double s, Board &b, const rt::NetCabinet &net) {
        if (!all) all = std::fopen((dir + "/" + name + "-voitures.csv").c_str(), "w");
        if (!all) return;
        const unsigned total = std::min(b.read_dword(0x501080), 40u);
        for (unsigned k = 0; k < total; ++k) {
            const uint32_t a = 0x505180 + 0x300 * k;
            const auto f = [&](uint32_t o) { return std::bit_cast<float>(b.read_dword(a + o)); };
            std::fprintf(all, "%.1f,%lld,%u,%d,%08x,%.1f,%.1f,%.1f,%.3f,%d,%d,%d,%08x,%08x\n", s, (long long)net.tick(), k, int(b.read_byte(a + 4)), b.read_dword(a),
                         f(0x1c), f(0x20), f(0x24), f(0x34), int(b.read_dword(a + 0x138) & 0xffff), int(b.read_dword(a + 0x130) & 0xffff), int(b.read_byte(a + 0x71)),
                         b.read_dword(0x1a12120 + 4 * k), b.read_dword(0x1a122e0 + 4 * k));
        }
        std::fflush(all);
    }
    template <class Board> void line(double s, const char *screen, Board *board, const rt::NetCabinet *net) {
        ++pictures_;
        if (s < next_line_ || !log) return;
        next_line_ = s + 1;
        std::fprintf(log, "%.2f,%s,%d", s, screen, races);
        if (board && net) {
            if (net->phase() == rt::NetCabinet::Phase::Race) cars(s, *board, *net);
            const auto f = [&](uint32_t a) { return std::bit_cast<float>(board->read_dword(a)); };
            const float x = f(0x50519c), z = f(0x5051a4), ox = f(0x50549c), oz = f(0x5054a4);
            int still = 0;
            const unsigned total = std::min(board->read_dword(0x501080), 40u);
            for (unsigned k = board->read_byte(0x540027); k < total; ++k) still += f(0x505180 + 0x300 * k + 0x34) < 0.2f;
            std::fprintf(log, ",%lld,%d,%d,%lld,%.1f,%.1f,%.1f,%.1f,%.1f,%d,%d,%.1f,%.1f", (long long)net->tick(), int(board->read_byte(0x5010a0)), pictures_,
                         (long long)(net->tick() - last_tick_), x, z, ox, oz, std::hypot(x - ox, z - oz), int(board->read_byte(0x505480 + 0xd0)), still,
                         net->worst_age(), net->round_trip());
            last_tick_ = net->tick();
        }
        std::fputc('\n', log);
        std::fflush(log);
        pictures_ = 0;
    }

    bool guest = false, hosted = false, hand = false, pictures = true;
    int length = 0, players = 2, leave = 0, leave_race = 2, end = 600, races = 0;
    double lobby_since = -1, race_since = -1;
    std::string dir, name;
    rt::Autopilot pilot;
    std::FILE *log = nullptr, *all = nullptr;

private:
    std::string told_;
    std::string saved_invite_;
    double next_picture_ = 0, next_line_ = 0;
    int pictures_ = 0;
    long long last_tick_ = 0;
};

} // namespace app
