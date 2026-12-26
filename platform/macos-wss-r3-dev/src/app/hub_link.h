// Link play in a star (rt::LinkTransport for the communication board): the
// host listens on ONE port and every guest connects to it, so only the host
// needs a port open (Internet later). The arcade protocol (m2comm) is left
// as it is: the cabinets still form a ring, and the host relays it. Cabinet 1
// is the host, guests are 2..8 in the order they arrived; what cabinet i
// sends goes to cabinet i+1, the last one's back to the host.
//
// Over each TCP connection, small messages: type (1 byte), payload length
// (2 bytes, little endian), payload. A guest says HELLO with the protocol and
// game versions; the host answers WELCOME or REJECT (a clear reason). Players
// gather in a lobby until the host starts: START gives each guest its cabinet
// number, the number of cabinets and the race length. Only then do the
// game's bytes flow (DATA). A guest leaving after the start breaks the ring:
// every cabinet sees the link lost, as with a pulled cable.
//
// Party code: the host's IPv4 address and port in 10 base-32 characters
// without ambiguous letters, "DR-XXXXX-XXXXX", or 16 with the router's public
// address too (local first, then public). Joining also takes
// "daytona-reborn://join/<code>" (for Discord later) or "host:port".
#pragma once

#include "runtime/comm_board.h"
#include "runtime/net_cabinet.h"

#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace app {

class HubLink : public rt::LinkTransport, public rt::StateChannel {
public:
    static constexpr uint16_t kProtocol = 3;
    static constexpr int kMaxCabinets = 8;
    enum class State { Connecting, Lobby, Started, Rejected, Lost, Failed };

    // The host: listens on `port` (0: any free one, see port()).
    static std::unique_ptr<HubLink> host(uint16_t port, const std::string &game_version, uint8_t game_length = 0);
    // Independent WSS bridge only: explicit, ephemeral numeric loopback endpoints.
    static std::unique_ptr<HubLink> host_loopback(const std::string &game_version, uint8_t game_length = 0);
    static std::unique_ptr<HubLink> join_loopback(uint16_t port, const std::string &game_version);
    // A guest: `code` as decode_code() reads it.
    static std::unique_ptr<HubLink> join(const std::string &code, const std::string &game_version);
    ~HubLink() override;
    HubLink(const HubLink &) = delete;
    HubLink &operator=(const HubLink &) = delete;

    // rt::LinkTransport
    void poll() override;
    bool rx_open() const override { return state_ == State::Started; }
    bool tx_open() const override { return state_ == State::Started; }
    int read(uint8_t *buf, int max) override;
    bool write(const uint8_t *buf, int n) override;

    // rt::StateChannel (protocol 2): each cabinet's state to the others, through
    // the host. The ring above stays as the arcade's own exchange.
    void poll_states() override { poll(); }
    bool states_open() const override { return state_ == State::Started; }
    void send_state(int to, const uint8_t *data, int n) override;
    bool receive_state(int &from, std::vector<uint8_t> &data) override;
    // A cabinet that leaves a race does not stop the others (the old ring
    // exchange cannot go on without it). When the host leaves, each guest
    // finishes its race alone, then end_alone(): Lost, with error().
    bool cabinet_left(int seat) const override { return gone_ >> seat & 1; }
    bool host_left() const { return host_left_; }
    void end_alone();

    // What everyone will race: the host's choice, shown in the lobby.
    // ring: the arcade's own exchange (old mode), else the states.
    struct Setup {
        uint8_t length = 0, course = 0; // rt::PcSolo::game_length, rt::RaceCourse
        bool ring = false;
        bool operator==(const Setup &) const = default;
    };
    const Setup &setup() const { return setup_; }
    void set_setup(const Setup &s); // the host, in the lobby
    // After a race: the host brings everyone back to the lobby.
    bool regroup();

    // The host locks the lobby and starts everyone (needs a guest).
    bool start();
    void set_ready(bool ready);
    bool ready() const { return ready_; }
    int ready_count() const { return ready_count_; }
    bool can_start() const { return host_ && state_ == State::Lobby && players_ >= 2 && ready_count_ == players_; }
    bool is_host() const { return host_; }
    State state() const { return state_; }
    int seat() const { return seat_; }       // this cabinet's number, 1..8 (0: not known yet)
    int players() const { return players_; } // cabinets in the lobby or the race
    uint8_t game_length() const { return setup_.length; }
    uint16_t port() const { return port_; } // the host's listening port
    // Why Failed, Rejected or Lost: a French sentence, the launcher's msgid.
    const std::string &error() const { return error_; }
    const std::string &host_version() const { return host_version_; } // refused for another version: the host's
    const std::string &version() const { return version_; }

    // Party codes.
    // ipv4: a.b.c.d as (a<<24)|... With a public address (the router's,
    // app/upnp.h), 16 symbols "DR-XXXX-XXXX-XXXX-XXXX": a guest tries the
    // local address first, then the public one.
    static std::string encode_code(uint32_t ipv4, uint16_t port, uint32_t public_ipv4 = 0);
    static bool decode_hosts(const std::string &text, std::vector<std::string> &hosts, uint16_t &port);
    // A DR- code's fields (pub 0 for a short code); false for anything else.
    static bool decode_parts(const std::string &text, uint32_t &local, uint32_t &pub, uint16_t &port);
    // In a long code without a public address, the second field names the
    // relay room: 240.0.0.0/4 (never an address on the Internet), 28 random
    // bits. Guests do not try it as an address.
    static bool is_room_tag(uint32_t v) { return (v >> 28) == 0xF; }
    static bool decode_code(const std::string &text, std::string &host, uint16_t &port); // the first address
    static uint32_t local_ipv4(); // this PC's address on the local network (0: none found)
    std::string code(uint32_t public_ipv4 = 0) const; // the host's, with local_ipv4()

private:
    struct Peer;
    HubLink() = default;
    bool host_ = false, loopback_ = false;
    static std::unique_ptr<HubLink> host_impl(uint16_t port,const std::string &version,uint8_t length,bool loopback);
    State state_ = State::Connecting;
    int seat_ = 0, players_ = 1;
    Setup setup_;
    bool ready_ = false;
    int ready_count_ = 0;
    uint16_t port_ = 0;
    std::string version_, error_, host_version_;
    long long listen_ = -1;
    std::vector<std::unique_ptr<Peer>> peers_; // host: the guests, in ring order; guest: the host
    std::vector<uint8_t> inbox_;               // game bytes for this cabinet
    struct StateMessage { int from; std::vector<uint8_t> data; };
    std::deque<StateMessage> states_;
    bool lost_reported_ = false, host_left_ = false;
    uint32_t gone_ = 0; // bit s: seat s left this race
    uint64_t connect_deadline_ = 0;
    std::vector<std::string> candidates_; // a guest's addresses for the host, in order
    size_t next_candidate_ = 0;
    bool connect_next();

    void accept_guests();
    void receive(Peer &p);
    void handle(Peer &p, uint8_t type, const uint8_t *data, int n);
    void send(Peer &p, uint8_t type, const uint8_t *data, int n);
    void flush(Peer &p);
    void drop(size_t index, const std::string &why);
    void lose(const std::string &why);
    void broadcast_lobby();
    Peer *peer_for_seat(int seat);
};

} // namespace app
