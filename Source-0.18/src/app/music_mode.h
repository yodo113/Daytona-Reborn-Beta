#pragma once
#include <string_view>

namespace app {

enum class MusicMode { All, One, Shuffle };

constexpr MusicMode next_mode(MusicMode mode) {
    return mode == MusicMode::All ? MusicMode::One :
           mode == MusicMode::One ? MusicMode::Shuffle : MusicMode::All;
}
constexpr const char *mode_id(MusicMode mode) {
    return mode == MusicMode::One ? "one" : mode == MusicMode::Shuffle ? "shuffle" : "all";
}
constexpr MusicMode music_mode(std::string_view id) {
    return id == "one" ? MusicMode::One : id == "shuffle" ? MusicMode::Shuffle : MusicMode::All;
}
} // namespace app
