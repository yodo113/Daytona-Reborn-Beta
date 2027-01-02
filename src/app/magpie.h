#pragma once
#include <cstdint>

struct SDL_GPUDevice;
struct SDL_Window;

namespace app::magpie {
// The game's saved preference and the external process's state are independent.
enum class Status { Original, Missing, Unsupported, Busy, Starting, Output, Failed };
// Rate-limit the producer only. Magpie remains free to present as soon
// as a frame is ready. The arcade simulation runs on its own clock.
class FeedPacer {
public:
    static constexpr std::uint64_t interval = 1'000'000'000ull / 82;
    static bool enabled(bool opted_in, int mode, Status state, bool solo_race) {
        return opted_in && solo_race && mode == 1 && state == Status::Output;
    }
    template<class Clock, class Sleep>
    void tick(bool active, Clock now, Sleep sleep) {
        if (!active) { next_ = 0; return; }
        auto t = now();
        if (next_ > t && next_ - t <= interval) {
            sleep(next_ - t);
            t = now();
        }
        // Rebase after a stall rather than sending catch-up bursts. Allow
        // normal timer jitter without losing a fraction of a frame per pass.
        if (!next_ || t > next_ + interval / 3 || next_ > t + interval) next_ = t;
        next_ += interval;
    }
private:
    std::uint64_t next_ = 0;
};
Status status();
void update(int mode, bool preserve_color, SDL_GPUDevice *gpu, SDL_Window *window, bool hardware);
void close();
}
