#include "app/relay_bridge.h"
#include "app/i18n.h"

#include "app/hub_link.h"
#include "app/net_socket.h"
#include "app/mac_relay_socket.h"
#if defined(M2_RELAY_CURL) && !defined(_WIN32)
#include "app/relay_curl_websocket.h"
#endif

#include <algorithm>
#include <atomic>
#include <cctype>
#include <charconv>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")
#endif

namespace app {

using namespace app::net;

namespace {
constexpr size_t kMaxRecord = 65535;  // a record's length field
constexpr int kConnectMs = 8000;

std::string upper_alnum(const std::string &s) {
    std::string out;
    for (char c : s)
        if (std::isalnum((unsigned char)c)) out += char(std::toupper((unsigned char)c));
    return out;
}

// ---- WebSocket client: WinHTTP on Windows, optional TLS libcurl on Linux ----
#if defined(M2_RELAY_CURL) && !defined(_WIN32)
using WebSocket = CurlRelayWebSocket;
#else
class WebSocket {
public:
    ~WebSocket() { close(); }
    // false: error() says why
    bool connect(bool secure, const std::string &host, uint16_t port, const std::string &path);
    bool send(const std::vector<uint8_t> &bytes);
    // one whole message; false once closed (close_code() then)
    bool receive(std::vector<uint8_t> &message);
    void close();
    int close_code() const { return close_code_; }
    const std::string &error() const { return error_; }

private:
    std::string error_;
    int close_code_ = 0;
    std::mutex send_lock_;
#ifdef _WIN32
    HINTERNET session_ = nullptr, connection_ = nullptr, socket_ = nullptr;
#endif
};

#ifdef _WIN32
std::wstring widen(const std::string &s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

bool WebSocket::connect(bool secure, const std::string &host, uint16_t port, const std::string &path) {
    session_ = WinHttpOpen(L"DaytonaReborn", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                           WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session_) // before Windows 8.1
        session_ = WinHttpOpen(L"DaytonaReborn", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                               WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session_) return error_ = TX_KEY("Relais Internet injoignable."), false;
    // a relay that takes the connection and never answers must not hold us
    WinHttpSetTimeouts(session_, kConnectMs, kConnectMs, kConnectMs, kConnectMs);
    connection_ = WinHttpConnect(session_, widen(host).c_str(), port, 0);
    HINTERNET request = connection_
        ? WinHttpOpenRequest(connection_, L"GET", widen(path).c_str(), nullptr, WINHTTP_NO_REFERER,
                             WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0)
        : nullptr;
    bool ok = request && WinHttpSetOption(request, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0) &&
              WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0) &&
              WinHttpReceiveResponse(request, nullptr);
    DWORD status = 0, size = sizeof status;
    if (ok)
        ok = WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                                 &status, &size, WINHTTP_NO_HEADER_INDEX) && status == 101;
    if (ok) socket_ = WinHttpWebSocketCompleteUpgrade(request, 0);
    if (request) WinHttpCloseHandle(request);
    if (!socket_) {
        error_ = status && status != 101 ? TX_KEY("Le relais Internet a refusé la connexion.") : TX_KEY("Relais Internet injoignable.");
        return false;
    }
    // once in, the lobby may stay quiet for minutes: no receive time-out
    DWORD never = 0xFFFFFFFFu;
    WinHttpSetOption(socket_, WINHTTP_OPTION_RECEIVE_TIMEOUT, &never, sizeof never);
    return true;
}

bool WebSocket::send(const std::vector<uint8_t> &bytes) {
    std::lock_guard<std::mutex> lock(send_lock_);
    if (!socket_) return false;
    return WinHttpWebSocketSend(socket_, WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE,
                                const_cast<uint8_t *>(bytes.data()), DWORD(bytes.size())) == NO_ERROR;
}

bool WebSocket::receive(std::vector<uint8_t> &message) {
    message.clear();
    uint8_t buf[16384];
    for (;;) {
        HINTERNET s = socket_;
        if (!s) return false;
        DWORD got = 0;
        WINHTTP_WEB_SOCKET_BUFFER_TYPE type{};
        if (WinHttpWebSocketReceive(s, buf, sizeof buf, &got, &type) != NO_ERROR) return false;
        if (type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) {
            USHORT code = 0;
            BYTE reason[128];
            DWORD reason_size = 0;
            if (WinHttpWebSocketQueryCloseStatus(s, &code, reason, sizeof reason, &reason_size) == NO_ERROR)
                close_code_ = code;
            return false;
        }
        message.insert(message.end(), buf, buf + got);
        if (type == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE) return true;
        if (type == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE) message.clear(); // binary only
    }
}

void WebSocket::close() {
    std::lock_guard<std::mutex> lock(send_lock_);
    // closing the handle ends a receive waiting on another thread
    if (socket_) WinHttpCloseHandle(socket_), socket_ = nullptr;
    if (connection_) WinHttpCloseHandle(connection_), connection_ = nullptr;
    if (session_) WinHttpCloseHandle(session_), session_ = nullptr;
}
#else
bool WebSocket::connect(bool, const std::string &, uint16_t, const std::string &) {
    error_ = TX_KEY("Relais Internet non disponible sur ce système.");
    return false;
}
bool WebSocket::send(const std::vector<uint8_t> &) { return false; }
bool WebSocket::receive(std::vector<uint8_t> &) { return false; }
void WebSocket::close() {}
#endif
#endif // optional libcurl backend

struct Local {
    long long sock = -1;
    std::vector<uint8_t> out;
};
} // namespace

// ---- records ----

void RelayBridge::put_record(std::vector<uint8_t> &out, uint8_t type, uint8_t channel, const uint8_t *bytes, size_t n) {
    do {
        const size_t part = std::min(n, kMaxRecord);
        out.push_back(type);
        out.push_back(channel);
        out.push_back(uint8_t(part & 255));
        out.push_back(uint8_t(part >> 8));
        if (part) out.insert(out.end(), bytes, bytes + part);
        bytes += part;
        n -= part;
    } while (n);
}

bool RelayBridge::parse_records(const uint8_t *data, size_t n, std::vector<Record> &out) {
    size_t o = 0;
    while (o + 4 <= n) {
        const size_t len = size_t(data[o + 2]) | size_t(data[o + 3]) << 8;
        if (o + 4 + len > n) return false;
        Record r;
        r.type = data[o];
        r.channel = data[o + 1];
        r.bytes.assign(data + o + 4, data + o + 4 + len);
        out.push_back(std::move(r));
        o += 4 + len;
    }
    return o == n;
}

bool RelayBridge::parse_relay(const std::string &relay, bool &secure, std::string &host, uint16_t &port) {
    std::string s = relay;
    while (!s.empty() && std::isspace((unsigned char)s.back())) s.pop_back();
    size_t start = 0;
    while (start < s.size() && std::isspace((unsigned char)s[start])) ++start;
    s = s.substr(start);
    std::string lower = s;
    for (char &c : lower) c = char(std::tolower((unsigned char)c));
    size_t rest;
    if (lower.rfind("https://", 0) == 0) secure = true, rest = 8;
    else if (lower.rfind("wss://", 0) == 0) secure = true, rest = 6;
    else if (lower.rfind("http://", 0) == 0) secure = false, rest = 7;
    else if (lower.rfind("ws://", 0) == 0) secure = false, rest = 5;
    else return false;
    std::string authority = s.substr(rest, s.find('/', rest) == std::string::npos ? std::string::npos : s.find('/', rest) - rest);
    port = secure ? 443 : 80;
    const size_t colon = authority.rfind(':');
    if (colon != std::string::npos && authority.find(']') == std::string::npos) {
        const int p = std::atoi(authority.c_str() + colon + 1);
        if (p <= 0 || p > 65535) return false;
        port = uint16_t(p);
        authority.resize(colon);
    }
    host = authority;
    return !host.empty();
}

std::string RelayBridge::room_of(const std::string &code) {
    uint32_t local = 0, pub = 0;
    uint16_t port = 0;
    constexpr std::string_view prefix = "daytona-reborn://room/";
    if (code.starts_with(prefix)) {
        const auto id = code.substr(prefix.size());
        return id.size() == 96 && id.find_first_not_of("0123456789abcdef") == id.npos ? id : "";
    }
    if (HubLink::decode_parts(code, local, pub, port)) // written again: the host's own spelling
        return upper_alnum(HubLink::encode_code(local, port, pub)).substr(2);
    std::vector<std::string> hosts;
    if (!HubLink::decode_hosts(code, hosts, port) || hosts.empty()) return {};
    return upper_alnum(hosts[0] + std::to_string(port));
}

// ---- the bridge ----

struct RelayBridge::Impl {
    bool is_host = false;
    uint16_t hub_port = 0;
    std::string relay, room;
    WebSocket ws;
    mutable std::mutex lock;
    State state = State::Connecting;
    std::string error;
    std::atomic<bool> stop{false}, ws_closed{false};
    std::atomic<uint64_t> sent{0};
    std::atomic<uint16_t> local_port{0};
    Invitation invite;
    std::atomic<int> announce_course{-1};
    std::atomic<bool> lobby_open{true};
    int batch = 6; // ms: what comes in this long leaves as one message
    std::deque<std::vector<uint8_t>> inbox; // from the relay, under `lock`
    long long listener = -1;               // a guest's, for HubLink
    std::map<uint8_t, Local> locals;       // host: channel -> its connection to the hub; guest: 0 -> HubLink's
    std::thread worker, receiver;

    void set(State s, const std::string &why = {}) {
        std::lock_guard<std::mutex> g(lock);
        if (state == State::Failed || state == State::Closed) return;
        state = s;
        if (!why.empty()) error = why;
    }
    void run();
    void receive_loop();
    bool open_channel(uint8_t ch);
    void close_local(uint8_t ch, std::vector<uint8_t> &pending);
};

void RelayBridge::Impl::receive_loop() {
    std::vector<uint8_t> m;
    while (ws.receive(m)) {
        std::lock_guard<std::mutex> g(lock);
        inbox.push_back(std::move(m));
        m = {};
    }
    ws_closed = true;
}

bool RelayBridge::Impl::open_channel(uint8_t ch) {
#ifndef _WIN32
    if (stop) return false;
#endif
    native_socket s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (!mac_relay::for_select(s)) { if(valid(s)) close_socket(s); return false; }
    sockaddr_in a{};
#ifdef __APPLE__
    a.sin_len=sizeof a;
#endif
    a.sin_family = AF_INET;
    a.sin_port = htons(hub_port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (::connect(s, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0) {
        close_socket(s);
        return false;
    }
    int one = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&one), sizeof one);
    if (!set_nonblocking(s)) { close_socket(s); return false; }
#ifndef _WIN32
    if (stop) { close_socket(s); return false; }
#endif
    locals[ch].sock = static_cast<long long>(s);
    return true;
}

void RelayBridge::Impl::close_local(uint8_t ch, std::vector<uint8_t> &pending) {
    auto it = locals.find(ch);
    if (it == locals.end()) return;
    if (it->second.sock >= 0) close_socket(it->second.sock);
    locals.erase(it);
    if (is_host) put_record(pending, Close, ch, nullptr, 0);
}

void RelayBridge::Impl::run() {
#ifndef _WIN32
    if (stop) return;
#endif
    bool secure = false;
    std::string host;
    uint16_t port = 0;
    if (!parse_relay(relay, secure, host, port)) return set(State::Failed, TX_KEY("Adresse du relais Internet illisible."));
    const std::string route = !is_host && room.size() == 96 ? "/v1/invite/" : "/v1/room/";
    if (!ws.connect(secure, host, port, route + room + (is_host ? "?role=host" : "?role=guest")))
        return set(State::Failed, ws.error());
#ifndef _WIN32
    if (stop) return;
#endif
    receiver = std::thread([this] { receive_loop(); });
    // a refusal comes as an immediate close: give it a moment before Ready
    for (int i = 0; i < 40 && !ws_closed && !stop; ++i) {
        {
            std::lock_guard<std::mutex> g(lock);
            if (!inbox.empty()) break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    std::vector<uint8_t> pending; // to the relay
    uint64_t last_send = 0;
    bool ready = false;
    bool advertised_open = true;
    while (!stop) {
        if (ws_closed) {
            std::lock_guard<std::mutex> g(lock);
            if (inbox.empty()) break;
        }
        if (!ready) set(State::Ready), ready = true;
        // the relay's news
        std::deque<std::vector<uint8_t>> in;
        {
            std::lock_guard<std::mutex> g(lock);
            in.swap(inbox);
        }
        for (auto &m : in) {
#ifndef _WIN32
            if (stop) break;
#endif
            if (is_host) {
                std::vector<Record> records;
                parse_records(m.data(), m.size(), records);
                for (auto &r : records) {
#ifndef _WIN32
                    if (stop) break;
#endif
                    if (r.type == Invite) {
                        const auto decoded = decode_invitation(secure, host, port, r);
                        if (!decoded.url.empty()) {
                            std::lock_guard<std::mutex> guard(lock);
                            if (!stop) {
                                invite.url = decoded.url;
                                invite.discord = decoded.discord;
                            }
                        }
                    } else if (r.type == Posted || r.type == PostFailed) {
                        std::lock_guard<std::mutex> guard(lock);
                        invite.status = r.type == Posted ? Announcement::Published : Announcement::Failed;
                    } else if (r.type == Open) {
                        if (!open_channel(r.channel)) put_record(pending, Close, r.channel, nullptr, 0);
                    } else if (r.type == Close) {
                        auto it = locals.find(r.channel);
                        if (it != locals.end()) close_socket(it->second.sock), locals.erase(it);
                    } else if (r.type == Data) {
                        auto it = locals.find(r.channel);
                        if (it != locals.end()) it->second.out.insert(it->second.out.end(), r.bytes.begin(), r.bytes.end());
                    }
                }
            } else {
                auto &l = locals[0]; // kept until HubLink connects
                l.out.insert(l.out.end(), m.begin(), m.end());
            }
        }
#ifndef _WIN32
        if (stop) break;
#endif
        const bool open = lobby_open.load();
        if (is_host && open != advertised_open) {
            const uint8_t value = open ? 1 : 0;
            put_record(pending, Admission, 0, &value, 1);
            advertised_open = open;
        }
        const int course = announce_course.exchange(-1);
        if (course >= 0) {
            const uint8_t choice = uint8_t(course);
            put_record(pending, Announce, 0, &choice, 1);
        }
        // the local connections
        fd_set r;
        FD_ZERO(&r);
        long long top = -1;
        if (listener >= 0 && (locals.find(0) == locals.end() || locals[0].sock < 0)) {
            FD_SET(native_socket(listener), &r);
            top = std::max(top, listener);
        }
        for (auto &[ch, l] : locals)
            if (l.sock >= 0) {
                FD_SET(native_socket(l.sock), &r);
                top = std::max(top, l.sock);
            }
        timeval tv{0, 2000};
        if (top >= 0) ::select(int(top + 1), &r, nullptr, nullptr, &tv);
        else std::this_thread::sleep_for(std::chrono::milliseconds(2));
        if (listener >= 0 && FD_ISSET(native_socket(listener), &r)) {
            native_socket s = ::accept(native_socket(listener), nullptr, nullptr);
            if (valid(s) && (!mac_relay::for_select(s) || !set_nonblocking(s))) { close_socket(s); s=-1; }
            if (valid(s)) {
                int one = 1;
                setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&one), sizeof one);
                locals[0].sock = static_cast<long long>(s);
            }
        }
        std::vector<uint8_t> gone;
        for (auto &[ch, l] : locals) {
            if (l.sock < 0) continue;
            if (FD_ISSET(native_socket(l.sock), &r)) {
                uint8_t buf[16384];
                for (;;) {
                    const int n = int(::recv(native_socket(l.sock), reinterpret_cast<char *>(buf), sizeof buf, 0));
                    if (n > 0) {
                        if (is_host) put_record(pending, Data, ch, buf, size_t(n));
                        else pending.insert(pending.end(), buf, buf + n);
                        continue;
                    }
                    if (n == 0 || !would_block(last_error())) gone.push_back(ch);
                    break;
                }
            }
            while (!l.out.empty()) { // to the local connection
                const int n = int(::send(native_socket(l.sock), reinterpret_cast<const char *>(l.out.data()), int(l.out.size()), kNoSignal));
                if (n > 0) l.out.erase(l.out.begin(), l.out.begin() + n);
                else {
                    if (n < 0 && !would_block(last_error())) gone.push_back(ch);
                    break;
                }
            }
        }
        for (uint8_t ch : gone) {
            if (!is_host) { // HubLink let go: the party is over for this player
                stop = true;
                break;
            }
            close_local(ch, pending);
        }
        if (!pending.empty() && now_ms() - last_send >= uint64_t(batch)) {
            if (ws.send(pending)) ++sent;
            pending.clear();
            last_send = now_ms();
        }
    }
    if (!pending.empty() && !ws_closed
#ifndef _WIN32
        && !stop
#endif
        && ws.send(pending)) ++sent;
    // the relay gone: close the local connections, HubLink sees the others leave
    for (auto &[ch, l] : locals)
        if (l.sock >= 0) close_socket(l.sock);
    locals.clear();
    if (!stop || ws_closed) {
        const int code = ws.close_code();
        set(ready ? State::Closed : State::Failed,
            code == 4004 ? TX_KEY("Le relais ne trouve pas cette partie (l'hôte n'y est pas).")
            : code == 4003 ? TX_KEY("Partie pleine sur le relais.")
            : code == 4001 ? TX_KEY("Ce code de partie est déjà utilisé sur le relais.")
            : code == 4000 ? TX_KEY("L'hôte a quitté la partie.")
                           : TX_KEY("Liaison avec le relais Internet perdue."));
    }
}

bool RelayBridge::internet_available() {
#if defined(_WIN32)
    return true; // WinHTTP backend compiled; network/account still not known
#elif defined(M2_RELAY_CURL)
    return CurlRelayWebSocket::supported(true);
#else
    return false;
#endif
}

bool RelayBridge::can_use_relay(const std::string &relay) {
    if (!internet_available()) return false;
    bool secure = false; std::string host; uint16_t port = 0;
    if (!parse_relay(relay, secure, host, port)) return false;
#if defined(M2_RELAY_CURL) && !defined(_WIN32)
    // Require canonical endpoint, not arbitrary URL components which the legacy parser ignores.
    // Optional single slash (the Windows config's usual endpoint form).
    auto scheme=relay.find("://"); if(scheme==std::string::npos) return false;
    auto authority=relay.substr(scheme+3);
    if(!authority.empty() && authority.back()=='/') authority.pop_back();
    auto colon=authority.find(':');
    if(authority.substr(0,colon)!=host) return false;
    if(colon!=std::string::npos){
        const auto text=std::string_view(authority).substr(colon+1);
        unsigned value=0; auto r=std::from_chars(text.data(),text.data()+text.size(),value);
        if(r.ec!=std::errc{} || r.ptr!=text.data()+text.size() || value!=port) return false;
    }
    return CurlRelayWebSocket::public_target(secure, host, port);
#else
    return true; // Windows existing WinHTTP config rules
#endif
}

int RelayBridge::batch_ms(int frames) {
    // a game writes one burst per frame (60 a second): gather `frames` of them
    frames = std::clamp(frames, 1, 4);
    return 6 + (frames - 1) * 17;
}

std::unique_ptr<RelayBridge> RelayBridge::host(const std::string &relay, const std::string &room, uint16_t hub_port, int frames) {
    net_init();
    std::unique_ptr<RelayBridge> b(new RelayBridge());
    b->impl_ = std::make_unique<Impl>();
    Impl &i = *b->impl_;
    i.is_host = true;
#ifndef _WIN32
    if (!can_use_relay(relay) || !hub_port || room.empty()) {
        i.state = State::Failed;
        i.error = TX_KEY("Relais Internet non disponible sur ce système.");
        return b;
    }
#endif
    i.hub_port = hub_port;
    i.batch = batch_ms(frames);
    i.relay = relay;
    i.room = upper_alnum(room);
    i.worker = std::thread([&i] { i.run(); });
    return b;
}

std::unique_ptr<RelayBridge> RelayBridge::guest(const std::string &relay, const std::string &room, int frames) {
    net_init();
    std::unique_ptr<RelayBridge> b(new RelayBridge());
    b->impl_ = std::make_unique<Impl>();
    Impl &i = *b->impl_;
#ifndef _WIN32
    if (!can_use_relay(relay) || room.empty()) {
        i.state = State::Failed;
        i.error = TX_KEY("Relais Internet non disponible sur ce système.");
        return b;
    }
#endif
    i.batch = batch_ms(frames);
    i.relay = relay;
    i.room = room.size() == 96 ? room : upper_alnum(room);
    native_socket s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in a{};
#ifdef __APPLE__
    a.sin_len=sizeof a;
#endif
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t len = sizeof a;
    if (!mac_relay::for_select(s) || !set_nonblocking(s) || ::bind(s, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0 || ::listen(s, 1) != 0 ||
        ::getsockname(s, reinterpret_cast<sockaddr *>(&a), &len) != 0 ||
        a.sin_family != AF_INET || ntohl(a.sin_addr.s_addr) != INADDR_LOOPBACK || !a.sin_port) {
        if (valid(s)) close_socket(s);
        i.state = State::Failed;
        i.error = TX_KEY("Relais Internet : impossible d'ouvrir le pont local.");
        return b;
    }
    i.listener = static_cast<long long>(s);
    i.local_port = ntohs(a.sin_port);
    i.worker = std::thread([&i] { i.run(); });
    return b;
}

RelayBridge::~RelayBridge() {
    if (!impl_) return;
#ifndef _WIN32
    cancel();
#else
    impl_->stop = true;
#endif
    if (impl_->worker.joinable()) impl_->worker.join();
    impl_->ws.close();
    if (impl_->receiver.joinable()) impl_->receiver.join();
    if (impl_->listener >= 0) close_socket(impl_->listener);
}

RelayBridge::State RelayBridge::state() const {
    std::lock_guard<std::mutex> g(impl_->lock);
    return impl_->state;
}

std::string RelayBridge::error() const {
    std::lock_guard<std::mutex> g(impl_->lock);
    return impl_->error;
}

void RelayBridge::set_lobby_open(bool open) { if (!impl_->stop) impl_->lobby_open = open; }

void RelayBridge::cancel() {
    impl_->stop = true;
    impl_->lobby_open = false;
#if defined(M2_RELAY_CURL) && !defined(_WIN32)
    impl_->ws.request_stop();
#endif
    std::lock_guard<std::mutex> guard(impl_->lock);
    impl_->invite = {};
    if (impl_->state != State::Failed) impl_->state = State::Closed;
}

RelayBridge::Invitation RelayBridge::decode_invitation(bool secure, const std::string &host, uint16_t port, const Record &r) {
    if (r.type != Invite || r.bytes.size() != 96) return {};
    const std::string id(r.bytes.begin(), r.bytes.end());
    if (id.find_first_not_of("0123456789abcdef") != id.npos) return {};
    const std::string base = std::string(secure ? "https://" : "http://") + host +
        (port == (secure ? 443 : 80) ? "" : ":" + std::to_string(port));
    return {base + "/join/" + id, r.channel == 1, Announcement::Available};
}

RelayBridge::Invitation RelayBridge::invitation() const {
    std::lock_guard<std::mutex> guard(impl_->lock);
#ifndef _WIN32
    if (impl_->stop || impl_->state == State::Closed || impl_->state == State::Failed) return {};
#endif
    return impl_->invite;
}

void RelayBridge::announce(unsigned course) {
    std::lock_guard<std::mutex> guard(impl_->lock);
    auto &invite = impl_->invite;
    if (impl_->stop || !invite.discord || course > 2 || (invite.status != Announcement::Available && invite.status != Announcement::Failed)) return;
    invite.status = Announcement::Sending;
    impl_->announce_course = int(course);
}

uint16_t RelayBridge::local_port() const { return impl_->local_port; }
uint64_t RelayBridge::messages_sent() const { return impl_->sent; }

} // namespace app
