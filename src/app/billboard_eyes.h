// The three pictures the game turns on the billboard before Sonic, read from
// the player's own game like its cars, and kept in the same folder.
#pragma once

#include "app/car_model.h"

namespace app {

struct BeginnerEyes {
    static constexpr int side = 128;
    std::array<std::vector<uint32_t>, 3> pictures; // RGBA, upright
    explicit operator bool() const { return !pictures[2].empty(); }
};

// `mem`: at the same moment as the cars, with the same materials' rules.
inline BeginnerEyes read_beginner_eyes(const rt::VideoMem &mem) {
    using namespace car_detail;
    if (!mem.palram || !mem.colorxlat || !mem.lumaram || !mem.tex0) return {};
    BeginnerEyes out;
    constexpr uint16_t places[] = {0x0a18, 0x0a1c, 0x0b18};
    for (size_t i = 0; i < 3; ++i) {
        const Colours colours(mem, {0x4412, 0, places[i], 0x0b00});
        const uint32_t left = 32 * (places[i] & 0x3f), top = 32 * (places[i] >> 6 & 0x1f);
        auto &to = out.pictures[i];
        to.resize(size_t(out.side) * out.side);
        uint32_t least = 15, most = 0;
        for (uint32_t y = 0; y < out.side; ++y)
            for (uint32_t x = 0; x < out.side; ++x) { // it lies on its side in the sheet
                const uint32_t t = texel(mem.tex0, left + y, top + x);
                const auto c = colours.texel(t, 255);
                least = std::min(least, t), most = std::max(most, t);
                to[size_t(y) * out.side + x] = c[0] | c[1] << 8 | c[2] << 16 | 0xff000000u;
            }
        if (least == most) return {}; // nothing there yet
    }
    return out;
}

inline constexpr char eyes_file_mark[8] = {'D', 'R', 'E', 'Y', 'E', '0', '0', '1'};

inline bool save_beginner_eyes(const std::string &path, const BeginnerEyes &eyes) {
    std::ofstream f(path, std::ios::binary);
    f.write(eyes_file_mark, sizeof eyes_file_mark);
    for (const auto &p : eyes.pictures) f.write(reinterpret_cast<const char *>(p.data()), std::streamsize(p.size() * 4));
    return bool(f.flush());
}

inline BeginnerEyes load_beginner_eyes(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    char mark[sizeof eyes_file_mark];
    if (!f.read(mark, sizeof mark) || std::memcmp(mark, eyes_file_mark, sizeof mark)) return {};
    BeginnerEyes eyes;
    for (auto &p : eyes.pictures) {
        p.resize(size_t(eyes.side) * eyes.side);
        if (!f.read(reinterpret_cast<char *>(p.data()), std::streamsize(p.size() * 4))) return {};
    }
    return eyes;
}

} // namespace app
