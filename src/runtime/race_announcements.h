#pragma once
#include <atomic>

namespace snd {
// Daytona Revision A, second MultiPCM only. The checkpoint variations
// are in fixed memory. The countdown and last lap use bank 1.
// Keep the rest of the channel (radio, other effects) and all UART events.
inline constexpr bool race_call(unsigned chip, unsigned bank, unsigned sample) {
    return chip == 1 && ((sample >= 22 && sample <= 24) ||
                         (bank == 1 && sample >= 55 && sample <= 59));
}

// A cabinet runs in its own process. The SDL callback reads this once
// per render block. Default on also preserves the headless tools.
inline std::atomic<bool> race_calls_enabled{true};
inline bool play_race_calls() noexcept {
    return race_calls_enabled.load(std::memory_order_relaxed);
}
inline void enable_race_calls(bool enable) noexcept {
    if (play_race_calls() != enable) race_calls_enabled.store(enable, std::memory_order_relaxed);
}
} // namespace snd
