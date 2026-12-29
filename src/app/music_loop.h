// A part of a song that repeats: from A to B, one per file, kept in the
// settings. The song plays from its start, then goes back from B to A.
#pragma once

#include <cstdint>
#include <cstdio>
#include <map>
#include <string>

namespace app {

struct MusicLoop {
    static constexpr uint32_t shortest = 500; // ms
    uint32_t a = 0, b = 0;                    // ms; b 0: only A is placed yet
    bool placed = false;                      // A is
    bool on() const { return placed && b >= a + shortest; }
    bool operator==(const MusicLoop &) const = default;

    // One button, as in VLC: A here, then B here, then neither.
    void press(uint32_t now) {
        if (on()) *this = {};
        else if (!placed) *this = {now, 0, true};
        else if (now + shortest <= a) b = a, a = now; // B before A: the other way round
        else if (now >= a + shortest) b = now;        // too near: a second press by mistake
    }
    // Drag one end, never through the other.
    void move_a(uint32_t to) { if (placed) a = on() && to + shortest > b ? b - shortest : to; }
    void move_b(uint32_t to) { if (on()) b = to < a + shortest ? a + shortest : to; }
};

using MusicLoops = std::map<std::string, MusicLoop>; // by file name

// "a,b,name", for the settings file.
inline std::string write_loop(const std::string &name, const MusicLoop &loop) {
    return std::to_string(loop.a) + "," + std::to_string(loop.b) + "," + name;
}
inline bool read_loop(const std::string &text, MusicLoops &loops) {
    unsigned a = 0, b = 0;
    int at = 0;
    if (std::sscanf(text.c_str(), "%9u,%9u,%n", &a, &b, &at) != 2 || !at || size_t(at) >= text.size()) return false;
    const MusicLoop loop{a, b, true};
    if (!loop.on()) return false;
    loops[text.substr(size_t(at))] = loop;
    return true;
}

inline std::string music_time(double seconds) { // 1:03.4
    const int tenths = int((seconds > 0 ? seconds : 0) * 10 + 0.5);
    char out[24];
    std::snprintf(out, sizeof out, "%d:%02d.%d", tenths / 600, tenths / 10 % 60, tenths % 10);
    return out;
}

} // namespace app
