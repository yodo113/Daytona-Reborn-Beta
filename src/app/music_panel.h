#pragma once
#include "app/controls.h"
#include "app/music_loop.h"
#include "app/music_mode.h"
#include <algorithm>
#include <array>
#include <string>

namespace app {

// Kept separate from the arcade's HUD anchors, controls and link packets.
struct MusicPanel {
    // Keep saved key indices stable. Separate hardware Play and Pause are
    // absolute commands, unlike a combined play/pause button.
    enum Command { Previous, Pause, Next, Quieter, Louder, CycleMode, Mute, Count, PlayOnly, PauseOnly };
    enum class Skin { Compact, Radio, Amber, Modern, Cassette, Gold, Silver, RandomTape };
    static constexpr std::array<const char *,8> skin_ids{
        "compact","radio","amber","modern","cassette","cassette-gold","cassette-silver","cassette-random"};
    static bool is_tape(Skin type) {
        return type==Skin::Cassette || type==Skin::Gold || type==Skin::Silver || type==Skin::RandomTape;
    }
    Skin skin = Skin::Compact;
    MusicMode mode = MusicMode::All;
    MusicLoops loops; // the part of a song that repeats, from A to B
    void select_skin(const std::string &id) {
        skin = Skin::Compact;
        for (size_t i=0; i<skin_ids.size(); ++i)
            if (id==skin_ids[i]) skin = Skin(i);
    }
    bool enabled = false, visible = true, hide_cassette = false;
    std::string directory; // empty inherits the legacy music folder
    const std::string &folder(const std::string &fallback) const {
        return directory.empty() ? fallback : directory;
    }
    int x = 22, y = 933, size = 100; // thousandths of the free space, scale in percent
    std::array<SDL_Scancode, Count> keys{SDL_SCANCODE_F5, SDL_SCANCODE_F6,
                                        SDL_SCANCODE_F7, SDL_SCANCODE_F9, SDL_SCANCODE_F10,
                                        SDL_SCANCODE_R, SDL_SCANCODE_M};
    // Config loads before SDL has a keyboard map. Resolve the M printed on
    // the user's keyboard after video startup, unless a position was saved.
    bool mute_key_loaded = false;
    void default_mute_key() {
        const auto physical = SDL_GetScancodeFromKey(SDLK_M, nullptr);
        keys[Mute] = physical == SDL_SCANCODE_UNKNOWN ? SDL_SCANCODE_M : physical;
        for (int i=0; i<Mute; ++i)
            if (keys[i]==keys[Mute]) keys[Mute]=SDL_SCANCODE_UNKNOWN;
    }
    bool conflict(int slot, SDL_Scancode key, const Controls &driving) const {
        if (key <= SDL_SCANCODE_UNKNOWN || key >= SDL_SCANCODE_COUNT || key == SDL_SCANCODE_ESCAPE ||
            key == SDL_SCANCODE_F4 || key == SDL_SCANCODE_F8 || key == SDL_SCANCODE_F11) return true;
        for (const auto &b : driving.bind) if (b.key == key) return true;
        for (int i = 0; i < Count; ++i) if (i != slot && keys[i] == key) return true;
        return false;
    }
    int command(SDL_Scancode key, const Controls &driving) const {
        if (!enabled || key == SDL_SCANCODE_UNKNOWN) return -1;
        for (int i = 0; i < Count; ++i)
            if (key == keys[i]) return conflict(i, key, driving) ? -1 : i;
        for (const auto &b : driving.bind) if (b.key == key) return -1;
        switch (key) {
        case SDL_SCANCODE_MEDIA_REWIND:
        case SDL_SCANCODE_MEDIA_PREVIOUS_TRACK: return Previous;
        case SDL_SCANCODE_MEDIA_FAST_FORWARD:
        case SDL_SCANCODE_MEDIA_NEXT_TRACK: return Next;
        case SDL_SCANCODE_MEDIA_PLAY_PAUSE: return Pause;
        case SDL_SCANCODE_MEDIA_PLAY: return PlayOnly;
        case SDL_SCANCODE_MEDIA_PAUSE: return PauseOnly;
        case SDL_SCANCODE_MUTE: return Mute;
        case SDL_SCANCODE_VOLUMEDOWN: return Quieter;
        case SDL_SCANCODE_VOLUMEUP: return Louder;
        default: return -1;
        }
    }
    struct Rect { float x, y, w, h; };
    struct Dimensions { float width, height; };
    static constexpr Dimensions dimensions(Skin type) {
        switch (type) {
        case Skin::Radio:
        case Skin::Amber: return {356,92};
        case Skin::Modern: return {316,76};
        case Skin::RandomTape:
        case Skin::Gold:
        case Skin::Silver:
        case Skin::Cassette: return {266,154};
        default: return {292,68};
        }
    }
    float width_units() const { return dimensions(skin).width; }
    float height_units() const { return dimensions(skin).height; }
    // Keep the drawing coordinates and saved slider value independent of
    // the smaller footprint shared by the tray and every cassette model.
    float scale_percent() const { return is_tape(skin) ? size * .65f : float(size); }
    Rect rect(float width, float height) const {
        const float unit = std::min(height * scale_percent() / 72000.f, width / (width_units()+32.f));
        const float w = width_units() * unit, h = height_units() * unit;
        return {(width - w) * (x / 1000.f), (height - h) * (y / 1000.f), w, h};
    }
};
} // namespace app
