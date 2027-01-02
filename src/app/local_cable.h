#pragma once
#include "runtime/comm_board.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <windows.h>

// Two one-writer/one-reader queues carry the unmodified arcade board messages.
// The launcher creates a fresh, session-local mapping before either game
// starts.
class LocalCable final : public rt::LinkTransport {
  static constexpr uint32_t capacity = 1u << 18;
  struct Channel {
    LONG ready, head, tail, frame;
    unsigned char bytes[capacity];
  };
  HANDLE mapping_ = nullptr;
  Channel *channels_ = nullptr;
  int mine_, seats_, previous_, next_;
  LONG *identify_=nullptr;
  static uint32_t load(LONG &value) {
    return static_cast<uint32_t>(InterlockedCompareExchange(&value, 0, 0));
  }
  static void store(LONG &dest, uint32_t value) {
    InterlockedExchange(&dest, static_cast<LONG>(value));
  }

public:
  LocalCable(const char *name, int seat, int seats, bool assigned=false)
      : mine_(seat - 1), seats_(seats), previous_(0), next_(0) {
    if (!name || !*name || mine_ < 0 || mine_ >= seats || (seats != 2 && seats != 3))
      throw std::runtime_error("Invalid local session");
    previous_ = (mine_ + seats - 1) % seats;
    next_ = (mine_ + 1) % seats;
    mapping_ = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, name);
    if (mapping_)
      channels_ = static_cast<Channel *>(MapViewOfFile(
          mapping_, FILE_MAP_ALL_ACCESS, 0, 0, seats * sizeof(Channel)+(assigned?sizeof(LONG):0)));
    if (!channels_) {
      if (mapping_)
        CloseHandle(mapping_);
      throw std::runtime_error("Cannot open the local session");
    }
    if(assigned) identify_=reinterpret_cast<LONG*>(channels_+seats_);
    // A second writer would corrupt this cabinet's single-writer queue.
    // Neither a live nor a closed seat can be reclaimed in this session.
    if (InterlockedCompareExchange(&channels_[mine_].ready, 1, 0) != 0) {
      UnmapViewOfFile(channels_);
      CloseHandle(mapping_);
      throw std::runtime_error("Local cabinet already claimed");
    }
    // Both boards must boot together even when one display takes longer to
    // initialise.
    const auto deadline = GetTickCount64() + 120000;
    const auto pending = [](Channel &ch) { return load(ch.ready) == 0; };
    const auto closed = [](Channel &ch) { return load(ch.ready) == 2; };
    while (std::any_of(channels_, channels_ + seats_, pending) &&
           !std::any_of(channels_, channels_ + seats_, closed) && GetTickCount64() < deadline)
      Sleep(5);
    if (!rx_open() || !tx_open()) {
      store(channels_[mine_].ready, 2);
      UnmapViewOfFile(channels_);
      CloseHandle(mapping_);
      throw std::runtime_error("Local player did not start");
    }
  }
  LocalCable(const LocalCable&) = delete;
  LocalCable& operator=(const LocalCable&) = delete;
  ~LocalCable() override {
    store(channels_[mine_].ready, 2);
    UnmapViewOfFile(channels_);
    CloseHandle(mapping_);
  }
  // Limit boot skew when the three renderers finish warming up at different times.
  void pace_three(unsigned frame, bool board_paces) {
    store(channels_[mine_].frame, frame);
    // Keep advertising progress to peers still booting. Once the board waits
    // for VSYNC, a second barrier here can block the very sender it needs.
    if (board_paces) return;
    const auto deadline = GetTickCount64() + 30000;
    for (int seat = 0; seat < seats_; ++seat) {
      while (load(channels_[seat].frame) + 12 < frame) {
        if (load(channels_[seat].ready) != 1 || GetTickCount64() >= deadline)
          throw std::runtime_error("Local player stopped advancing");
        Sleep(1);
      }
    }
  }
  // One session-wide timestamp, independent of the arcade link queues.
  void identify() {if(identify_) store(*identify_,GetTickCount()|1u);}
  bool identifying() const {
    if(!identify_) return false;
    auto t=load(*identify_);
    return t && uint32_t((GetTickCount()|1u)-t)<4500u;
  }
  void poll() override {}
  bool local_multiplayer() const override { return true; }
  bool rx_open() const override {
    return load(channels_[previous_].ready) == 1;
  }
  bool tx_open() const override { return load(channels_[next_].ready) == 1; }
  int read(uint8_t *dest, int limit) override {
    Channel &c = channels_[previous_];
    const uint32_t tail = load(c.tail), pending = load(c.head) - tail;
    if (pending > capacity || load(c.ready) == 2)
      return -1;
    const auto count = std::min<uint32_t>(limit, pending);
    const auto offset = tail % capacity,
               first = std::min(count, capacity - offset);
    std::memcpy(dest, c.bytes + offset, first);
    std::memcpy(dest + first, c.bytes, count - first);
    store(c.tail, tail + count);
    return static_cast<int>(count);
  }
  bool write(const uint8_t *src, int length) override {
    if (length < 0 || !tx_open())
      return false;
    Channel &c = channels_[mine_];
    const uint32_t head = load(c.head), used = head - load(c.tail),
                   count = static_cast<uint32_t>(length);
    if (used > capacity || count > capacity - used)
      return false;
    const auto offset = head % capacity,
               first = std::min(count, capacity - offset);
    std::memcpy(c.bytes + offset, src, first);
    std::memcpy(c.bytes, src + first, count - first);
    store(c.head, head + count);
    return true;
  }
};
