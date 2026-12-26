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

#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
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

    // last_round: the number of the last race of this party this PC took
    // part in (0: none). The host's race is the next one; a guest takes the
    // number the host gives with the start, and only a newer one.
    NetCabinet(StateChannel &channel, int seat, int count, std::function<double()> clock_ms, uint32_t last_round = 0);
    uint32_t round() const { return round_; }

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
    // asked at every exchange: this program still shows the race (not its
    // results). Unset: told by pace() only.
    std::function<bool()> race_shown;
    // where to put another cabinet's car brought forward from `said` to
    // `shown` {x, y, z} with these headings: moves shown's x and z out of a
    // wall its driver is not in (runtime/wall_guard.h). Unset: left there.
    std::function<void(const float (&said)[3], uint16_t said_yaw, float (&shown)[3], uint16_t shown_yaw)> keep_off_walls;
    // a guest's own ranks: given back to its program, so that it never slows
    // its cars down to wait (they are already where the host has them)
    std::array<int, 64> own_rank;

    // A guest's car hit a computer car: the host's car takes the same knock
    // (once), and the copies follow it. Numbered, sent again until answered,
    // so a lost or repeated message changes nothing.
    struct Hit {
        uint32_t seq = 0;
        uint8_t car = 0;           // the computer car's number (+4)
        int64_t tick = 0;          // the race tick of the knock
        float x = 0, z = 0, speed = 0; // the computer car just after it
        uint16_t heading = 0, yaw = 0;
        float px = 0, pz = 0;      // the guest's car then
        bool roll = false;         // no knock: it began to roll over there
    };
    uint32_t send_hit(Hit hit); // guest; gives its number
    int pending_hits() const { return int(pending_hits_.size()); }
    struct HitAnswer { uint32_t seq; int64_t applied_at; }; // -1: refused
    std::deque<HitAnswer> hit_answers; // guest, oldest first
    struct HitIn { int seat; Hit hit; };
    std::deque<HitIn> hits_in; // host: to check and apply, then answer
    void answer_hit(int seat, uint32_t seq, int64_t applied_at);
    // Measurements only (M2_NET_TEST): what became of each knock, read and
    // emptied by the test's record. Changes nothing in the race.
    struct KnockNote { const char *what; int64_t tick; int seat; uint32_t seq; int car; float dist; int64_t at; };
    std::deque<KnockNote> knock_notes;
    void note_knock(const char *what, int seat, uint32_t seq, int car = -1, float dist = -1, int64_t at = -1) {
        if (knock_notes.size() < 4096) knock_notes.push_back({what, tick_, seat, seq, car, dist, at});
    }

    // Measurements only (M2_NET_TEST): for each other cabinet, at the last
    // race tick built, what came over the network and what was given to the
    // board after prediction and correction. Changes nothing in the race.
    struct Seen {
        int64_t tick = -1, from_tick = -1; // this race tick; the tick the received state is true for
        double age = 0;                     // ticks
        int samples = 0;
        bool gone = false;
        float rx = 0, ry = 0, rz = 0, rspeed = 0; // received: position, +0x34
        uint16_t r28 = 0, r2a = 0, r2c = 0;       // received angles (65536 a turn)
        float rvx = 0, rvz = 0;                   // received speed per tick, from the last two states
        float px = 0, pz = 0;                     // predicted, before the correction
        float ex = 0, ez = 0;                     // correction left
        float nx = 0, nz = 0;                     // given to the board
    };
    const Seen &seen(int seat) const { return seen_[size_t(std::clamp(seat, 0, kMaxSeats))]; }
private:
    std::array<Seen, kMaxSeats + 1> seen_{};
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
        // its program has left the race (results): its car stays where it
        // last raced, the results' pose is never shown on this track
        bool raced = false, out = false;
        std::array<uint8_t, kBlock> kept{};
        int64_t received = -1, applied = -1; // the newest tick heard, and taken, in this race
        std::map<uint32_t, int64_t> hits; // host: its knocks seen (applied at; kQueued until checked)
    };
    StateChannel &channel_;
    int seat_, count_;
    std::function<double()> clock_;
    std::array<Cabinet, kMaxSeats + 1> cab_;
    std::array<uint8_t, kBlock> own_{};
    bool own_valid_ = false, lost_ = false, finished_ = false;
    bool racing_ = true; // this program shows the race (not yet its results)
    uint32_t round_ = 0; // this race's number in the party
    uint32_t hit_seq_ = 0;
    struct Pending { Hit hit; double sent; };
    std::deque<Pending> pending_hits_;
    void send_hit_message(const Hit &h);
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
