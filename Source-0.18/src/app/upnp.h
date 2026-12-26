// Opening the network game's port on the host's router (UPnP IGD), so that
// players outside the house can join: SSDP finds the router, its description
// gives the WAN connection's control URL, AddPortMapping forwards the TCP
// port to this PC, GetExternalIPAddress gives the public address for the
// party code. Nothing is asked of any outside service. The mapping is
// removed when the party ends (and has a lease, should the game crash).
//
// PortMapper does it all on a thread (the router may take seconds to
// answer); the pure helpers are separate for the unit test.
#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

namespace app {

namespace upnp {

struct Control { // a router's WAN connection service
    std::string host, path, service;
    uint16_t port = 0;
};

struct Result {
    enum State {
        Pending,   // still asking
        Mapped,    // the port is open, public_ip known
        NoRouter,  // no UPnP router answered (UPnP off, or none)
        Refused,   // the router said no (port taken, UPnP read-only...)
        NotPublic, // open, but the router's own address is not public (shared by the provider)
    } state = Pending;
    uint32_t public_ip = 0; // a.b.c.d as (a<<24)|...
};

bool parse_url(const std::string &url, std::string &host, uint16_t &port, std::string &path);
std::string header(const std::string &response, const std::string &name); // an HTTP header's value
std::string xml_value(const std::string &xml, const std::string &tag);   // the first <tag>value</tag>
// The WAN IP (or PPP) connection's control URL in a router description.
bool find_control(const std::string &location, const std::string &description, Control &out);
bool is_public(uint32_t ip);
uint32_t parse_ipv4(const std::string &dotted); // 0: not an address
int http_status(const std::string &response);
std::string http_body(const std::string &response); // chunked or not

// A complete HTTP exchange (Connection: close); empty on failure.
std::string http(const std::string &host, uint16_t port, const std::string &request, int timeout_ms);
std::string soap(const Control &c, const char *action, const std::string &args, int timeout_ms);
// SSDP: the first router's description URL, or empty.
std::string discover(int timeout_ms, uint32_t local_ip = 0); // local_ip: the card to ask from
// The whole job, the router known (the unit test's fake router).
Result map_port(const std::string &location, uint16_t port, uint32_t local_ip, Control &control, int timeout_ms = 2000);
bool unmap_port(const Control &control, uint16_t port, int timeout_ms = 1500);

} // namespace upnp

class PortMapper {
public:
    // location: a router's description URL; empty: found by SSDP.
    PortMapper(uint16_t port, uint32_t local_ip, std::string location = {});
    ~PortMapper(); // waits for the thread, then removes the mapping
    PortMapper(const PortMapper &) = delete;
    PortMapper &operator=(const PortMapper &) = delete;
    upnp::Result result() const;
    uint16_t port() const { return port_; }

private:
    uint16_t port_;
    mutable std::mutex mutex_;
    upnp::Result result_;
    upnp::Control control_;
    std::thread thread_;
};

} // namespace app
