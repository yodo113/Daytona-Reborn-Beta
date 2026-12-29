#pragma once
#include "app/music_loop.h"
#include "app/music_spectrum.h"
#include "app/music_mode.h"
#include <SDL3/SDL_filesystem.h>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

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
    void configure(bool enabled, const std::string &directory);
    void sync(bool race, bool suspended, float gain, MusicMode mode=MusicMode::All);
    void close();
    void loops(const MusicLoops &loops) { // the parts that repeat, by file name
        std::lock_guard guard(lock_);
        if (loops == loops_) return;
        loops_ = loops;
        ++loops_version_;
    }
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
    std::thread worker_;
    std::atomic<bool> stop_{false}, race_{false}, suspended_{false}, paused_{false}, ready_{false};
    std::atomic<int> skip_{0};
    std::atomic<MusicMode> mode_{MusicMode::All};
    std::atomic<float> gain_{0.f};
    mutable std::mutex lock_;
    MusicLoops loops_;
    std::atomic<unsigned> loops_version_{1};
    uint64_t playback_id_ = 0; // Written only by the decoder worker.
    Status state_;
};

// For the settings: one song drawn and played outside a race, to place A and
// B by ear. A worker of its own reads the file; the menu only copies View.
class MusicPreview {
public:
    struct View {
        std::shared_ptr<const std::vector<std::string>> names; // the files, in the list's order
        int selected = 0;
        bool scanned = false, drawn = false, playing = false;
        double position = 0, duration = 0;               // seconds; the duration grows until `drawn`
        std::shared_ptr<const std::vector<float>> peaks; // the loudest of each 1/20 s, 0 to 1
    };
    static constexpr int peaks_per_second = 20;
    ~MusicPreview() { close(); }
    void open(const std::string &directory);
    void close();
    bool opened() const { return worker_.joinable(); }
    void select(int song) { select_ = song; }
    void play(bool on) { play_ = on; }
    void seek(double seconds) { seek_ = seconds; }
    void set(const MusicLoop &loop, float gain) {
        gain_ = gain;
        std::lock_guard guard(lock_);
        loop_ = loop;
    }
    View view() const {
        std::lock_guard guard(lock_);
        return view_;
    }
private:
    void run();
    std::string directory_;
    std::thread worker_;
    std::atomic<bool> stop_{false}, play_{false};
    std::atomic<int> select_{0};
    std::atomic<double> seek_{-1};
    std::atomic<float> gain_{0.f};
    mutable std::mutex lock_;
    MusicLoop loop_;
    View view_;
};
} // namespace app
