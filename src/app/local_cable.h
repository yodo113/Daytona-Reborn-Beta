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
    LONG ready, head, tail;
    unsigned char bytes[capacity];
  };
  HANDLE mapping_ = nullptr;
  Channel *channels_ = nullptr;
  int mine_;
  static uint32_t load(LONG &value) {
    return static_cast<uint32_t>(InterlockedCompareExchange(&value, 0, 0));
  }
  static void store(LONG &dest, uint32_t value) {
    InterlockedExchange(&dest, static_cast<LONG>(value));
  }

public:
  LocalCable(const char *name, int seat) : mine_(seat - 1) {
    if (!name || !*name || mine_ < 0 || mine_ > 1)
      throw std::runtime_error("Invalid local session");
    mapping_ = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, name);
    if (mapping_)
      channels_ = static_cast<Channel *>(MapViewOfFile(
          mapping_, FILE_MAP_ALL_ACCESS, 0, 0, 2 * sizeof(Channel)));
    if (!channels_) {
      if (mapping_)
        CloseHandle(mapping_);
      throw std::runtime_error("Cannot open the two-player session");
    }
    store(channels_[mine_].ready, 1);
    // Both boards must boot together even when one display takes longer to
    // initialise.
    const auto deadline = GetTickCount64() + 120000;
    while (load(channels_[1 - mine_].ready) == 0 && GetTickCount64() < deadline)
      Sleep(5);
    if (!rx_open()) {
      store(channels_[mine_].ready, 2);
      UnmapViewOfFile(channels_);
      CloseHandle(mapping_);
      throw std::runtime_error("Second player did not start");
    }
  }
  ~LocalCable() override {
    store(channels_[mine_].ready, 2);
    UnmapViewOfFile(channels_);
    CloseHandle(mapping_);
  }
  void poll() override {}
  bool rx_open() const override {
    return load(channels_[1 - mine_].ready) == 1;
  }
  bool tx_open() const override { return rx_open(); }
  int read(uint8_t *dest, int limit) override {
    Channel &c = channels_[1 - mine_];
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
