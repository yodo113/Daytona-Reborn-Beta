#include "app/hub_link.h"
#include "app/i18n.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <chrono>
#include <cstring>

#include "app/net_socket.h"
#include "app/mac_relay_socket.h"
#include <bit>
static_assert(std::endian::native==std::endian::little,"DRLK 0.18 wire assumes little endian");
#ifdef _WIN32
#include <iphlpapi.h>
#pragma comment(lib, "iphlpapi.lib")
#endif

using namespace app::net;

namespace app {

namespace {

enum : uint8_t { Hello = 1, Welcome = 2, Reject = 3, Lobby = 4, Start = 5, Data = 6, Lost = 7, States = 8, Regroup = 9, Left = 10, Ready = 11 };
enum : uint8_t { RejectProtocol = 1, RejectVersion = 2, RejectFull = 3, RejectStarted = 4 };
constexpr uint32_t kMagic = 0x4b4c5244; // "DRLK"
constexpr size_t kMaxQueued = 4u << 20;  // a peer that stops reading: dropped past 4 MB
constexpr int kMaxMessage = 0xffff;

bool tune(long long s) {
    if (!app::mac_relay::for_select(native_socket(s)) || !set_nonblocking(s)) return false;
    int one = 1;
    setsockopt(native_socket(s), IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&one), sizeof one);
    return true;
}

// Crockford's base 32: no I, L, O or U.
constexpr char kAlphabet[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

int symbol(char c) {
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    if (c == 'O') c = '0';
    if (c == 'I' || c == 'L') c = '1';
    for (int i = 0; i < 32; ++i)
        if (kAlphabet[i] == c) return i;
    return -1;
}

std::string trim(const std::string &s) {
    size_t a = 0, b = s.size();
    while (a < b && (unsigned char)s[a] <= ' ') ++a;
    while (b > a && (unsigned char)s[b - 1] <= ' ') --b;
    return s.substr(a, b - a);
}

} // namespace

struct HubLink::Peer {
    long long sock = -1;
    bool connected = false, greeted = false, ready = false;
    int seat = 0; // host: the guest's, from START on
    std::vector<uint8_t> in, out;
};

// ---- party codes ----

std::string HubLink::encode_code(uint32_t ipv4, uint16_t port, uint32_t public_ipv4) {
    if (public_ipv4 && public_ipv4 != ipv4) { // 80 bits: local, public, port
        uint64_t hi = ipv4, lo = (uint64_t(public_ipv4) << 16) | port; // 32 + 48 bits
        std::string s(16, '0');
        for (int i = 15; i >= 0; --i) {
            s[size_t(i)] = kAlphabet[lo & 31];
            lo = (lo >> 5) | ((hi & 31) << 43);
            hi >>= 5;
        }
        return "DR-" + s.substr(0, 4) + "-" + s.substr(4, 4) + "-" + s.substr(8, 4) + "-" + s.substr(12);
    }
    uint64_t v = (uint64_t(ipv4) << 16) | port; // 48 bits
    std::string s(10, '0');
    for (int i = 9; i >= 0; --i, v >>= 5) s[size_t(i)] = kAlphabet[v & 31];
    return "DR-" + s.substr(0, 5) + "-" + s.substr(5);
}

namespace {
std::string dotted(uint32_t ip) {
    return std::to_string(ip >> 24) + "." + std::to_string((ip >> 16) & 255) + "." + std::to_string((ip >> 8) & 255) + "." +
           std::to_string(ip & 255);
}
} // namespace

bool HubLink::decode_code(const std::string &text, std::string &host, uint16_t &port) {
    std::vector<std::string> hosts;
    if (!decode_hosts(text, hosts, port)) return false;
    host = hosts.front();
    return true;
}

bool HubLink::decode_hosts(const std::string &text, std::vector<std::string> &hosts, uint16_t &port) {
    hosts.clear();
    uint32_t local = 0, pub = 0;
    if (decode_parts(text, local, pub, port)) {
        hosts.push_back(dotted(local)); // the same network first: quick when it is
        if (pub && pub != local && !is_room_tag(pub)) hosts.push_back(dotted(pub));
        return true;
    }
    std::string t = trim(text);
    static const char kScheme[] = "daytona-reborn://join/";
    if (t.size() > sizeof kScheme - 1 && std::equal(kScheme, kScheme + sizeof kScheme - 1, t.begin(),
                                                    [](char a, char b) { return a == std::tolower((unsigned char)b); }))
        t = t.substr(sizeof kScheme - 1);
    while (!t.empty() && t.back() == '/') t.pop_back();
    // host:port
    const auto colon = t.rfind(':');
    if (colon == std::string::npos || colon == 0 || colon + 1 >= t.size()) return false;
    char *end = nullptr;
    const long p = std::strtol(t.c_str() + colon + 1, &end, 10);
    if (*end || p <= 0 || p > 65535) return false;
    std::string host = t.substr(0, colon);
    if (host.size() > 2 && host.front() == '[' && host.back() == ']') host = host.substr(1, host.size() - 2);
    hosts.push_back(host);
    port = uint16_t(p);
    return true;
}

bool HubLink::decode_parts(const std::string &text, uint32_t &local, uint32_t &pub, uint16_t &port) {
    std::string t = trim(text);
    static const char kScheme[] = "daytona-reborn://join/";
    if (t.size() > sizeof kScheme - 1 && std::equal(kScheme, kScheme + sizeof kScheme - 1, t.begin(),
                                                    [](char a, char b) { return a == std::tolower((unsigned char)b); }))
        t = t.substr(sizeof kScheme - 1);
    while (!t.empty() && t.back() == '/') t.pop_back();
    // a party code: DR- then 10 or 16 symbols, dashes and spaces anywhere
    std::string body = t;
    if (body.size() >= 2 && std::toupper((unsigned char)body[0]) == 'D' && std::toupper((unsigned char)body[1]) == 'R')
        body = body.substr(2);
    uint64_t hi = 0, lo = 0; // an 80-bit number
    int count = 0;
    bool code = true;
    for (char c : body) {
        if (c == '-' || c == ' ') continue;
        const int d = symbol(c);
        if (d < 0 || count >= 16) { code = false; break; }
        hi = (hi << 5) | (lo >> 43);
        lo = ((lo << 5) | uint64_t(d)) & ((uint64_t(1) << 48) - 1);
        ++count;
    }
    if (code && (count == 10 || count == 16)) {
        local = count == 16 ? uint32_t(hi) : uint32_t(lo >> 16);
        pub = count == 16 ? uint32_t(lo >> 16) : 0;
        port = uint16_t(lo & 0xffff);
        return local && port;
    }
    return false;
}

uint32_t HubLink::local_ipv4() {
    net_init();
#ifdef _WIN32
    // The house's network: a wired or Wi-Fi card with a gateway, before any
    // VPN or virtual adapter (whose address the other players cannot reach).
    {
        ULONG size = 16384;
        std::vector<uint8_t> buf(size);
        auto *list = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buf.data());
        constexpr ULONG flags = GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
        ULONG r = GetAdaptersAddresses(AF_INET, flags, nullptr, list, &size);
        if (r == ERROR_BUFFER_OVERFLOW) {
            buf.resize(size);
            list = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buf.data());
            r = GetAdaptersAddresses(AF_INET, flags, nullptr, list, &size);
        }
        if (r == NO_ERROR)
            for (auto *a = list; a; a = a->Next) {
                if (a->OperStatus != IfOperStatusUp || !a->FirstGatewayAddress) continue;
                if (a->IfType != IF_TYPE_ETHERNET_CSMACD && a->IfType != IF_TYPE_IEEE80211) continue;
                for (auto *u = a->FirstUnicastAddress; u; u = u->Next)
                    if (u->Address.lpSockaddr->sa_family == AF_INET) {
                        const uint32_t ip = ntohl(reinterpret_cast<sockaddr_in *>(u->Address.lpSockaddr)->sin_addr.s_addr);
                        if ((ip >> 16) != 0xa9fe) return ip; // not link-local
                    }
            }
    }
#endif
    // The address a route to the Internet would leave from: a UDP "connect"
    // sends nothing, it only picks the interface.
    uint32_t found = 0;
    native_socket s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (static_cast<long long>(s) >= 0) {
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_port = htons(53);
        inet_pton(AF_INET, "192.0.2.1", &to.sin_addr); // a documentation address: never answered
        if (::connect(s, reinterpret_cast<sockaddr *>(&to), sizeof to) == 0) {
            sockaddr_in me{};
            socklen_t len = sizeof me;
            if (getsockname(s, reinterpret_cast<sockaddr *>(&me), &len) == 0) found = ntohl(me.sin_addr.s_addr);
        }
        close_socket(s);
    }
    return found ? found : 0x7f000001; // no network: this PC only
}

std::string HubLink::code(uint32_t public_ipv4) const { return host_ && !loopback_ ? encode_code(local_ipv4(), port_, public_ipv4) : std::string(); }

// ---- set up ----

std::unique_ptr<HubLink> HubLink::host(uint16_t port, const std::string &game_version, uint8_t game_length) {
    return host_impl(port,game_version,game_length,false);
}
std::unique_ptr<HubLink> HubLink::host_loopback(const std::string &game_version, uint8_t game_length) {
    return host_impl(0,game_version,game_length,true);
}
std::unique_ptr<HubLink> HubLink::host_impl(uint16_t port,const std::string &game_version,uint8_t game_length,bool private_loopback) {
    net_init();
    std::unique_ptr<HubLink> h(new HubLink());
    h->host_ = true;
    h->loopback_ = private_loopback;
    h->seat_ = 1;
    h->version_ = game_version;
    h->setup_.length = game_length;
#ifdef M2_TEST_LOOPBACK_ONLY
    const bool loopback = true; // fixture only, never production
#else
    const bool loopback = private_loopback;
#endif
    native_socket s = ::socket(loopback ? AF_INET : AF_INET6, SOCK_STREAM, IPPROTO_TCP);
    bool v6 = !loopback && valid(s);
    if (!loopback && !v6) s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (!valid(s) || !app::mac_relay::for_select(s)) {
        if (valid(s)) close_socket(s);
        h->state_ = State::Failed;
        h->error_ = TX_KEY("Port déjà utilisé : impossible d'héberger.");
        return h;
    }
    const auto bind4=loopback?INADDR_LOOPBACK:INADDR_ANY;
    int one = 1, zero = 0;
#ifdef _WIN32
    // Windows' SO_REUSEADDR would let a second host take the same port
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char *>(&one), sizeof one);
#else
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char *>(&one), sizeof one);
#endif
    int bound;
    if (v6) {
        setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, reinterpret_cast<const char *>(&zero), sizeof zero);
        sockaddr_in6 a{};
#ifdef __APPLE__
        a.sin6_len=sizeof a;
#endif
        a.sin6_family = AF_INET6;
        a.sin6_addr = in6addr_any;
        a.sin6_port = htons(port);
        bound = ::bind(s, reinterpret_cast<sockaddr *>(&a), sizeof a);
    } else {
        sockaddr_in a{};
#ifdef __APPLE__
        a.sin_len=sizeof a;
#endif
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(bind4);
        a.sin_port = htons(port);
        bound = ::bind(s, reinterpret_cast<sockaddr *>(&a), sizeof a);
    }
    if (static_cast<long long>(s) < 0 || bound != 0 || ::listen(s, 8) != 0 || !set_nonblocking(s)) {
        if (static_cast<long long>(s) >= 0) close_socket(s);
        h->state_ = State::Failed;
        h->error_ = TX_KEY("Port déjà utilisé : impossible d'héberger.");
        return h;
    }
    sockaddr_storage a{};
    socklen_t len = sizeof a;
    const int named = getsockname(s, reinterpret_cast<sockaddr *>(&a), &len);
    if (loopback && (named != 0 || a.ss_family != AF_INET ||
        ntohl(reinterpret_cast<sockaddr_in &>(a).sin_addr.s_addr) != INADDR_LOOPBACK ||
        reinterpret_cast<sockaddr_in &>(a).sin_port == 0)) {
        close_socket(s);
        h->state_ = State::Failed;
        h->error_ = TX_KEY("Relais Internet : impossible d'ouvrir le pont local.");
        return h;
    }
    h->port_ = ntohs(a.ss_family == AF_INET6 ? reinterpret_cast<sockaddr_in6 &>(a).sin6_port
                                             : reinterpret_cast<sockaddr_in &>(a).sin_port);
    h->listen_ = s;
    h->state_ = State::Lobby;
    return h;
}

std::unique_ptr<HubLink> HubLink::join(const std::string &code, const std::string &game_version) {
    net_init();
    std::unique_ptr<HubLink> h(new HubLink());
    h->version_ = game_version;
    uint16_t port = 0;
    if (!decode_hosts(code, h->candidates_, port)) {
        h->state_ = State::Failed;
        h->error_ = TX_KEY("Code de partie illisible.");
        return h;
    }
    h->port_ = port;
    h->connect_next();
    return h;
}

std::unique_ptr<HubLink> HubLink::join_loopback(uint16_t port,const std::string &game_version) {
    net_init();
    std::unique_ptr<HubLink> h(new HubLink());
    h->version_=game_version;
    h->loopback_=true;
    if(!port){h->state_=State::Failed;return h;}
    h->port_=port;
    h->candidates_={"127.0.0.1"};
    h->connect_next();
    return h;
}

// Tries the party's next address (local network, then the Internet).
bool HubLink::connect_next() {
    for (auto &p : peers_)
        if (p->sock >= 0) close_socket(p->sock);
    peers_.clear();
    while (next_candidate_ < candidates_.size()) {
        const std::string &host = candidates_[next_candidate_++];
        const bool last = next_candidate_ == candidates_.size();
        addrinfo hints{}, *res = nullptr;
        hints.ai_family = loopback_?AF_INET:AF_UNSPEC;
        if(loopback_) hints.ai_flags=AI_NUMERICHOST|AI_NUMERICSERV;
        hints.ai_socktype = SOCK_STREAM;
        if (getaddrinfo(host.c_str(), std::to_string(port_).c_str(), &hints, &res) != 0 || !res) {
            error_ = TX_KEY("Adresse de l'hôte introuvable.");
            continue;
        }
        native_socket s = ::socket(res->ai_family, res->ai_socktype, res->ai_protocol);
        if (!valid(s)) {
            freeaddrinfo(res);
            error_ = TX_KEY("Adresse de l'hôte introuvable.");
            continue;
        }
        if(!tune(static_cast<long long>(s))){close_socket(s);freeaddrinfo(res);continue;}
        const int r = ::connect(s, res->ai_addr, socklen_t(res->ai_addrlen));
        freeaddrinfo(res);
        if (r != 0 && !would_block(last_error())) {
            close_socket(s);
            error_ = TX_KEY("L'hôte ne répond pas.");
            continue;
        }
        auto p = std::make_unique<Peer>();
        p->sock = s;
        p->connected = r == 0;
        peers_.push_back(std::move(p));
        // a local address that is not this party answers fast or not at all
        connect_deadline_ = now_ms() + (last ? 10000 : 3000);
        // HELLO: magic, protocol, game version
        std::vector<uint8_t> hello(6);
        std::memcpy(hello.data(), &kMagic, 4);
        hello[4] = uint8_t(kProtocol), hello[5] = uint8_t(kProtocol >> 8);
        hello.insert(hello.end(), version_.begin(), version_.end());
        send(*peers_[0], Hello, hello.data(), int(hello.size()));
        state_ = State::Connecting;
        error_.clear();
        return true;
    }
    state_ = State::Failed;
    if (error_.empty()) error_ = TX_KEY("L'hôte ne répond pas.");
    return false;
}

HubLink::~HubLink() {
    for (auto &p : peers_) {
        if (p->sock >= 0) {
            flush(*p); // a last LOST or the rest of the game's bytes, if they go now
            close_socket(p->sock);
        }
    }
    if (listen_ >= 0) close_socket(listen_);
}

// ---- messages ----

void HubLink::send(Peer &p, uint8_t type, const uint8_t *data, int n) {
    if (p.sock < 0) return;
    do {
        const int part = std::min(n, kMaxMessage);
        p.out.push_back(type);
        p.out.push_back(uint8_t(part));
        p.out.push_back(uint8_t(part >> 8));
        p.out.insert(p.out.end(), data, data + part);
        data += part;
        n -= part;
    } while (n > 0);
}

void HubLink::flush(Peer &p) {
    if (p.sock < 0 || !p.connected) return;
    size_t done = 0;
    while (done < p.out.size()) {
        const auto sent = ::send(native_socket(p.sock), reinterpret_cast<const char *>(p.out.data() + done),
                                 int(std::min<size_t>(p.out.size() - done, 1 << 16)), kNoSignal);
        if (sent > 0) done += size_t(sent);
        else if (sent < 0 && would_block(last_error())) break;
        else { // closed
            close_socket(p.sock);
            p.sock = -1;
            break;
        }
    }
    p.out.erase(p.out.begin(), p.out.begin() + std::ptrdiff_t(done));
}

HubLink::Peer *HubLink::peer_for_seat(int seat) {
    if (!host_) return peers_.empty() ? nullptr : peers_[0].get();
    for (auto &p : peers_)
        if (p->greeted && p->seat == seat) return p.get();
    return nullptr;
}

void HubLink::broadcast_lobby() {
    int greeted = 1;
    for (auto &p : peers_) greeted += p->greeted;
    players_ = greeted;
    ready_count_ = ready_ ? 1 : 0;
    for (const auto &peer : peers_)
        if (peer->greeted && peer->ready) ++ready_count_;
    const uint8_t m[] = {uint8_t(players_), setup_.length, setup_.course, uint8_t(setup_.ring), uint8_t(ready_count_)};
    for (auto &p : peers_)
        if (p->greeted) send(*p, Lobby, m, sizeof m);
}

void HubLink::lose(const std::string &why) {
    if (state_ == State::Lost) return;
    state_ = State::Lost;
    error_ = why;
    for (auto &p : peers_) {
        send(*p, Lost, nullptr, 0);
        flush(*p);
    }
}

void HubLink::drop(size_t index, const std::string &why) {
    if (peers_[index]->sock >= 0) close_socket(peers_[index]->sock);
    const bool greeted = peers_[index]->greeted;
    const int seat = peers_[index]->seat;
    peers_.erase(peers_.begin() + std::ptrdiff_t(index));
    if (!host_) { // the host is gone
        if (state_ == State::Started && !setup_.ring) { // the race goes on here, alone
            for (int s = 1; s <= players_; ++s)
                if (s != seat_) gone_ |= 1u << s;
            host_left_ = true, error_ = why;
        } else if (state_ == State::Started) lose(why);
        else if (state_ != State::Rejected) state_ = State::Lost, error_ = why;
        return;
    }
    if (state_ == State::Started && greeted && !setup_.ring) { // the others race on
        gone_ |= 1u << seat;
        const uint8_t m = uint8_t(seat);
        for (auto &p : peers_) send(*p, Left, &m, 1);
    } else if (state_ == State::Started && greeted) lose(why); // a cabinet out of the ring
    else if (state_ == State::Lobby) broadcast_lobby();
}

void HubLink::handle(Peer &p, uint8_t type, const uint8_t *data, int n) {
    if (host_) {
        if (type == Hello && !p.greeted) {
            uint32_t magic = 0;
            if (n >= 4) std::memcpy(&magic, data, 4);
            const uint16_t proto = n >= 6 ? uint16_t(data[4] | (data[5] << 8)) : 0;
            const std::string version = n > 6 ? std::string(reinterpret_cast<const char *>(data + 6), size_t(n - 6)) : "";
            uint8_t reason = 0;
            int greeted = 1;
            for (auto &q : peers_) greeted += q->greeted;
            if (magic != kMagic || proto != kProtocol) reason = RejectProtocol;
            else if (version != version_) reason = RejectVersion;
            else if (state_ != State::Lobby) reason = RejectStarted;
            else if (greeted >= kMaxCabinets) reason = RejectFull;
            if (reason) {
                std::vector<uint8_t> r{reason};
                r.insert(r.end(), version_.begin(), version_.end());
                send(p, Reject, r.data(), int(r.size()));
                flush(p);
                p.greeted = false;
                p.in.clear();
                if (p.sock >= 0) close_socket(p.sock), p.sock = -1; // removed by poll()
                return;
            }
            p.greeted = true;
            broadcast_lobby();
            // WELCOME: the provisional cabinet number (final at START)
            int seat = 1;
            for (auto &q : peers_) {
                seat += q->greeted;
                if (q.get() == &p) break;
            }
            const uint8_t w[2] = {uint8_t(seat), uint8_t(players_)};
            send(p, Welcome, w, 2);
        } else if (type == Ready && p.greeted && state_ == State::Lobby && n == 4 &&
                   data[1] == setup_.length && data[2] == setup_.course && data[3] == uint8_t(setup_.ring)) {
            p.ready = data[0] != 0;
            broadcast_lobby();
        } else if (type == Data && p.greeted && state_ == State::Started) {
            const int seat = p.seat;
            if (seat == players_) inbox_.insert(inbox_.end(), data, data + n); // the last: back to the host
            else if (Peer *next = peer_for_seat(seat + 1)) send(*next, Data, data, n);
        } else if (type == States && p.greeted && state_ == State::Started && n > 2) {
            // [from, to, message]: the host vouches for who speaks
            const int seat = p.seat;
            const int to = data[1];
            if (to == 0 || to == 1) states_.push_back({seat, {data + 2, data + n}});
            if (to != 1) {
                std::vector<uint8_t> m(data, data + n);
                m[0] = uint8_t(seat);
                for (int s = 2; s <= players_; ++s)
                    if (Peer *q = peer_for_seat(s); q && s != seat && (to == 0 || to == s)) send(*q, States, m.data(), n);
            }
        }
        return;
    }
    // guest
    switch (type) {
    case Welcome:
        if (n >= 2) seat_ = data[0], players_ = data[1];
        state_ = State::Lobby;
        break;
    case Reject:
        state_ = State::Rejected;
        if (n >= 1 && data[0] == RejectVersion) {
            error_ = TX_KEY("Versions du jeu différentes.");
            host_version_.assign(reinterpret_cast<const char *>(data + 1), size_t(n - 1));
        }
        else if (n >= 1 && data[0] == RejectFull) error_ = TX_KEY("La partie est complète (8 bornes).");
        else if (n >= 1 && data[0] == RejectStarted) error_ = TX_KEY("La course a déjà commencé.");
        else error_ = TX_KEY("Version de liaison incompatible : mettez le jeu à jour.");
        break;
    case Lobby:
        if (n >= 1) players_ = data[0];
        if (n == 5) {
            const Setup next{data[1], data[2], data[3] != 0};
            if (setup_ != next) ready_ = false;
            setup_ = next;
            ready_count_ = data[4];
        }
        break;
    case Start:
        if (n >= 3) {
            players_ = data[0], seat_ = data[1], setup_.length = data[2];
            if (n >= 5) setup_.course = data[3], setup_.ring = data[4] != 0;
            inbox_.clear(), states_.clear(), gone_ = 0;
            state_ = State::Started;
        }
        break;
    case Left:
        if (state_ == State::Started && n >= 1 && data[0] >= 1 && data[0] <= kMaxCabinets) gone_ |= 1u << data[0];
        break;
    case States:
        if (state_ == State::Started && n > 2) states_.push_back({data[0], {data + 2, data + n}});
        break;
    case Regroup:
        ready_ = false;
        if (state_ == State::Started) state_ = State::Lobby;
        break;
    case Data:
        if (state_ == State::Started) inbox_.insert(inbox_.end(), data, data + n);
        break;
    case Lost:
        lose(TX_KEY("Un joueur a quitté la partie."));
        break;
    default: break;
    }
}

void HubLink::receive(Peer &p) {
    uint8_t buf[16384];
    for (;;) {
        if (p.sock < 0) return;
        const auto n = ::recv(native_socket(p.sock), reinterpret_cast<char *>(buf), int(sizeof buf), 0);
        if (n > 0) {
            p.in.insert(p.in.end(), buf, buf + n);
            continue;
        }
        if (n == 0 || !would_block(last_error())) {
            close_socket(p.sock);
            p.sock = -1;
        }
        break;
    }
    size_t at = 0;
    while (p.in.size() - at >= 3) {
        const int len = p.in[at + 1] | (p.in[at + 2] << 8);
        if (p.in.size() - at < size_t(3 + len)) break;
        const uint8_t type = p.in[at];
        at += 3;
        handle(p, type, p.in.data() + at, len);
        at += size_t(len);
        if (p.in.empty()) return; // the peer was refused and cleared
    }
    p.in.erase(p.in.begin(), p.in.begin() + std::ptrdiff_t(at));
}

void HubLink::accept_guests() {
    for (;;) {
        native_socket s = ::accept(native_socket(listen_), nullptr, nullptr);
        if (static_cast<long long>(s) < 0) return;
        if(!tune(static_cast<long long>(s))){close_socket(s);continue;}
        auto p = std::make_unique<Peer>();
        p->sock = s;
        p->connected = true;
        peers_.push_back(std::move(p)); // greeted at HELLO; refused there once the race started
    }
}

void HubLink::poll() {
    if (state_ == State::Failed) return;
    if (host_ && listen_ >= 0) accept_guests();
    if (!host_ && !peers_.empty() && !peers_[0]->connected) { // the connection to the host, in progress
        Peer &p = *peers_[0];
        fd_set w, e;
        FD_ZERO(&w);
        FD_ZERO(&e);
        FD_SET(native_socket(p.sock), &w);
        FD_SET(native_socket(p.sock), &e);
        timeval tv{0, 0};
        if (::select(int(p.sock + 1), nullptr, &w, &e, &tv) > 0) {
            int err = 0;
            socklen_t len = sizeof err;
            getsockopt(native_socket(p.sock), SOL_SOCKET, SO_ERROR, reinterpret_cast<char *>(&err), &len);
            if (err != 0 || FD_ISSET(native_socket(p.sock), &e)) {
                error_ = TX_KEY("L'hôte ne répond pas.");
                connect_next();
                return;
            }
            p.connected = true;
        } else if (now_ms() > connect_deadline_) {
            error_ = TX_KEY("L'hôte ne répond pas.");
            connect_next();
            return;
        } else return;
    }
    // connected, but no answer to HELLO: not this party, try the next address
    if (!host_ && state_ == State::Connecting && !peers_.empty() && now_ms() > connect_deadline_ &&
        next_candidate_ < candidates_.size()) {
        connect_next();
        return;
    }
    for (auto &p : peers_) receive(*p);
    for (auto &p : peers_) flush(*p);
    for (size_t i = peers_.size(); i-- > 0;) {
        Peer &p = *peers_[i];
        if (p.sock < 0) drop(i, host_ ? TX_KEY("Un joueur a quitté la partie.") : TX_KEY("L'hôte a quitté la partie."));
        else if (p.out.size() > kMaxQueued) drop(i, TX_KEY("Un joueur ne suit plus (réseau trop lent)."));
    }
}

void HubLink::set_ready(bool ready) {
    if (state_ != State::Lobby || ready_ == ready) return;
    ready_ = ready;
    if (host_) {
        broadcast_lobby();
    } else if (!peers_.empty()) {
        const uint8_t m[] = {uint8_t(ready), setup_.length, setup_.course, uint8_t(setup_.ring)};
        send(*peers_.front(), Ready, m, sizeof m);
    }
}

bool HubLink::start() {
    if (!host_ || state_ != State::Lobby) return false;
    poll();
    if (!can_start()) return false;
    // only greeted guests ride; the others are let go
    for (size_t i = peers_.size(); i-- > 0;)
        if (!peers_[i]->greeted) {
            close_socket(peers_[i]->sock);
            peers_.erase(peers_.begin() + std::ptrdiff_t(i));
        }
    if (peers_.empty()) return false;
    players_ = int(peers_.size()) + 1;
    for (size_t i = 0; i < peers_.size(); ++i) {
        const uint8_t s[5] = {uint8_t(players_), uint8_t(i + 2), setup_.length, setup_.course, uint8_t(setup_.ring)};
        peers_[i]->seat = int(i) + 2;
        send(*peers_[i], Start, s, 5);
        flush(*peers_[i]);
    }
    inbox_.clear(), states_.clear(), gone_ = 0;
    state_ = State::Started;
    return true;
}

void HubLink::set_setup(const Setup &s) {
    if (!host_ || s == setup_ || state_ != State::Lobby) return;
    ready_ = false;
    for (auto &peer : peers_) peer->ready = false;
    setup_ = s;
    broadcast_lobby();
}

bool HubLink::regroup() {
    if (!host_ || state_ != State::Started) return false;
    ready_ = false;
    for (auto &p : peers_) {
        p->ready = false;
        send(*p, Regroup, nullptr, 0);
    }
    gone_ = 0;
    state_ = State::Lobby;
    broadcast_lobby();
    for (auto &p : peers_) flush(*p);
    return true;
}

void HubLink::end_alone() {
    if (!host_left_ || state_ != State::Started) return;
    state_ = State::Lost;
}

void HubLink::send_state(int to, const uint8_t *data, int n) {
    if (state_ != State::Started || n <= 0 || n > kMaxMessage - 2) return;
    std::vector<uint8_t> m{uint8_t(seat_), uint8_t(to)};
    m.insert(m.end(), data, data + n);
    for (size_t i = 0; i < peers_.size(); ++i)
        if (!host_ || to == 0 || to == peers_[i]->seat) {
            send(*peers_[i], States, m.data(), int(m.size()));
            flush(*peers_[i]);
        }
}

bool HubLink::receive_state(int &from, std::vector<uint8_t> &data) {
    if (states_.empty()) return false;
    from = states_.front().from;
    data = std::move(states_.front().data);
    states_.pop_front();
    return true;
}

int HubLink::read(uint8_t *buf, int max) {
    if (!inbox_.empty()) {
        const int n = std::min(max, int(inbox_.size()));
        std::memcpy(buf, inbox_.data(), size_t(n));
        inbox_.erase(inbox_.begin(), inbox_.begin() + n);
        return n;
    }
    if (state_ == State::Lost && !lost_reported_) {
        lost_reported_ = true;
        return -1;
    }
    return 0;
}

bool HubLink::write(const uint8_t *buf, int n) {
    if (state_ != State::Started) return false;
    Peer *next = peer_for_seat(host_ ? 2 : 0);
    if (!next || next->sock < 0) return false;
    send(*next, Data, buf, n);
    flush(*next);
    return true;
}

} // namespace app
