#pragma once

#include "runtime/race_request.h"
#include "app/course_catalog.h"

#include "imgui.h"

#include <functional>
#include <string>

struct ImFont;

namespace app {

struct Config;

class HomeMenu {
public:
    enum Action { Stay, Play, Resume, Settings, Wheels, Quit, Cancel, DualScreen, Multiplayer, Day, Night, MusicChanged
#ifdef RUA_MAC018
        , PersonalMusic
#endif
    };
    void init();
    void select(rt::StartRaceRequest request, unsigned layout = 0) {
        selected_ = courses::extra(layout) ? layout : unsigned(request.course);
        transmission_ = request.transmission;
        mode_ = request.mode;
    }
    Action draw(bool has_race, bool loading, bool night, const char *message, float opacity,
                const std::function<bool()> &preview, int local_seat, int &original_track, int local_players = 2, Config *config = nullptr);
    // The output actually in use, shown at the bottom right (HDR10 or SDR,
    // with why when HDR10 was asked for).
    // The loading screen's line (a network race: who is awaited); empty: a solo race's.
    void set_loading(const std::string &line) { loading_line_ = line; }
    void set_hdr(bool hdr, bool requested, const std::string &reason) {
        hdr_ = hdr;
        hdr_requested_ = requested;
        hdr_reason_ = reason;
    }
    unsigned layout() const { return players_ > 1 ? 0 : selected_; }
    rt::RaceCourse course() const { return rt::RaceCourse(courses::slot(layout())); }
    // The quick switches at the bottom right: sun shadows, sky light, 120 fps
    // smoothing (the settings' own; null: not offered). `ready`: the rendering
    // they need (hardware, double buffering); else they are shown off.
    struct Quick { bool *shadows = nullptr, *sky = nullptr, *smooth = nullptr; bool ready = false; };
    void set_quick(const Quick &q) { quick_ = q; }
    // the channel's logo (Retro Upgrade Atelier), a round mark in the corner:
    // the billboard's animation, `frames` square frames in a grid of
    // `columns`; none: not drawn
    void set_logo(ImTextureID logo, int frames, int columns) { logo_ = logo, logo_frames_ = frames, logo_columns_ = columns; }
    bool quick_changed() { const bool c = quick_changed_; quick_changed_ = false; return c; } // save the settings
    ImFont *display_font() const { return display_; } // the headline and body typefaces, for the settings
    ImFont *body_font() const { return body_; }
    rt::StartRaceRequest request() const { return {course(), transmission_, mode_}; }

    int local_players() const { return players_; }

    // Race length (Config::game_length, the cabinet's GAME MODE): 0 Normal,
    // 1 Grand Prix, 2 Endurance. A press on the selected race button cycles it.
    void set_song_count(int count) { song_count_ = count; }
    void set_game_length(int length) { game_length_ = length; }
    int game_length() const { return game_length_; }
    bool game_length_changed() { const bool c = length_changed_; length_changed_ = false; return c; } // save it

private:
    int song_count_ = -1;
    int game_length_ = 0;
    bool length_changed_ = false;
    int players_ = 1;
    enum class Screen { Ready, Loading, Paused };
    Screen screen_ = Screen::Ready;
    unsigned selected_ = 0;
    rt::RaceTransmission transmission_ = rt::RaceTransmission::Automatic;
    rt::RaceMode mode_ = rt::RaceMode::Normal;
    ImFont *display_ = nullptr, *body_ = nullptr;
    ImTextureID logo_ = 0;
    int logo_frames_ = 1, logo_columns_ = 1;
    bool hdr_ = false, hdr_requested_ = false;
    Quick quick_;
    bool quick_changed_ = false;
    std::string hdr_reason_, loading_line_;
};

// "HDR10", "SDR", or "SDR (why)" when HDR10 was asked for; translated.
const char *hdr10_status_text(bool active, bool requested, const std::string &reason);

} // namespace app
