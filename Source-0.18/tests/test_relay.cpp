// The Internet relay (src/app/relay_bridge.cpp, relais/src/index.js): a fake
// relay on 127.0.0.1 speaks WebSocket and keeps rooms as the Worker does
// (one host, guests on channels 1..7, records to the host, raw bytes to the
// guests, the same close codes). Checks the room names, the records, a guest
// for a party nobody hosts, a host and two guests going through the relay to
// a linked race (the arcade boards up), the host's code already taken, the
// host leaving (the guests lose the link), and how few messages a race sends.

#include "app/hub_link.h"
#include "app/net_socket.h"
#include "app/relay_bridge.h"
#include "runtime/comm_board.h"

#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace app;
using namespace app::net;

namespace {
int failures = 0;
void check(bool ok, const char *what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

// ---- SHA-1 and base64, for the WebSocket handshake ----
std::string sha1_base64(const std::string &text) {
    uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    std::vector<uint8_t> m(text.begin(), text.end());
    const uint64_t bits = uint64_t(m.size()) * 8;
    m.push_back(0x80);
    while (m.size() % 64 != 56) m.push_back(0);
    for (int i = 7; i >= 0; --i) m.push_back(uint8_t(bits >> (i * 8)));
    auto rol = [](uint32_t v, int s) { return (v << s) | (v >> (32 - s)); };
    for (size_t c = 0; c < m.size(); c += 64) {
        uint32_t w[80];
        for (int i = 0; i < 16; ++i)
            w[i] = uint32_t(m[c + 4 * i]) << 24 | uint32_t(m[c + 4 * i + 1]) << 16 | uint32_t(m[c + 4 * i + 2]) << 8 | m[c + 4 * i + 3];
        for (int i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], cc = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            uint32_t f, k;
            if (i < 20) f = (b & cc) | (~b & d), k = 0x5A827999;
            else if (i < 40) f = b ^ cc ^ d, k = 0x6ED9EBA1;
            else if (i < 60) f = (b & cc) | (b & d) | (cc & d), k = 0x8F1BBCDC;
            else f = b ^ cc ^ d, k = 0xCA62C1D6;
            const uint32_t t = rol(a, 5) + f + e + k + w[i];
            e = d, d = cc, cc = rol(b, 30), b = a, a = t;
        }
        h[0] += a, h[1] += b, h[2] += cc, h[3] += d, h[4] += e;
    }
    uint8_t digest[20];
    for (int i = 0; i < 5; ++i)
        for (int j = 0; j < 4; ++j) digest[4 * i + j] = uint8_t(h[i] >> (24 - 8 * j));
    static const char *b64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (int i = 0; i < 20; i += 3) {
        const uint32_t v = uint32_t(digest[i]) << 16 | (i + 1 < 20 ? uint32_t(digest[i + 1]) << 8 : 0) | (i + 2 < 20 ? digest[i + 2] : 0);
        out += b64[(v >> 18) & 63];
        out += b64[(v >> 12) & 63];
        out += i + 1 < 20 ? b64[(v >> 6) & 63] : '=';
        out += i + 2 < 20 ? b64[v & 63] : '=';
    }
    return out;
}

// ---- the fake relay ----
class FakeRelay {
public:
    FakeRelay() {
        net_init();
        listen_ = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t len = sizeof a;
        ::bind(listen_, reinterpret_cast<sockaddr *>(&a), sizeof a);
        ::listen(listen_, 16);
        ::getsockname(listen_, reinterpret_cast<sockaddr *>(&a), &len);
        port_ = ntohs(a.sin_port);
        accept_thread_ = std::thread([this] { accept_loop(); });
    }
    ~FakeRelay() {
        stop_ = true;
        close_socket(listen_);
        accept_thread_.join();
        {
            std::lock_guard<std::mutex> g(lock_);
            for (auto &c : conns_) close_socket(c->sock);
        }
        for (auto &t : threads_) t.join();
    }
    std::string url() const { return "http://127.0.0.1:" + std::to_string(port_); }
    uint64_t incoming() const { return incoming_; }

private:
    struct Conn {
        native_socket sock;
        std::string room;
        bool host = false;
        int ch = 0;
        std::mutex send_lock;
        bool open = true;
    };
    native_socket listen_;
    uint16_t port_ = 0;
    std::atomic<bool> stop_{false};
    std::atomic<uint64_t> incoming_{0};
    std::thread accept_thread_;
    std::vector<std::thread> threads_;
    std::mutex lock_;
    std::vector<std::shared_ptr<Conn>> conns_;

    static bool read_all(native_socket s, uint8_t *p, size_t n) {
        while (n) {
            const int got = int(::recv(s, reinterpret_cast<char *>(p), int(n), 0));
            if (got <= 0) return false;
            p += got, n -= size_t(got);
        }
        return true;
    }
    static void frame(Conn &c, uint8_t opcode, const uint8_t *p, size_t n) {
        std::vector<uint8_t> f{uint8_t(0x80 | opcode)};
        if (n < 126) f.push_back(uint8_t(n));
        else if (n < 65536) f.push_back(126), f.push_back(uint8_t(n >> 8)), f.push_back(uint8_t(n));
        else {
            f.push_back(127);
            for (int i = 7; i >= 0; --i) f.push_back(uint8_t(uint64_t(n) >> (8 * i)));
        }
        f.insert(f.end(), p, p + n);
        std::lock_guard<std::mutex> g(c.send_lock);
        if (c.open) ::send(c.sock, reinterpret_cast<const char *>(f.data()), int(f.size()), kNoSignal);
    }
    static void close_with(Conn &c, int code) {
        const uint8_t p[2] = {uint8_t(code >> 8), uint8_t(code)};
        frame(c, 8, p, 2);
        std::lock_guard<std::mutex> g(c.send_lock);
        c.open = false; // the client answers the close, then its reader ends
    }
    static std::vector<uint8_t> record(uint8_t type, uint8_t ch, const uint8_t *p, size_t n) {
        std::vector<uint8_t> out;
        RelayBridge::put_record(out, type, ch, p, n);
        return out;
    }

    std::shared_ptr<Conn> find(const std::string &room, bool host, int ch) {
        for (auto &c : conns_)
            if (c->open && c->room == room && c->host == host && (host || c->ch == ch)) return c;
        return nullptr;
    }

    void accept_loop() {
        while (!stop_) {
            native_socket s = ::accept(listen_, nullptr, nullptr);
            if (!valid(s)) continue;
            auto c = std::make_shared<Conn>();
            c->sock = s;
            std::lock_guard<std::mutex> g(lock_);
            conns_.push_back(c);
            threads_.emplace_back([this, c] { serve(c); });
        }
    }

    void serve(std::shared_ptr<Conn> c) {
        std::string req;
        char ch;
        while (req.find("\r\n\r\n") == std::string::npos && ::recv(c->sock, &ch, 1, 0) == 1) req += ch;
        const size_t p0 = req.find("/v1/room/"), q = req.find("?role=", p0);
        const size_t k0 = req.find("Sec-WebSocket-Key: ");
        if (p0 == std::string::npos || q == std::string::npos || k0 == std::string::npos) return close_socket(c->sock);
        const std::string room = req.substr(p0 + 9, q - p0 - 9);
        const bool host = req.compare(q + 6, 4, "host") == 0;
        const std::string key = req.substr(k0 + 19, req.find("\r\n", k0) - k0 - 19);
        const std::string resp = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                                 "Sec-WebSocket-Accept: " + sha1_base64(key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11") + "\r\n\r\n";
        ::send(c->sock, resp.data(), int(resp.size()), kNoSignal);
        bool refused = false;
        {
            std::lock_guard<std::mutex> g(lock_);
            c->room = room;
            if (host) {
                if (find(room, true, 0)) close_with(*c, 4001), refused = true;
                else c->host = true;
            } else if (auto h = find(room, true, 0); !h) {
                close_with(*c, 4004), refused = true;
            } else {
                for (int i = 1; i <= 7 && !c->ch; ++i)
                    if (!find(room, false, i)) c->ch = i;
                if (!c->ch) close_with(*c, 4003), refused = true;
                else {
                    const auto r = record(RelayBridge::Open, uint8_t(c->ch), nullptr, 0);
                    frame(*h, 2, r.data(), r.size());
                }
            }
        }
        if (refused) return drain(c);
        std::vector<uint8_t> message;
        for (;;) {
            uint8_t hd[2];
            if (!read_all(c->sock, hd, 2)) break;
            uint64_t n = hd[1] & 127;
            uint8_t ext[8];
            if (n == 126) {
                if (!read_all(c->sock, ext, 2)) break;
                n = uint64_t(ext[0]) << 8 | ext[1];
            } else if (n == 127) {
                if (!read_all(c->sock, ext, 8)) break;
                n = 0;
                for (int i = 0; i < 8; ++i) n = n << 8 | ext[i];
            }
            uint8_t mask[4] = {};
            if ((hd[1] & 128) && !read_all(c->sock, mask, 4)) break;
            std::vector<uint8_t> p{};
            p.resize(size_t(n));
            if (n && !read_all(c->sock, p.data(), size_t(n))) break;
            for (size_t i = 0; i < p.size(); ++i) p[i] ^= mask[i & 3];
            const int op = hd[0] & 15;
            if (op == 8) break;
            if (op == 9) { frame(*c, 10, p.data(), p.size()); continue; }
            if (op != 0 && op != 2) continue;
            message.insert(message.end(), p.begin(), p.end());
            if (!(hd[0] & 128)) continue;
            ++incoming_;
            deliver(*c, message);
            message.clear();
        }
        gone(c);
    }

    void deliver(Conn &from, const std::vector<uint8_t> &m) {
        std::lock_guard<std::mutex> g(lock_);
        if (from.host) {
            std::vector<RelayBridge::Record> records;
            RelayBridge::parse_records(m.data(), m.size(), records);
            std::map<int, std::vector<uint8_t>> out;
            for (auto &r : records) {
                auto guest = find(from.room, false, r.channel);
                if (!guest) continue;
                if (r.type == RelayBridge::Data) out[r.channel].insert(out[r.channel].end(), r.bytes.begin(), r.bytes.end());
                else if (r.type == RelayBridge::Close) close_with(*guest, 1000);
            }
            for (auto &[ch, bytes] : out)
                if (auto guest = find(from.room, false, ch)) frame(*guest, 2, bytes.data(), bytes.size());
        } else if (auto h = find(from.room, true, 0)) {
            const auto r = record(RelayBridge::Data, uint8_t(from.ch), m.data(), m.size());
            frame(*h, 2, r.data(), r.size());
        }
    }

    // a refused client: read until its close answer, then hang up
    void drain(std::shared_ptr<Conn> c) {
        uint8_t b[512];
        for (int i = 0; i < 100 && ::recv(c->sock, reinterpret_cast<char *>(b), sizeof b, 0) > 0; ++i) {}
        close_socket(c->sock);
    }

    void gone(std::shared_ptr<Conn> c) {
        std::lock_guard<std::mutex> g(lock_);
        if (!c->open) return;
        {
            std::lock_guard<std::mutex> s(c->send_lock);
            c->open = false;
        }
        if (c->host) {
            for (auto &o : conns_)
                if (o != c && o->open && o->room == c->room) close_with(*o, 4000);
        } else if (auto h = find(c->room, true, 0)) {
            const auto r = record(RelayBridge::Close, uint8_t(c->ch), nullptr, 0);
            frame(*h, 2, r.data(), r.size());
        }
    }
};

template <class Done> bool wait_for(Done done, std::vector<HubLink *> links = {}, int ms = 5000) {
    const uint64_t end = now_ms() + uint64_t(ms);
    while (now_ms() < end) {
        for (auto *l : links) l->poll();
        if (done()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}
} // namespace

int main(int argc, char **argv) {
    check(sha1_base64("dGhlIHNhbXBsZSBub25jZQ==258EAFA5-E914-47DA-95CA-C5AB0DC85B11") == "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=",
          "the fake relay's handshake (RFC 6455 example)");
    // ---- rooms, records, addresses ----
    {
        const uint32_t local = (192u << 24) | (168u << 16) | (1u << 8) | 19u, pub = (203u << 24) | (0u << 16) | (113u << 8) | 7u;
        const std::string room = RelayBridge::room_of(HubLink::encode_code(local, 15112));
        check(room.size() == 10, "a room from the short code");
        const std::string tagged = HubLink::encode_code(local, 15112, 0xF1234567);
        check(RelayBridge::room_of(tagged).size() == 16 && RelayBridge::room_of(tagged) != room, "a long code: its own room");
        std::string lower = tagged;
        for (char &c : lower) c = char(std::tolower((unsigned char)c));
        check(RelayBridge::room_of(lower) == RelayBridge::room_of(tagged), "typed in lower case: the same room");
        check(RelayBridge::room_of(HubLink::encode_code(local, 15112, 0xF7654321)) != RelayBridge::room_of(tagged),
              "two houses with the same address inside: two rooms");
        std::vector<std::string> hosts;
        uint16_t p = 0;
        check(HubLink::decode_hosts(tagged, hosts, p) && hosts.size() == 1, "a room tag is not tried as an address");
        check(HubLink::decode_hosts(HubLink::encode_code(local, 15112, pub), hosts, p) && hosts.size() == 2, "a public address is");
        check(RelayBridge::room_of("daytona-reborn://join/" + tagged) == RelayBridge::room_of(tagged), "a join link: the same room");
        check(RelayBridge::room_of("nonsense").empty(), "no room for nonsense");
        bool secure = false;
        std::string host;
        uint16_t port = 0;
        check(RelayBridge::parse_relay(" https://daytona-relais.example.workers.dev/ ", secure, host, port) && secure &&
                  host == "daytona-relais.example.workers.dev" && port == 443, "https relay");
        check(RelayBridge::parse_relay("http://127.0.0.1:8787", secure, host, port) && !secure && port == 8787, "local relay");
        check(!RelayBridge::parse_relay("ftp://x", secure, host, port), "not a relay address");
        std::vector<uint8_t> big(70000, 7), out;
        RelayBridge::put_record(out, RelayBridge::Data, 3, big.data(), big.size());
        RelayBridge::put_record(out, RelayBridge::Close, 3, nullptr, 0);
        std::vector<RelayBridge::Record> records;
        check(RelayBridge::parse_records(out.data(), out.size(), records) && records.size() == 3 &&
                  records[0].bytes.size() + records[1].bytes.size() == big.size() && records[2].type == RelayBridge::Close,
              "records: a long run split, then a close");
    }
#ifdef _WIN32
    FakeRelay relay;
    // a real relay instead (relais/: npx wrangler dev): test_relay 1 http://127.0.0.1:8787
    const std::string url = argc > 2 ? std::string(argv[2]) : relay.url();
    const bool fake = argc <= 2;

    // ---- a relay that takes the connection and never answers ----
    {
        native_socket mute = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t len = sizeof a;
        ::bind(mute, reinterpret_cast<sockaddr *>(&a), sizeof a);
        ::listen(mute, 4);
        ::getsockname(mute, reinterpret_cast<sockaddr *>(&a), &len);
        auto stuck = RelayBridge::guest("http://127.0.0.1:" + std::to_string(ntohs(a.sin_port)), "ABCDE12345");
        check(wait_for([&] { return stuck->state() == RelayBridge::State::Failed; }, {}, 15000), "a silent relay: given up");
        stuck.reset();
        close_socket(mute);
    }

    // ---- a party nobody hosts ----
    {
        auto lone = RelayBridge::guest(url, "ABCDE12345");
        check(wait_for([&] { return lone->state() == RelayBridge::State::Failed; }), "no host: the guest's bridge fails");
        check(lone->error().find("ne trouve pas") != std::string::npos, "no host: a clear message");
        if (lone->error().find("ne trouve pas") == std::string::npos) std::fprintf(stderr, "  (%s)\n", lone->error().c_str());
    }

    // ---- a host and two guests through the relay ----
    auto hub = HubLink::host(0, "test-1.0", 1);
    const std::string code = hub->code(0xF0A0B0C0); // as the game gives it with a relay
    const std::string room = RelayBridge::room_of(code);
    const int frames = argc > 1 ? std::atoi(argv[1]) : 1; // game frames a relay message
    auto up = RelayBridge::host(url, room, hub->port(), frames);
    check(wait_for([&] { return up->state() == RelayBridge::State::Ready; }), "the host is in its room");
    auto taken = RelayBridge::host(url, room, hub->port());
    check(wait_for([&] { return taken->state() == RelayBridge::State::Failed; }) &&
              taken->error().find("déjà utilisé") != std::string::npos,
          "a second host for the same code is refused");
    taken.reset();
    std::string invited_room = room;
    if (!fake && argc > 4) { // a private relay with browser invitations enabled
        check(wait_for([&] { return !up->invitation().url.empty(); }), "host received a browser invitation");
        const std::string link = up->invitation().url;
        const auto slash = link.find_last_of('/');
        invited_room = RelayBridge::room_of("daytona-reborn://room/" + link.substr(slash + 1));
        check(!invited_room.empty(), "browser link opens the invited room");
    }
    auto b2 = RelayBridge::guest(url, invited_room, frames);
    auto b3 = RelayBridge::guest(url, RelayBridge::room_of(code), frames);
    check(wait_for([&] { return b2->state() == RelayBridge::State::Ready && b3->state() == RelayBridge::State::Ready; }),
          "two guests in the room");
    auto g2 = HubLink::join("127.0.0.1:" + std::to_string(b2->local_port()), "test-1.0");
    check(wait_for([&] { return g2->state() == HubLink::State::Lobby; }, {hub.get(), g2.get()}), "first guest in the lobby through the relay");
    auto g3 = HubLink::join("127.0.0.1:" + std::to_string(b3->local_port()), "test-1.0");
    std::vector<HubLink *> all{hub.get(), g2.get(), g3.get()};
    check(wait_for([&] { return g3->state() == HubLink::State::Lobby && hub->players() == 3; }, all), "second guest in the lobby");
    // a lobby where nobody does anything, longer than any handshake time-out
    const int idle = argc > 3 ? std::atoi(argv[3]) : 10;
    wait_for([] { return false; }, all, idle * 1000);
    check(up->state() == RelayBridge::State::Ready && hub->players() == 3 && g2->state() == HubLink::State::Lobby &&
              g3->state() == HubLink::State::Lobby, "a quiet lobby keeps its connections");
    for (auto *cabinet : {hub.get(), g2.get(), g3.get()}) cabinet->set_ready(true);
    check(wait_for([&] { return hub->can_start(); }, all), "ready over the relay");
    check(hub->start(), "the host starts");
    check(wait_for([&] { return g2->state() == HubLink::State::Started && g3->state() == HubLink::State::Started; }, all),
          "everyone started");
    check(g2->game_length() == 1 && g3->players() == 3, "the host's race length and count reach the guests");
    {
        std::vector<uint8_t> r1(0x4000), r2(0x4000), r3(0x4000);
        rt::CommBoard c1(r1.data()), c2(r2.data()), c3(r3.data());
        c1.set_transport(hub.get());
        c2.set_transport(g2.get());
        c3.set_transport(g3.get());
        c1.fg_w(1);
        for (auto *c : {&c1, &c2, &c3}) c->cn_w(1);
        check(wait_for([&] {
                  for (auto *c : {&c1, &c2, &c3}) c->vblank();
                  return c1.link() == rt::CommBoard::Link::Up && c2.link() == rt::CommBoard::Link::Up &&
                         c3.link() == rt::CommBoard::Link::Up && c1.count() == 3;
              }, all, 15000),
              "the arcade boards linked through the relay");
        // a second of race: frames at 60 per second, count what reaches the relay
        const uint64_t before = relay.incoming();
        const auto t0 = std::chrono::steady_clock::now();
        for (int f = 0; f < 60; ++f) {
            const auto next = t0 + std::chrono::microseconds(16667 * (f + 1));
            for (auto *c : {&c1, &c2, &c3}) c->vblank();
            while (std::chrono::steady_clock::now() < next) {
                for (auto *l : all) l->poll();
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
        const uint64_t per_second = relay.incoming() - before;
        if (fake) std::printf("test_relay: 3 cabinets, %d frame(s) a message: %llu messages to the relay in one second\n", frames,
                    (unsigned long long)per_second);
        check(c1.link() == rt::CommBoard::Link::Up && c2.link() == rt::CommBoard::Link::Up && c3.link() == rt::CommBoard::Link::Up,
              "still linked after a second of race");
        if (fake) check(per_second <= uint64_t(3 * 70 / frames), "about one message per cabinet and gathered frames");
        for (auto *c : {&c1, &c2, &c3}) c->set_transport(nullptr);
    }

    // ---- the host leaves ----
    up.reset();
    hub.reset();
    check(wait_for([&] { return g2->host_left() && g3->host_left(); }, {g2.get(), g3.get()}),
          "the host gone: the guests know");
#endif
    if (failures) return 1;
    std::printf("test_relay: ok\n");
    return 0;
}
