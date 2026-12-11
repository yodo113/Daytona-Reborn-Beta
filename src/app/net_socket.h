// Small socket helpers shared by the network game (app/hub_link.cpp) and the
// router port opening (app/upnp.cpp): Winsock on Windows, POSIX elsewhere.
#pragma once

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

#include <chrono>
#include <cstdint>

namespace app::net {

#ifdef _WIN32
using native_socket = SOCKET;
inline int last_error() { return WSAGetLastError(); }
inline bool would_block(int e) { return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS || e == WSAEALREADY; }
inline void close_socket(long long s) { closesocket(native_socket(s)); }
inline bool set_nonblocking(long long s, bool on = true) {
    u_long v = on ? 1 : 0;
    return ioctlsocket(native_socket(s), FIONBIO, &v) == 0;
}
inline void net_init() {
    struct WsaInit {
        WsaInit() { WSADATA d; WSAStartup(MAKEWORD(2, 2), &d); }
        ~WsaInit() { WSACleanup(); }
    };
    static WsaInit init;
}
constexpr int kNoSignal = 0;
inline void set_timeouts(long long s, int ms) {
    DWORD v = DWORD(ms);
    setsockopt(native_socket(s), SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char *>(&v), sizeof v);
    setsockopt(native_socket(s), SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char *>(&v), sizeof v);
}
#else
using native_socket = int;
inline int last_error() { return errno; }
inline bool would_block(int e) { return e == EAGAIN || e == EWOULDBLOCK || e == EINPROGRESS || e == EALREADY; }
inline void close_socket(long long s) { ::close(native_socket(s)); }
inline bool set_nonblocking(long long s, bool on = true) {
    const int flags = fcntl(native_socket(s), F_GETFL, 0);
    return flags >= 0 && fcntl(native_socket(s), F_SETFL, on ? flags | O_NONBLOCK : flags & ~O_NONBLOCK) == 0;
}
inline void net_init() {}
#ifdef MSG_NOSIGNAL
constexpr int kNoSignal = MSG_NOSIGNAL;
#else
constexpr int kNoSignal = 0;
#endif
inline void set_timeouts(long long s, int ms) {
    timeval v{ms / 1000, (ms % 1000) * 1000};
    setsockopt(native_socket(s), SOL_SOCKET, SO_RCVTIMEO, &v, sizeof v);
    setsockopt(native_socket(s), SOL_SOCKET, SO_SNDTIMEO, &v, sizeof v);
}
#endif

inline bool valid(native_socket s) { return static_cast<long long>(s) >= 0; }

inline uint64_t now_ms() {
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

} // namespace app::net
