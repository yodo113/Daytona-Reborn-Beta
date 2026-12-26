// The Internet relay for network games (relais/ : a Cloudflare Worker), for
// players whose router lets nobody in: every game connects OUT to the relay
// over a WebSocket (HTTPS), nothing to open on the router.
//
// The relay is only a pipe; HubLink (app/hub_link.h) still does everything
// else. The bridge makes the relay look like the network to it:
//  - the host's bridge opens, for each guest the relay announces, a local TCP
//    connection to the host's own HubLink port, and carries its bytes;
//  - a guest's bridge listens on 127.0.0.1, and HubLink joins "127.0.0.1:port"
//    once the bridge is in the room.
// The room is named after the party code, so the code the players already
// share is enough: with a relay the host always gives the long code, whose
// second field is its public address or else a random room tag
// (HubLink::is_room_tag), so two houses never share a room. Host <-> relay
// messages are runs of records [type][channel][length u16 LE][bytes];
// guest <-> relay, raw bytes.
// What came from the local connections in a few milliseconds leaves as one
// message: the relay is billed per incoming message, and a game writes one
// burst per frame.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <string_view>
#include <vector>

namespace app {

class RelayBridge {
public:
    enum class State { Connecting, Ready, Failed, Closed };
    enum : uint8_t { Data = 0, Open = 1, Close = 2, Invite = 3, Announce = 4, Posted = 5, PostFailed = 6, Admission = 7 };
    struct Record {
        uint8_t type = Data, channel = 0;
        std::vector<uint8_t> bytes;
    };

    // The room for a party code (DR-..., a join link, or host:port): letters
    // and digits, upper case; empty if unreadable.
    static std::string room_of(const std::string &code);
    // relay: "https://name.account.workers.dev" (http:// for a local test).
    // frames: game frames gathered per message (1..4). Each one more saves
    // messages (what the relay counts) and adds about 17 ms on each way
    // through the relay.
    static std::unique_ptr<RelayBridge> host(const std::string &relay, const std::string &room, uint16_t hub_port,
                                             int frames = 1);
    static std::unique_ptr<RelayBridge> guest(const std::string &relay, const std::string &room, int frames = 1);
    static int batch_ms(int frames); // how long the bridge gathers before sending
    ~RelayBridge();
    RelayBridge(const RelayBridge &) = delete;
    RelayBridge &operator=(const RelayBridge &) = delete;

    State state() const;
    std::string error() const;     // why Failed or Closed: a French sentence, the launcher's msgid
    enum class Announcement { Available, Sending, Published, Failed };
    struct Invitation {
        std::string url;
        bool discord = false;
        Announcement status = Announcement::Available;
    };
    Invitation invitation() const;
    // The actual relay Invite record decoder (pure, no network/URL opener).
    static Invitation decode_invitation(bool secure, const std::string &host, uint16_t port, const Record &r);
    void announce(unsigned course);
    void set_lobby_open(bool open);
    // Stop immediately, clean up asynchronously with the old hub reserved.
    void cancel();
    uint16_t local_port() const;   // a guest's: where HubLink joins
    uint64_t messages_sent() const; // to the relay (what it bills)

    static void put_record(std::vector<uint8_t> &out, uint8_t type, uint8_t channel, const uint8_t *bytes, size_t n);
    static bool parse_records(const uint8_t *data, size_t n, std::vector<Record> &out);
    // "https://host:port/x" -> secure, host, port; false if not http(s)/ws(s)
    // Capability only, not a network/admission check. UI must not claim
    // an invitation is ready until a real relay supplies it.
    static bool internet_available();
    // True only when the configured URL can be used by the compiled backend.
    // Pure capability/address check; neither connects nor creates a room.
    static bool can_use_relay(const std::string &relay);
    // A real invitation carries no direct address. Return an empty decoder
    // input instead of a fictional loopback TCP endpoint.
    static bool requires_relay(std::string_view code, bool force = false) {
        return force || code.starts_with("daytona-reborn://room/");
    }
    static std::string direct_join_code(const std::string &code, bool force = false) {
        return requires_relay(code, force) ? std::string() : code;
    }
    static bool parse_relay(const std::string &relay, bool &secure, std::string &host, uint16_t &port);

    struct Impl;

private:
    RelayBridge() = default;
    std::unique_ptr<Impl> impl_;
};

} // namespace app
