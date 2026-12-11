// Network play that never waits (protocol 2; docs/RESEAU-PROTOCOLE.md).
//
// The arcade's communication board passes every cabinet's block round a ring
// and the guest program waits each frame for fresh data: over a network the
// game then runs at the speed of the round trip. Here each cabinet only says
// where ITS car is, with the race tick it is true for, and this class plays
// the cable: at every vertical blank it gives the board the other cabinets'
// blocks, brought forward to the present tick. The guest program is not
// changed; it sees a perfect local cable.
//
// Clock: guests measure the host's clock (ping). Every cabinet that reaches
// the race holds there until all have; the host then names the instant tick 0
// runs, and each cabinet keeps to that clock (pace()). So a tick number means
// the same instant everywhere, and a block's age is a difference of ticks.
//
// Computer cars: the host's are the only ones. The guests' program still
// draws and moves its own copies, and each is pulled onto the host's
// (opponents_*, NetOpponents below).
#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <vector>

namespace rt {

// Messages to the other cabinets: whole, in order, never blocking.
class StateChannel {
public:
    virtual ~StateChannel() = default;
    virtual void poll_states() = 0;
    virtual bool states_open() const = 0;
    virtual void send_state(int to, const uint8_t *data, int n) = 0; // to: a seat, 0 everyone
    virtual bool receive_state(int &from, std::vector<uint8_t> &data) = 0;
    virtual bool cabinet_left(int seat) const { (void)seat; return false; }
};

class NetCabinet {
public:
    static constexpr int kBlock = 0x1c0, kMaxSeats = 8;
    static constexpr int kSendEvery = 2; // ticks between two states of a race (sooner when the header changes)
    static constexpr double kTickMs = 1000.0 * 656.0 * 424.0 / 16000000.0;
    static constexpr double kSilence = 10000; // ms without a word: that cabinet is gone
    static constexpr int kVanish = 60; // ticks after which a cabinet that left is no longer on the track

    NetCabinet(StateChannel &channel, int seat, int count, std::function<double()> clock_ms);

    // ---- the board's side (CommBoard) ----
    int seat() const { return seat_; }
    int count() const { return count_; }
    bool linked() const; // every cabinet's board has spoken
    // Only before the race: once it runs, a cabinet that leaves is dropped
    // from it and the others race on.
    bool lost() const { return lost_; }
    bool gone(int seat) const { return seat >= 1 && seat <= count_ && cab_[size_t(seat)].gone; }
    int present() const; // cabinets still in the party, this one included
    // One vertical blank: takes this cabinet's block, gives the others' (the
    // slot order of the ring: the next seat first, this one's own last).
    void exchange(const uint8_t *own, uint8_t *received, int slots);

    // ---- the host program's side ----
    // How many ticks to run now, `due` being what the display's pacing asks:
    // 0 while the others are awaited at the start line, one more or less to
    // stay on the host's clock. in_race: the guest program shows the race.
    int pace(int due, bool in_race);
    enum class Phase { Menus, Waiting, Race };
    Phase phase() const { return phase_; }
    // This cabinet's race is over: the others are told.
    void finish() { if (!finished_) finished_ = true, say(); }
    int finished() const; // cabinets present whose race is over, this one included
    int64_t tick() const { return tick_; } // of the race; 0 until it starts
    int ready() const;                     // cabinets at the start line, this one included
    double round_trip() const { return rtt_; } // ms to the host (0: the host)
    double worst_age() const { return worst_age_; } // ticks, the oldest state of the last exchange

    // Computer cars: what the host adds to its states, what a guest last got.
    struct Opponents { int64_t tick = -1; std::vector<uint8_t> bytes; };
    std::function<void(std::vector<uint8_t> &)> opponents_out; // host
    std::deque<Opponents> opponents_in;                        // guest, oldest first
    // a guest's own ranks: given back to its program, so that it never slows
    // its cars down to wait (they are already where the host has them)
    std::array<int, 64> own_rank;

private:
    struct Sample { int64_t tick = 0; std::array<uint8_t, kBlock> block{}; };
    struct Cabinet {
        bool spoke = false, ready = false, finished = false, gone = false;
        int64_t gone_at = 0; // the tick
        double heard = 0;
        std::deque<std::array<uint8_t, 64>> headers; // still to show, one change a tick
        std::array<uint8_t, 64> header{};
        int64_t header_tick = 0;
        std::deque<int64_t> header_ticks;
        Sample last[3]; // newest first
        int samples = 0;
        float ex = 0, ey = 0, ez = 0; // what is left of the last correction
        std::array<uint16_t, 64> events{}; // computer cars' flags since the last tick
        bool fresh = false;
        float px = 0, py = 0, pz = 0; // the last position given, and where it was heading
        float vx = 0, vy = 0, vz = 0;
        bool placed = false;
    };
    StateChannel &channel_;
    int seat_, count_;
    std::function<double()> clock_;
    std::array<Cabinet, kMaxSeats + 1> cab_;
    std::array<uint8_t, kBlock> own_{};
    bool own_valid_ = false, lost_ = false, finished_ = false;
    Phase phase_ = Phase::Menus;
    int64_t tick_ = 0;
    int since_sent_ = 0;
    double start_ = 0; // tick 0, on the host's clock
    bool start_known_ = false;
    double offset_ = 0, offset_goal_ = 0, rtt_ = 0, next_ping_ = 0, last_sent_ = 0;
    bool clock_known_ = false;
    struct Round { double rtt, offset; };
    std::deque<Round> pings_;
    double worst_age_ = 0;

    double host_now() const { return clock_() + (seat_ == 1 ? 0 : offset_); }
    void listen();
    void say();
    void build(Cabinet &c, uint8_t *block);
    static bool same_events(const uint8_t *a, const uint8_t *b);
};

} // namespace rt
