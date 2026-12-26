// Tests of the network race without a hand on the PC: M2_NET_TEST=FOLDER.
// The host hosts, writes its party code to FOLDER/code.txt and starts when
// M2_NET_TEST_PLAYERS (2) are there; an autopilot drives; each window saves a
// picture of what it shows every 4 seconds (2 s in menus) and a line of
// figures a second. M2_NET_TEST_LEAVE=N: this game closes N seconds into the
// second race (M2_NET_TEST_LEAVE_RACE). M2_NET_TEST_END=N: closes N seconds after the launch anyway.
// M2_NET_TEST_HAND=1: a person drives this game, not the autopilot.
// M2_NET_TEST_PICTURES=0: figures only, no picture. Pictures come every 0.5 s
// over the first 10 s of a race and the 8 s after the race screen changes.
// During a race, NAME-voitures.csv (every car) and NAME-recus.csv (what came
// from each other cabinet) get a line at every race tick.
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
        if (t->log) std::fprintf(t->log, "s,ecran,course,tic,mode,images,tics,moi_x,moi_z,autre_x,autre_z,distance,detail,arretes,age,aller_retour,voitures,fenetre\n");
        return t;
    }
    ~NetTest() { if (log) std::fclose(log); if (all) std::fclose(all); if (seen) std::fclose(seen); }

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
        // closer pictures over the first 10 s of a race and the 8 s after
        // the race screen changes (results)
        const bool close = (race_since >= 0 && s - race_since < 10) || (mode_changed_ >= 0 && s - mode_changed_ < 8);
        next_picture_ = s + (close ? 0.5 : menus ? 2 : 4);
        return true;
    }
    std::string picture_path(double s) const {
        char n[32];
        std::snprintf(n, sizeof n, "-%06.1f.bmp", s);
        return dir + "/" + name + n;
    }
    // every car, at every race tick (the tick is the same instant on every
    // PC): FOLDER/NAME-voitures.csv, read in this game's race memory, i.e.
    // what this game simulates and draws. FOLDER/NAME-recus.csv: for each
    // other cabinet, what came over the network and what was made of it.
    template <class Board> void cars(double s, Board &b, const rt::NetCabinet &net) {
        if (net.tick() == last_car_tick_) return;
        last_car_tick_ = net.tick();
        if (!all) {
            all = std::fopen((dir + "/" + name + "-voitures.csv").c_str(), "w");
            if (all) std::fprintf(all, "s,tic,voiture,octet4,etat,x,y,z,vitesse,angle138,angle130,octet71,lien120,lien2e0,vx,vz,cap_deplacement,detail\n");
        }
        if (!seen) {
            seen = std::fopen((dir + "/" + name + "-recus.csv").c_str(), "w");
            if (seen) std::fprintf(seen, "s,tic,siege,tic_source,age,etats,parti,recu_x,recu_y,recu_z,recu_vitesse,recu_a28,recu_a2a,recu_a2c,recu_vx,recu_vz,predit_x,predit_z,reste_x,reste_z,donne_x,donne_z\n");
        }
        if (all) {
            const unsigned total = std::min(b.read_dword(0x501080), 40u);
            for (unsigned k = 0; k < total; ++k) {
                const uint32_t a = 0x505180 + 0x300 * k;
                const auto f = [&](uint32_t o) { return std::bit_cast<float>(b.read_dword(a + o)); };
                const float x = f(0x1c), z = f(0x24);
                float vx = 0, vz = 0;
                if (prev_tick_[k] >= 0 && net.tick() > prev_tick_[k]) {
                    const float span = float(net.tick() - prev_tick_[k]);
                    vx = (x - prev_x_[k]) / span, vz = (z - prev_z_[k]) / span;
                }
                prev_x_[k] = x, prev_z_[k] = z, prev_tick_[k] = net.tick();
                // direction of travel, 65536 a turn like the game's angles
                const int course = (vx * vx + vz * vz > 1e-6f) ? int(std::lround(std::atan2(vx, vz) * 32768.0 / 3.14159265358979)) & 0xffff : -1;
                std::fprintf(all, "%.3f,%lld,%u,%d,%08x,%.3f,%.3f,%.3f,%.4f,%d,%d,%d,%08x,%08x,%.4f,%.4f,%d,%d\n", s, (long long)net.tick(), k, int(b.read_byte(a + 4)), b.read_dword(a),
                             x, f(0x20), z, f(0x34), int(b.read_dword(a + 0x138) & 0xffff), int(b.read_dword(a + 0x130) & 0xffff), int(b.read_byte(a + 0x71)),
                             b.read_dword(0x1a12120 + 4 * k), b.read_dword(0x1a122e0 + 4 * k), vx, vz, course,
                             int(b.read_byte(a + 0xd0))); // detail: 0 = not drawn (enhance.cpp)
            }
        }
        if (seen) {
            for (int k = 1; k <= net.count(); ++k) {
                if (k == net.seat()) continue;
                const auto &v = net.seen(k);
                if (v.tick != net.tick() && v.tick != net.tick() - 1) continue; // not built at this tick
                std::fprintf(seen, "%.3f,%lld,%d,%lld,%.2f,%d,%d,%.3f,%.3f,%.3f,%.4f,%u,%u,%u,%.4f,%.4f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f\n", s, (long long)net.tick(), k,
                             (long long)v.from_tick, v.age, v.samples, int(v.gone), v.rx, v.ry, v.rz, v.rspeed, unsigned(v.r28), unsigned(v.r2a), unsigned(v.r2c),
                             v.rvx, v.rvz, v.px, v.pz, v.ex, v.ez, v.nx, v.nz);
            }
        }
        if (s >= next_flush_) {
            next_flush_ = s + 1;
            if (all) std::fflush(all);
            if (seen) std::fflush(seen);
        }
    }
    // FOLDER/NAME-chocs.csv: each knock on a computer car, as this game saw it
    void knocks(double s, rt::NetCabinet &net) {
        if (net.knock_notes.empty()) return;
        if (!knock_log) {
            knock_log = std::fopen((dir + "/" + name + "-chocs.csv").c_str(), "w");
            if (knock_log) std::fprintf(knock_log, "s,course,tic,quoi,siege,numero,voiture,distance,tic_choc_ou_applique\n");
        }
        for (const auto &k : net.knock_notes)
            if (knock_log)
                std::fprintf(knock_log, "%.3f,%d,%lld,%s,%d,%u,%d,%.2f,%lld\n", s, races, (long long)k.tick, k.what, k.seat, k.seq, k.car, k.dist, (long long)k.at);
        net.knock_notes.clear();
        if (knock_log) std::fflush(knock_log);
    }
    template <class Board> void line(double s, const char *screen, Board *board, const rt::NetCabinet *net) {
        ++pictures_;
        if (board) {
            const int mode = int(board->read_byte(0x5010a0));
            if (mode_ >= 0 && mode != mode_) mode_changed_ = s;
            mode_ = mode;
        }
        if (board && net && net->phase() == rt::NetCabinet::Phase::Race) cars(s, *board, *net);
        if (net) knocks(s, const_cast<rt::NetCabinet &>(*net));
        if (s < next_line_ || !log) return;
        next_line_ = s + 1;
        std::fprintf(log, "%.2f,%s,%d", s, screen, races);
        if (board && net) {
            const auto f = [&](uint32_t a) { return std::bit_cast<float>(board->read_dword(a)); };
            const float x = f(0x50519c), z = f(0x5051a4), ox = f(0x50549c), oz = f(0x5054a4);
            int still = 0;
            const unsigned total = std::min(board->read_dword(0x501080), 40u);
            for (unsigned k = board->read_byte(0x540027); k < total; ++k) still += f(0x505180 + 0x300 * k + 0x34) < 0.2f;
            std::fprintf(log, ",%lld,%d,%d,%lld,%.1f,%.1f,%.1f,%.1f,%.1f,%d,%d,%.1f,%.1f", (long long)net->tick(), int(board->read_byte(0x5010a0)), pictures_,
                         (long long)(net->tick() - last_tick_), x, z, ox, oz, std::hypot(x - ox, z - oz), int(board->read_byte(0x505480 + 0xd0)), still,
                         net->worst_age(), net->round_trip());
            last_tick_ = net->tick();
            std::fprintf(log, ",%u,%s", board->read_dword(0x501080), window.c_str()); // the cars this game runs and draws; its window
        }
        std::fputc('\n', log);
        std::fflush(log);
        pictures_ = 0;
    }

    bool guest = false, hosted = false, hand = false, pictures = true;
    int length = 0, players = 2, leave = 0, leave_race = 2, end = 600, races = 0;
    double lobby_since = -1, race_since = -1;
    std::string dir, name;
    // the window, as the game last saw it: c hidden, r minimized, m covered
    // (occluded), f without the focus; "-" shown and in front
    std::string window = "-";
    rt::Autopilot pilot;
    std::FILE *log = nullptr, *all = nullptr, *seen = nullptr, *knock_log = nullptr;

private:
    std::string told_;
    std::string saved_invite_;
    double next_picture_ = 0, next_line_ = 0, next_flush_ = 0;
    int64_t last_car_tick_ = -1;
    int mode_ = -1;
    double mode_changed_ = -1;
    float prev_x_[40] = {}, prev_z_[40] = {};
    int64_t prev_tick_[40] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
                              -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
    int pictures_ = 0;
    long long last_tick_ = 0;
};

} // namespace app
