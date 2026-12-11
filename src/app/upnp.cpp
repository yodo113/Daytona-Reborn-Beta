#include "app/upnp.h"
#include "app/net_socket.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

using namespace app::net;

namespace app::upnp {

namespace {

std::string lower(std::string s) {
    for (char &c : s) c = char(std::tolower((unsigned char)c));
    return s;
}

std::string trim(const std::string &s) {
    size_t a = 0, b = s.size();
    while (a < b && (unsigned char)s[a] <= ' ') ++a;
    while (b > a && (unsigned char)s[b - 1] <= ' ') --b;
    return s.substr(a, b - a);
}

std::string dotted(uint32_t ip) {
    return std::to_string(ip >> 24) + "." + std::to_string((ip >> 16) & 255) + "." + std::to_string((ip >> 8) & 255) + "." +
           std::to_string(ip & 255);
}

// Connect with a time limit, then blocking sends and receives with one.
native_socket connect_to(const std::string &host, uint16_t port, int timeout_ms) {
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) != 0 || !res) return native_socket(-1);
    native_socket s = ::socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (!valid(s)) {
        freeaddrinfo(res);
        return s;
    }
    set_nonblocking(s, true);
    const int r = ::connect(s, res->ai_addr, socklen_t(res->ai_addrlen));
    freeaddrinfo(res);
    bool ok = r == 0;
    if (!ok && would_block(last_error())) {
        fd_set w, e;
        FD_ZERO(&w);
        FD_ZERO(&e);
        FD_SET(s, &w);
        FD_SET(s, &e);
        timeval tv{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
        if (::select(int(s + 1), nullptr, &w, &e, &tv) > 0 && FD_ISSET(s, &w)) {
            int err = 0;
            socklen_t len = sizeof err;
            getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char *>(&err), &len);
            ok = err == 0;
        }
    }
    if (!ok) {
        close_socket(s);
        return native_socket(-1);
    }
    set_nonblocking(s, false);
    set_timeouts(s, timeout_ms);
    return s;
}

} // namespace

bool parse_url(const std::string &url, std::string &host, uint16_t &port, std::string &path) {
    const std::string l = lower(url);
    if (l.rfind("http://", 0) != 0) return false;
    const size_t start = 7, slash = url.find('/', start);
    const std::string authority = url.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
    path = slash == std::string::npos ? "/" : url.substr(slash);
    const auto colon = authority.rfind(':');
    if (colon == std::string::npos) {
        host = authority;
        port = 80;
    } else {
        host = authority.substr(0, colon);
        const long p = std::strtol(authority.c_str() + colon + 1, nullptr, 10);
        if (p <= 0 || p > 65535) return false;
        port = uint16_t(p);
    }
    return !host.empty();
}

std::string header(const std::string &response, const std::string &name) {
    const std::string want = lower(name) + ":";
    size_t at = 0;
    while (at < response.size()) {
        size_t end = response.find('\n', at);
        if (end == std::string::npos) end = response.size();
        const std::string line = response.substr(at, end - at);
        if (trim(line).empty() && at > 0) break; // end of the headers
        if (lower(line).rfind(want, 0) == 0) return trim(line.substr(want.size()));
        at = end + 1;
    }
    return {};
}

std::string xml_value(const std::string &xml, const std::string &tag) {
    // <tag>, <ns:tag> or <tag attr...>
    size_t at = 0;
    while ((at = xml.find('<', at)) != std::string::npos) {
        size_t name_end = xml.find_first_of(" \t\r\n>/", at + 1);
        if (name_end == std::string::npos) return {};
        std::string name = xml.substr(at + 1, name_end - at - 1);
        if (const auto colon = name.find(':'); colon != std::string::npos) name = name.substr(colon + 1);
        const size_t close = xml.find('>', at);
        if (close == std::string::npos) return {};
        if (name == tag && xml[close - 1] != '/') {
            const size_t end = xml.find("</", close);
            return end == std::string::npos ? std::string() : trim(xml.substr(close + 1, end - close - 1));
        }
        at = close;
    }
    return {};
}

bool find_control(const std::string &location, const std::string &description, Control &out) {
    std::string base = xml_value(description, "URLBase");
    if (base.empty()) {
        std::string host, path;
        uint16_t port = 0;
        if (!parse_url(location, host, port, path)) return false;
        base = "http://" + host + ":" + std::to_string(port);
    }
    while (!base.empty() && base.back() == '/') base.pop_back();
    // each <service>...</service>: the WAN IP connection, else the PPP one
    for (const char *wanted : {"WANIPConnection", "WANPPPConnection"}) {
        size_t at = 0;
        while ((at = description.find("<service>", at)) != std::string::npos) {
            const size_t end = description.find("</service>", at);
            if (end == std::string::npos) break;
            const std::string service = description.substr(at, end - at);
            at = end;
            const std::string type = xml_value(service, "serviceType");
            if (type.find(wanted) == std::string::npos) continue;
            std::string control = xml_value(service, "controlURL");
            if (control.empty()) continue;
            if (lower(control).rfind("http://", 0) != 0) control = base + (control[0] == '/' ? "" : "/") + control;
            if (!parse_url(control, out.host, out.port, out.path)) continue;
            out.service = type;
            return true;
        }
    }
    return false;
}

uint32_t parse_ipv4(const std::string &s) {
    uint32_t ip = 0;
    int parts = 0;
    size_t at = 0;
    while (parts < 4) {
        size_t end = at;
        unsigned v = 0;
        while (end < s.size() && end - at < 4 && std::isdigit((unsigned char)s[end])) v = v * 10 + unsigned(s[end++] - '0');
        if (end == at || v > 255) return 0;
        ip = (ip << 8) | v;
        ++parts;
        if (parts < 4) {
            if (end >= s.size() || s[end] != '.') return 0;
            at = end + 1;
        } else if (end != s.size()) return 0;
    }
    return ip;
}

bool is_public(uint32_t ip) {
    const auto in = [ip](uint32_t net, int bits) { return (ip >> (32 - bits)) == (net >> (32 - bits)); };
    return ip && !in(0x0a000000, 8) && !in(0xac100000, 12) && !in(0xc0a80000, 16) && // private
           !in(0x64400000, 10) &&                                                    // shared by the provider (CGNAT)
           !in(0x7f000000, 8) && !in(0xa9fe0000, 16) && !in(0x00000000, 8) && (ip >> 28) < 14; // loopback, link-local, multicast
}

int http_status(const std::string &response) {
    if (response.rfind("HTTP/", 0) != 0) return 0;
    const auto space = response.find(' ');
    return space == std::string::npos ? 0 : std::atoi(response.c_str() + space + 1);
}

std::string http_body(const std::string &response) {
    const auto split = response.find("\r\n\r\n");
    if (split == std::string::npos) return {};
    std::string body = response.substr(split + 4);
    if (lower(header(response, "Transfer-Encoding")).find("chunked") == std::string::npos) return body;
    std::string out;
    size_t at = 0;
    while (at < body.size()) {
        const size_t line = body.find("\r\n", at);
        if (line == std::string::npos) break;
        const unsigned long n = std::strtoul(body.c_str() + at, nullptr, 16);
        if (!n) break;
        out += body.substr(line + 2, n);
        at = line + 2 + n + 2;
    }
    return out;
}

std::string http(const std::string &host, uint16_t port, const std::string &request, int timeout_ms) {
    net_init();
    native_socket s = connect_to(host, port, timeout_ms);
    if (!valid(s)) return {};
    size_t sent = 0;
    while (sent < request.size()) {
        const auto n = ::send(s, request.data() + sent, int(request.size() - sent), kNoSignal);
        if (n <= 0) {
            close_socket(s);
            return {};
        }
        sent += size_t(n);
    }
    std::string response;
    char buf[4096];
    const uint64_t deadline = now_ms() + uint64_t(timeout_ms);
    for (;;) {
        const auto n = ::recv(s, buf, int(sizeof buf), 0);
        if (n <= 0 || now_ms() > deadline || response.size() > (1u << 20)) break;
        response.append(buf, size_t(n));
    }
    close_socket(s);
    return response;
}

std::string soap(const Control &c, const char *action, const std::string &args, int timeout_ms) {
    const std::string body = "<?xml version=\"1.0\"?>\r\n"
                             "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
                             "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body>"
                             "<u:" + std::string(action) + " xmlns:u=\"" + c.service + "\">" + args +
                             "</u:" + action + "></s:Body></s:Envelope>\r\n";
    const std::string request = "POST " + c.path + " HTTP/1.1\r\n"
                                "Host: " + c.host + ":" + std::to_string(c.port) + "\r\n"
                                "Content-Type: text/xml; charset=\"utf-8\"\r\n"
                                "SOAPAction: \"" + c.service + "#" + action + "\"\r\n"
                                "Content-Length: " + std::to_string(body.size()) + "\r\n"
                                "Connection: close\r\n\r\n" + body;
    return http(c.host, c.port, request, timeout_ms);
}

std::string discover(int timeout_ms, uint32_t local_ip) {
    net_init();
    native_socket s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (!valid(s)) return {};
    set_timeouts(s, 250);
    if (local_ip) { // out of the house's network card, not a VPN's
        in_addr a{};
        a.s_addr = htonl(local_ip);
        setsockopt(s, IPPROTO_IP, IP_MULTICAST_IF, reinterpret_cast<const char *>(&a), sizeof a);
    }
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(1900);
    inet_pton(AF_INET, "239.255.255.250", &to.sin_addr);
    std::string found;
    const uint64_t deadline = now_ms() + uint64_t(timeout_ms);
    for (int round = 0; found.empty() && now_ms() < deadline; ++round) {
        if (round % 4 == 0) // ask again every second: a single datagram may be lost
            for (const char *target : {"urn:schemas-upnp-org:device:InternetGatewayDevice:1",
                                       "urn:schemas-upnp-org:service:WANIPConnection:1"}) {
                const std::string m = std::string("M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\n"
                                                  "MAN: \"ssdp:discover\"\r\nMX: 2\r\nST: ") + target + "\r\n\r\n";
                sendto(s, m.data(), int(m.size()), 0, reinterpret_cast<sockaddr *>(&to), sizeof to);
            }
        char buf[2048];
        const auto n = ::recv(s, buf, int(sizeof buf), 0);
        if (n > 0) found = header(std::string(buf, size_t(n)), "LOCATION");
    }
    close_socket(s);
    return found;
}

Result map_port(const std::string &location, uint16_t port, uint32_t local_ip, Control &control, int timeout_ms) {
    Result r;
    std::string host, path;
    uint16_t lport = 0;
    if (!parse_url(location, host, lport, path)) return r.state = Result::NoRouter, r;
    const std::string description = http_body(http(host, lport, "GET " + path + " HTTP/1.1\r\nHost: " + host + ":" +
                                                       std::to_string(lport) + "\r\nConnection: close\r\n\r\n", timeout_ms));
    if (!find_control(location, description, control)) return r.state = Result::NoRouter, r;
    const auto add = [&](unsigned lease) {
        return soap(control, "AddPortMapping",
                    "<NewRemoteHost></NewRemoteHost><NewExternalPort>" + std::to_string(port) +
                        "</NewExternalPort><NewProtocol>TCP</NewProtocol><NewInternalPort>" + std::to_string(port) +
                        "</NewInternalPort><NewInternalClient>" + dotted(local_ip) +
                        "</NewInternalClient><NewEnabled>1</NewEnabled><NewPortMappingDescription>Daytona Reborn"
                        "</NewPortMappingDescription><NewLeaseDuration>" + std::to_string(lease) + "</NewLeaseDuration>",
                    timeout_ms);
    };
    std::string answer = add(4 * 3600); // a lease: gone by itself should the game crash
    if (http_status(answer) != 200 && xml_value(http_body(answer), "errorCode") == "725") // permanent leases only
        answer = add(0);
    if (http_status(answer) != 200) return r.state = answer.empty() ? Result::NoRouter : Result::Refused, r;
    r.public_ip = parse_ipv4(xml_value(http_body(soap(control, "GetExternalIPAddress", "", timeout_ms)), "NewExternalIPAddress"));
    r.state = is_public(r.public_ip) ? Result::Mapped : Result::NotPublic;
    return r;
}

bool unmap_port(const Control &control, uint16_t port, int timeout_ms) {
    return http_status(soap(control, "DeletePortMapping",
                            "<NewRemoteHost></NewRemoteHost><NewExternalPort>" + std::to_string(port) +
                                "</NewExternalPort><NewProtocol>TCP</NewProtocol>",
                            timeout_ms)) == 200;
}

} // namespace app::upnp

namespace app {

PortMapper::PortMapper(uint16_t port, uint32_t local_ip, std::string location) : port_(port) {
    thread_ = std::thread([this, port, local_ip, location] {
        const std::string where = location.empty() ? upnp::discover(2500, local_ip) : location;
        upnp::Control control;
        upnp::Result r;
        if (where.empty()) r.state = upnp::Result::NoRouter;
        else r = upnp::map_port(where, port, local_ip, control);
        std::lock_guard<std::mutex> lock(mutex_);
        result_ = r;
        control_ = control;
    });
}

PortMapper::~PortMapper() {
    if (thread_.joinable()) thread_.join();
    if (result_.state == upnp::Result::Mapped || result_.state == upnp::Result::NotPublic)
        upnp::unmap_port(control_, port_);
}

upnp::Result PortMapper::result() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return result_;
}

} // namespace app
