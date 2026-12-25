#pragma once
#include "app/music_spectrum.h"
#include "app/music_mode.h"
#include "app/music_files.h"
#include <SDL3/SDL_filesystem.h>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

namespace app {

// Only this PC's mixer knows about the folder. No music events enter the emulated board.
class FolderPlayer {
public:
    // The menu and decoder must resolve an empty preference the same way.
    static std::string folder_path(const std::string &directory) {
        if (!directory.empty()) return directory;
        const char *base = SDL_GetBasePath();
        return std::string(base ? base : "") + "musiques-locales";
    }
    struct Status {
        std::string title;
        int index = 0, count = 0;
        double elapsed = 0, duration = 0;
        bool paused = false, scanned = false;
        MusicLevels levels{};
        MusicMode mode = MusicMode::All;
        std::string cassette_label{};
        size_t artist_bytes = 0;
        uint64_t playback_id = 0; // Distinguish replays, even in a single-file folder.
    };
    ~FolderPlayer() { close(); }
    void configure(bool enabled, const std::string &directory, const MusicFiles &files={});
    void sync(bool race, bool suspended, float gain, MusicMode mode=MusicMode::All);
    void close();
    void skip(int delta) { if (race_) skip_ += delta; }
    void set_paused(bool paused) { if (race_) paused_ = paused; }
    void pause() { set_paused(!paused_); }
    void mute(bool muted) { if (race_) muted_ = muted; }
    bool muted() const { return muted_; }
    bool active() const { return race_ && ready_; } // paused music still owns the music channel
    Status status() const {
        std::lock_guard guard(lock_);
        return state_;
    }
private:
    void run();
    bool muted_ = false; // Main thread only. Never overwrite the saved mixer level.
    std::string directory_;
    MusicFiles files_;
    std::thread worker_;
    std::atomic<bool> stop_{false}, race_{false}, suspended_{false}, paused_{false}, ready_{false};
    std::atomic<int> skip_{0};
    std::atomic<MusicMode> mode_{MusicMode::All};
    std::atomic<float> gain_{0.f};
    mutable std::mutex lock_;
    uint64_t playback_id_ = 0; // Written only by the decoder worker.
    Status state_;
};
} // namespace app
