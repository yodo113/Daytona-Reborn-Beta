// Opening the network game's port on the router (src/app/upnp.cpp), against
// a fake router on 127.0.0.1: its description, AddPortMapping (accepted,
// refused, permanent leases only), the public address (a real one, or one
// shared by the provider), DeletePortMapping when the party ends, no router
// at all. Plus the helpers (headers, XML, chunked bodies, addresses) and the
// party code carrying a public address, a guest trying it after the local one.

#include "app/hub_link.h"
#include "app/net_socket.h"
#include "app/upnp.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace app;

namespace {
int failures = 0;
void check(bool ok, const char *what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

// A router that answers one HTTP request per connection.
class FakeRouter {
public:
    using Handler = std::function<std::string(const std::string &request)>;
    explicit FakeRouter(Handler h) : handler_(std::move(h)) {
        net::net_init();
        listen_ = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(0x7f000001);
        a.sin_port = 0;
        ::bind(listen_, reinterpret_cast<sockaddr *>(&a), sizeof a);
        ::listen(listen_, 8);
        socklen_t len = sizeof a;
        getsockname(listen_, reinterpret_cast<sockaddr *>(&a), &len);
        port_ = ntohs(a.sin_port);
        net::set_nonblocking(listen_, true);
        thread_ = std::thread([this] { run(); });
    }
    ~FakeRouter() {
        stop_ = true;
        thread_.join();
        net::close_socket(listen_);
    }
    uint16_t port() const { return port_; }
    std::string location() const { return "http://127.0.0.1:" + std::to_string(port_) + "/rootDesc.xml"; }
    std::vector<std::string> requests() {
        std::lock_guard<std::mutex> l(m_);
        return requests_;
    }

private:
    void run() {
        while (!stop_) {
            net::native_socket c = ::accept(listen_, nullptr, nullptr);
            if (!net::valid(c)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
                continue;
            }
            net::set_nonblocking(c, false);
            net::set_timeouts(c, 1000);
            std::string req;
            char buf[4096];
            for (;;) {
                const auto n = ::recv(c, buf, sizeof buf, 0);
                if (n <= 0) break;
                req.append(buf, size_t(n));
                const auto end = req.find("\r\n\r\n");
                if (end == std::string::npos) continue;
                const auto len = upnp::header(req, "Content-Length");
                if (req.size() >= end + 4 + size_t(std::atoi(len.c_str()))) break;
            }
            {
                std::lock_guard<std::mutex> l(m_);
                requests_.push_back(req);
            }
            const std::string resp = handler_(req);
            ::send(c, resp.data(), int(resp.size()), 0);
            net::close_socket(c);
        }
    }
    Handler handler_;
    net::native_socket listen_;
    uint16_t port_ = 0;
    std::atomic<bool> stop_{false};
    std::thread thread_;
    std::mutex m_;
    std::vector<std::string> requests_;
};

const char *kDescription =
    "<?xml version=\"1.0\"?><root xmlns=\"urn:schemas-upnp-org:device-1-0\"><device>"
    "<deviceType>urn:schemas-upnp-org:device:InternetGatewayDevice:1</deviceType><deviceList><device>"
    "<serviceList><service><serviceType>urn:schemas-upnp-org:service:WANCommonInterfaceConfig:1</serviceType>"
    "<controlURL>/ctl/CmnIfCfg</controlURL></service></serviceList><deviceList><device><serviceList>"
    "<service><serviceType>urn:schemas-upnp-org:service:WANIPConnection:1</serviceType>"
    "<serviceId>urn:upnp-org:serviceId:WANIPConn1</serviceId><controlURL>/ctl/IPConn</controlURL></service>"
    "</serviceList></device></deviceList></device></deviceList></device></root>";

std::string ok(const std::string &body) {
    return "HTTP/1.1 200 OK\r\nContent-Type: text/xml\r\nContent-Length: " + std::to_string(body.size()) +
           "\r\nConnection: close\r\n\r\n" + body;
}
std::string fault(int code) {
    const std::string body = "<s:Envelope><s:Body><s:Fault><detail><UPnPError><errorCode>" + std::to_string(code) +
                             "</errorCode></UPnPError></detail></s:Fault></s:Body></s:Envelope>";
    return "HTTP/1.1 500 Internal Server Error\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
}
std::string external(const char *ip) {
    return ok(std::string("<s:Envelope><s:Body><u:GetExternalIPAddressResponse><NewExternalIPAddress>") + ip +
              "</NewExternalIPAddress></u:GetExternalIPAddressResponse></s:Body></s:Envelope>");
}

// The router's behaviour for AddPortMapping (and the address it reports).
FakeRouter::Handler router(std::function<std::string(const std::string &)> add, const char *ip) {
    return [add, ip](const std::string &req) -> std::string {
        if (req.rfind("GET /rootDesc.xml", 0) == 0) return ok(kDescription);
        if (req.find("#AddPortMapping") != std::string::npos) return add(req);
        if (req.find("#GetExternalIPAddress") != std::string::npos) return external(ip);
        if (req.find("#DeletePortMapping") != std::string::npos) return ok("<s:Envelope/>");
        return "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n";
    };
}

int count(const std::vector<std::string> &reqs, const char *what) {
    int n = 0;
    for (auto &r : reqs) n += r.find(what) != std::string::npos;
    return n;
}
} // namespace

int main() {
    const uint32_t local = (192u << 24) | (168u << 16) | (1u << 8) | 42u;

    // ---- helpers ----
    {
        std::string host, path;
        uint16_t port = 0;
        check(upnp::parse_url("http://192.168.1.1:5000/rootDesc.xml", host, port, path) && host == "192.168.1.1" &&
                  port == 5000 && path == "/rootDesc.xml", "parse_url");
        check(upnp::parse_url("http://router/", host, port, path) && port == 80 && path == "/", "parse_url default port");
        check(upnp::header("HTTP/1.1 200 OK\r\nCACHE-CONTROL: max-age=120\r\nLocation: http://x:1/d.xml\r\n\r\n", "LOCATION") ==
                  "http://x:1/d.xml", "header, any case");
        check(upnp::xml_value("<a><s:NewExternalIPAddress>1.2.3.4</s:NewExternalIPAddress></a>", "NewExternalIPAddress") ==
                  "1.2.3.4", "xml value with a namespace");
        check(upnp::http_body("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n6\r\n world\r\n0\r\n\r\n") ==
                  "hello world", "chunked body");
        check(upnp::parse_ipv4("203.0.113.7") == ((203u << 24) | (113u << 8) | 7u) && !upnp::parse_ipv4("1.2.3") &&
                  !upnp::parse_ipv4("300.1.1.1"), "parse_ipv4");
        check(upnp::is_public(upnp::parse_ipv4("203.0.113.7")) && !upnp::is_public(local) &&
                  !upnp::is_public(upnp::parse_ipv4("10.2.0.2")) && !upnp::is_public(upnp::parse_ipv4("100.64.3.4")) &&
                  !upnp::is_public(upnp::parse_ipv4("172.20.0.1")) && !upnp::is_public(0), "public or not");
        upnp::Control c;
        check(upnp::find_control("http://192.168.1.1:5000/rootDesc.xml", kDescription, c) && c.host == "192.168.1.1" &&
                  c.port == 5000 && c.path == "/ctl/IPConn" && c.service == "urn:schemas-upnp-org:service:WANIPConnection:1",
              "the WAN IP connection's control URL");
    }

    // ---- a router that accepts ----
    {
        FakeRouter r(router([](const std::string &) { return ok("<s:Envelope/>"); }, "203.0.113.7"));
        upnp::Control c;
        const auto res = upnp::map_port(r.location(), 15112, local, c);
        check(res.state == upnp::Result::Mapped && res.public_ip == upnp::parse_ipv4("203.0.113.7"), "mapped, public address");
        auto reqs = r.requests();
        check(count(reqs, "<NewInternalClient>192.168.1.42</NewInternalClient>") == 1 &&
                  count(reqs, "<NewExternalPort>15112</NewExternalPort>") == 1 && count(reqs, "<NewProtocol>TCP</NewProtocol>") == 1 &&
                  count(reqs, "<NewLeaseDuration>14400</NewLeaseDuration>") == 1, "the mapping asked for");
        check(upnp::unmap_port(c, 15112) && count(r.requests(), "#DeletePortMapping") == 1, "mapping removed");
    }
    // ---- refused (port taken) ----
    {
        FakeRouter r(router([](const std::string &) { return fault(718); }, "203.0.113.7"));
        upnp::Control c;
        check(upnp::map_port(r.location(), 15112, local, c).state == upnp::Result::Refused, "refused");
    }
    // ---- permanent leases only ----
    {
        FakeRouter r(router([](const std::string &req) {
            return req.find("<NewLeaseDuration>0<") != std::string::npos ? ok("<s:Envelope/>") : fault(725);
        }, "203.0.113.7"));
        upnp::Control c;
        check(upnp::map_port(r.location(), 15112, local, c).state == upnp::Result::Mapped &&
                  count(r.requests(), "#AddPortMapping") == 2, "a permanent lease, asked again");
    }
    // ---- an address shared by the provider ----
    {
        FakeRouter r(router([](const std::string &) { return ok("<s:Envelope/>"); }, "100.64.3.4"));
        upnp::Control c;
        check(upnp::map_port(r.location(), 15112, local, c).state == upnp::Result::NotPublic, "provider-shared address");
    }
    // ---- no router there ----
    {
        upnp::Control c;
        uint16_t closed;
        { FakeRouter gone(router(nullptr, "")); closed = gone.port(); }
        check(upnp::map_port("http://127.0.0.1:" + std::to_string(closed) + "/rootDesc.xml", 15112, local, c, 500).state ==
                  upnp::Result::NoRouter, "no router");
    }
    // ---- the thread, and the mapping gone with it ----
    {
        FakeRouter r(router([](const std::string &) { return ok("<s:Envelope/>"); }, "203.0.113.7"));
        {
            PortMapper m(15112, local, r.location());
            for (int i = 0; i < 300 && m.result().state == upnp::Result::Pending; ++i)
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            check(m.result().state == upnp::Result::Mapped, "PortMapper maps");
        }
        check(count(r.requests(), "#DeletePortMapping") == 1, "PortMapper removes it at the end");
    }

    // ---- party codes with a public address ----
    {
        const uint32_t pub = upnp::parse_ipv4("203.0.113.7");
        const std::string code = HubLink::encode_code(local, 15112, pub);
        check(code.size() == 22 && code.rfind("DR-", 0) == 0, "long code shape DR-XXXX-XXXX-XXXX-XXXX");
        std::vector<std::string> hosts;
        uint16_t port = 0;
        check(HubLink::decode_hosts(code, hosts, port) && hosts.size() == 2 && hosts[0] == "192.168.1.42" &&
                  hosts[1] == "203.0.113.7" && port == 15112, "local first, then public");
        check(HubLink::encode_code(local, 15112, local).size() == 14, "same address: the short code");
        check(HubLink::decode_hosts(HubLink::encode_code(local, 15112), hosts, port) && hosts.size() == 1, "short code: one address");
    }
    // ---- a guest: the local address does not answer, the public one does ----
    {
        auto host = HubLink::host(0, "t");
        const std::string code = HubLink::encode_code(upnp::parse_ipv4("192.0.2.1"), host->port(), 0x7f000001);
        auto guest = HubLink::join(code, "t");
        for (int i = 0; i < 6000 && guest->state() != HubLink::State::Lobby; ++i) {
            host->poll();
            guest->poll();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        check(guest->state() == HubLink::State::Lobby && host->players() == 2, "joined through the second address");
    }

    if (failures) return 1;
    std::printf("test_upnp: ok\n");
    return 0;
}
