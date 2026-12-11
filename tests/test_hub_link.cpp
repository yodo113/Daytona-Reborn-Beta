// Link play in a star (src/app/hub_link.cpp): three cabinets on this PC over
// real TCP sockets (127.0.0.1, a free port). Checks party codes, the lobby,
// refusals (another game version, a race already started), the ring the host
// relays (1 -> 2 -> 3 -> 1, large writes whole), the arcade communication
// board coming up through it with three cabinets, a guest leaving (every
// cabinet loses the link) and the host leaving (the guest knows at once).

#include "app/hub_link.h"
#include "runtime/comm_board.h"

#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {
int failures = 0;
void check(bool ok, const char *what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

using app::HubLink;

template <class Done> bool pump(std::vector<HubLink *> links, Done done, int ms = 3000) {
    for (int t = 0; t < ms; ++t) {
        for (auto *l : links) l->poll();
        if (done()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

bool everyone_ready(std::vector<HubLink *> links) {
    if (!pump(links, [&] {
        for (auto *link : links)
            if (link->state() != HubLink::State::Lobby || link->setup() != links.front()->setup()) return false;
        return true;
    })) return false;
    for (auto *link : links) link->set_ready(true);
    return pump(links, [&] {
        for (auto *link : links)
            if (link->ready_count() != int(links.size())) return false;
        return true;
    });
}

std::vector<uint8_t> drain(HubLink &l, std::vector<HubLink *> all, size_t want) {
    std::vector<uint8_t> got;
    pump(all, [&] {
        uint8_t buf[4096];
        int n;
        while ((n = l.read(buf, sizeof buf)) > 0) got.insert(got.end(), buf, buf + n);
        return got.size() >= want;
    });
    return got;
}
} // namespace

int main() {
    // ---- party codes ----
    {
        const uint32_t ip = (192u << 24) | (168u << 16) | (1u << 8) | 42u;
        const std::string code = HubLink::encode_code(ip, 15112);
        check(code.size() == 14 && code.rfind("DR-", 0) == 0 && code[8] == '-', "code shape DR-XXXXX-XXXXX");
        std::string host;
        uint16_t port = 0;
        check(HubLink::decode_code(code, host, port) && host == "192.168.1.42" && port == 15112, "code round trip");
        std::string lower = code;
        for (char &c : lower) c = char(std::tolower((unsigned char)c));
        check(HubLink::decode_code("  " + lower + " ", host, port) && host == "192.168.1.42", "lower case, spaces");
        check(HubLink::decode_code("daytona-reborn://join/" + code + "/", host, port) && port == 15112, "join link");
        check(HubLink::decode_code("example.lan:4000", host, port) && host == "example.lan" && port == 4000, "host:port");
        check(!HubLink::decode_code("DR-12345", host, port), "short code refused");
        check(!HubLink::decode_code("nonsense", host, port), "nonsense refused");
        check(HubLink::local_ipv4() != 0, "a local address");
    }

    // ---- lobby ----
    auto host = HubLink::host(0, "test-1.0", 2);
    check(host->state() == HubLink::State::Lobby && host->port() != 0, "host listens");
    const std::string here = "127.0.0.1:" + std::to_string(host->port());
    auto g2 = HubLink::join(here, "test-1.0");
    check(pump({host.get(), g2.get()}, [&] { return g2->state() == HubLink::State::Lobby && host->players() == 2; }),
          "first guest in the lobby");
    check(g2->seat() == 2, "first guest is cabinet 2");
    auto g3 = HubLink::join(HubLink::encode_code(0x7f000001, host->port()), "test-1.0");
    check(pump({host.get(), g2.get(), g3.get()}, [&] { return g3->state() == HubLink::State::Lobby && g2->players() == 3; }),
          "second guest (party code) in the lobby, everyone told");
    auto other = HubLink::join(here, "test-2.0");
    check(pump({host.get(), g2.get(), g3.get(), other.get()}, [&] { return other->state() == HubLink::State::Rejected; }),
          "another game version is refused");
    check(other->host_version() == "test-1.0" && !other->error().empty(), "the refusal names the host's version");
    other.reset();
    pump({host.get(), g2.get(), g3.get()}, [&] { return false; }, 50);
    check(host->players() == 3, "a refused player does not count");

    // ---- start ----
    host->set_setup({2, 0, true}); // the arcade's ring
    check(!host->start(), "waiting players keep their lobby");
    check(everyone_ready({host.get(), g2.get(), g3.get()}), "ready on all three screens");
    g3->set_ready(false);
    check(pump({host.get(), g2.get(), g3.get()}, [&] { return host->ready_count() == 2; }), "guest withdrew");
    check(!host->start(), "withdrawal prevents launch");
    host->set_setup({1, 0, true});
    check(pump({host.get(), g2.get(), g3.get()}, [&] { return !g2->ready() && host->ready_count() == 0; }),
          "changing the race clears confirmations");
    host->set_setup({2, 0, true});
    check(everyone_ready({host.get(), g2.get(), g3.get()}) && host->start(), "host starts");
    std::vector<HubLink *> all{host.get(), g2.get(), g3.get()};
    check(pump(all, [&] { return g2->state() == HubLink::State::Started && g3->state() == HubLink::State::Started; }),
          "guests started");
    check(g2->seat() == 2 && g3->seat() == 3 && g3->players() == 3 && g2->game_length() == 2, "seats, count, race length");
    auto late = HubLink::join(here, "test-1.0");
    all.push_back(late.get());
    check(pump(all, [&] { return late->state() == HubLink::State::Rejected; }), "late player refused once started");
    all.pop_back();
    late.reset();

    // ---- the ring: 1 -> 2 -> 3 -> 1 ----
    const uint8_t a[] = {'A', 'B'}, b[] = {'C'}, c[] = {'D', 'E', 'F'};
    check(host->write(a, 2) && g2->write(b, 1) && g3->write(c, 3), "writes");
    check(drain(*g2, all, 2) == std::vector<uint8_t>{'A', 'B'}, "host -> cabinet 2");
    check(drain(*g3, all, 1) == std::vector<uint8_t>{'C'}, "cabinet 2 -> cabinet 3");
    check(drain(*host, all, 3) == std::vector<uint8_t>{'D', 'E', 'F'}, "cabinet 3 -> host");
    std::vector<uint8_t> big(200000);
    for (size_t i = 0; i < big.size(); ++i) big[i] = uint8_t(i * 7 + 3);
    check(g2->write(big.data(), int(big.size())), "large write");
    check(drain(*g3, all, big.size()) == big, "large write arrives whole and in order");

    // ---- the arcade board over it ----
    {
        std::vector<uint8_t> r1(0x4000), r2(0x4000), r3(0x4000);
        rt::CommBoard b1(r1.data()), b2(r2.data()), b3(r3.data());
        b1.set_transport(host.get());
        b2.set_transport(g2.get());
        b3.set_transport(g3.get());
        b1.fg_w(1);
        b2.fg_w(0);
        b3.fg_w(0);
        for (auto *board : {&b1, &b2, &b3}) board->cn_w(1);
        pump(all, [&] {
            for (auto *board : {&b1, &b2, &b3}) board->vblank();
            return b1.link() == rt::CommBoard::Link::Up && b2.link() == rt::CommBoard::Link::Up &&
                   b3.link() == rt::CommBoard::Link::Up && b1.count() == 3;
        });
        check(b1.link() == rt::CommBoard::Link::Up && b2.link() == rt::CommBoard::Link::Up && b3.link() == rt::CommBoard::Link::Up,
              "communication boards linked through the host");
        check(b1.count() == 3 && b2.count() == 3 && b3.count() == 3 && b1.id() == 1, "three cabinets, the host first");
        check(b2.id() != b3.id() && b2.id() >= 2 && b3.id() >= 2, "each guest its own number");

        // ---- a guest leaves ----
        b3.set_transport(nullptr);
        g3.reset();
        all = {host.get(), g2.get()};
        pump(all, [&] {
            b1.vblank();
            b2.vblank();
            return host->state() == HubLink::State::Lost && g2->state() == HubLink::State::Lost &&
                   b1.link() == rt::CommBoard::Link::Lost && b2.link() == rt::CommBoard::Link::Lost;
        });
        check(host->state() == HubLink::State::Lost && g2->state() == HubLink::State::Lost, "a guest leaving: everyone lost");
        check(b1.link() == rt::CommBoard::Link::Lost && b2.link() == rt::CommBoard::Link::Lost, "the boards see the link lost");
        b1.set_transport(nullptr);
        b2.set_transport(nullptr);
    }

    // ---- the host leaves a race: the guest learns it at once, with no wait ----
    {
        auto h = HubLink::host(0, "test-1.0");
        auto g = HubLink::join("127.0.0.1:" + std::to_string(h->port()), "test-1.0");
        check(pump({h.get(), g.get()}, [&] { return h->players() == 2; }), "a second party");
        h->set_setup({0, 0, true}); // the arcade's ring
        check(everyone_ready({h.get(), g.get()}) && h->start(), "second party starts");
        check(pump({h.get(), g.get()}, [&] { return g->state() == HubLink::State::Started; }), "second party started");
        std::vector<uint8_t> rh(0x4000), rg(0x4000);
        rt::CommBoard bh(rh.data()), bg(rg.data());
        bh.set_transport(h.get());
        bg.set_transport(g.get());
        bh.fg_w(1);
        bg.fg_w(0);
        bh.cn_w(1);
        bg.cn_w(1);
        pump({h.get(), g.get()}, [&] {
            bh.vblank();
            bg.vblank();
            return bh.link() == rt::CommBoard::Link::Up && bg.link() == rt::CommBoard::Link::Up;
        });
        check(bg.link() == rt::CommBoard::Link::Up, "second party linked");
        bh.set_transport(nullptr);
        h.reset(); // the host's game closes
        const auto t0 = std::chrono::steady_clock::now();
        pump({g.get()}, [&] {
            bg.vblank();
            bg.fg_r();
            return g->state() == HubLink::State::Lost && bg.link() == rt::CommBoard::Link::Lost;
        });
        const auto waited = std::chrono::steady_clock::now() - t0;
        check(g->state() == HubLink::State::Lost && g->error() == "L'hôte a quitté la partie.", "the guest is told the host left");
        check(bg.link() == rt::CommBoard::Link::Lost, "the guest's board sees the link lost");
        check(waited < std::chrono::milliseconds(1000), "no frame-sync wait once the host is gone");
        // what the guest's game then reads each frame: no data, no stall
        const auto t1 = std::chrono::steady_clock::now();
        for (int i = 0; i < 60; ++i) {
            g->poll();
            bg.vblank();
            bg.fg_r();
        }
        check(std::chrono::steady_clock::now() - t1 < std::chrono::milliseconds(200), "a second of frames after: no stall");
        bg.set_transport(nullptr);
    }

    // ---- protocol 2: the host's choices, states between seats, back to the lobby ----
    {
        auto h = HubLink::host(0, "test-1.0");
        const std::string at = "127.0.0.1:" + std::to_string(h->port());
        auto g = HubLink::join(at, "test-1.0");
        check(pump({h.get(), g.get()}, [&] { return h->players() == 2; }), "states: the second cabinet");
        auto k = HubLink::join(at, "test-1.0");
        const std::vector<HubLink *> all3 = {h.get(), g.get(), k.get()};
        check(pump(all3, [&] { return h->players() == 3; }), "states: the third cabinet");
        h->set_setup({2, 1, false});
        check(pump(all3, [&] { return g->setup().length == 2 && k->setup().course == 1; }), "the lobby shows the host's race");
        for (int race = 0; race < 2; ++race) { // a second race in the same party
            check(everyone_ready(all3) && h->start(), "states: start");
            check(pump(all3, [&] { return g->state() == HubLink::State::Started && k->state() == HubLink::State::Started; }), "states: started");
            check(g->setup() == h->setup(), "the race is the host's");
            const uint8_t word[3] = {1, 2, uint8_t(race)};
            g->send_state(0, word, 3); // seat 2 to everyone, then to the host only
            g->send_state(1, word, 2);
            h->send_state(3, word, 1); // the host to seat 3 only
            int from = 0, to_host = 0, to_third = 0, to_second = 0;
            std::vector<uint8_t> m;
            pump(all3, [&] {
                while (h->receive_state(from, m)) to_host += from == 2 ? int(m.size()) : 100;
                while (k->receive_state(from, m)) to_third += from * 10 + int(m.size());
                while (g->receive_state(from, m)) ++to_second;
                return to_host >= 5 && to_third >= 34;
            });
            check(to_host == 5 && to_third == 23 + 11 && to_second == 0, "states reach the seats they are for, with who speaks");
            check(!g->regroup() && h->regroup(), "only the host ends the race");
            check(pump(all3, [&] { return g->state() == HubLink::State::Lobby && k->state() == HubLink::State::Lobby; }), "everyone back in the lobby");
            check(h->players() == 3, "nobody lost on the way");
        }
    }

    // ---- protocol 2: who leaves does not stop the others ----
    {
        auto h = HubLink::host(0, "test-1.0");
        const std::string at = "127.0.0.1:" + std::to_string(h->port());
        auto g = HubLink::join(at, "test-1.0");
        check(pump({h.get(), g.get()}, [&] { return h->players() == 2; }), "leaving: the second cabinet");
        auto k = HubLink::join(at, "test-1.0");
        check(pump({h.get(), g.get(), k.get()}, [&] { return h->players() == 3; }), "leaving: the third cabinet");
        check(everyone_ready({h.get(), g.get(), k.get()}) && h->start(), "leaving: start");
        check(pump({h.get(), g.get(), k.get()}, [&] { return g->state() == HubLink::State::Started && k->state() == HubLink::State::Started; }), "leaving: started");
        const int gone = g->seat(), stays = k->seat();
        g.reset();
        check(pump({h.get(), k.get()}, [&] { return h->cabinet_left(gone) && k->cabinet_left(gone); }), "everyone knows who left");
        check(h->state() == HubLink::State::Started && k->state() == HubLink::State::Started && !h->cabinet_left(stays), "the race goes on");
        const uint8_t word[2] = {7, 8};
        h->send_state(stays, word, 2);
        k->send_state(1, word, 2);
        int from = 0;
        std::vector<uint8_t> m;
        check(pump({h.get(), k.get()}, [&] { return k->receive_state(from, m); }) && from == 1, "the host still reaches the third seat");
        check(pump({h.get(), k.get()}, [&] { return h->receive_state(from, m); }) && from == stays, "which still speaks as itself");
        check(h->regroup() && pump({h.get(), k.get()}, [&] { return k->state() == HubLink::State::Lobby; }), "back to the lobby, two of them");
        check(h->players() == 2 && !h->cabinet_left(gone), "a clean lobby");
        check(everyone_ready({h.get(), k.get()}) && h->start() && pump({h.get(), k.get()}, [&] { return k->state() == HubLink::State::Started; }) && k->seat() == 2, "and a new race");
        h.reset();
        check(pump({k.get()}, [&] { return k->host_left(); }) && k->state() == HubLink::State::Started, "the host gone: the race ends alone");
        k->end_alone();
        check(k->state() == HubLink::State::Lost && k->error() == "L'hôte a quitté la partie.", "then the party is over, with the reason");
    }

    // ---- a busy port ----
    auto second = HubLink::host(host->port(), "test-1.0");
    check(second->state() == HubLink::State::Failed && !second->error().empty(), "port in use: a clear failure");

    if (failures) return 1;
    std::printf("test_hub_link: ok\n");
    return 0;
}
