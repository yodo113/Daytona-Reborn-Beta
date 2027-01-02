#pragma once

#include "runtime/race_request.h"
#include "app/course_catalog.h"
#include "app/car_model.h"
#include "app/course_map.h"

#include "imgui.h"

#include <functional>
#include <memory>
#include <string>

struct ImFont;

namespace app {

struct Config;
namespace stage { class Cars; }

class HomeMenu {
public:
    HomeMenu();
    ~HomeMenu();
    enum Action { Stay, Play, Resume, Settings, Wheels, Quit, Cancel, DualScreen, Multiplayer, Day, Night, MusicChanged, Update, AdjustGrade };
    void init();
    void select(rt::StartRaceRequest request, unsigned layout = 0) {
        selected_ = courses::extra(layout) ? layout : unsigned(request.course);
        transmission_ = request.transmission;
        mode_ = request.mode;
    }
    // The button of the white band; no label: "Updates".
    void set_update(std::string label, bool busy) { update_label_ = std::move(label); update_busy_ = busy; }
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
    // The game's own races are running behind: else the menu paints its background.
    void set_live(bool live) { live_ = live; }
    // Those races follow the chosen light by themselves, day or night; without
    // that, the circuit in relief shows it.
    void set_night_live(bool on) { night_live_ = on; }
    // A circuit's line, from the player's own data: shown in relief while its
    // name is being chosen or its race prepared. Without it, the cars stay.
    void set_course_map(unsigned layout, CourseMap map) { if (map && layout < courses::count) maps_[layout] = std::move(map); }
    bool has_course_map(unsigned layout) const { return layout < courses::count && maps_[layout]; }
    // The game's own two cars, from the player's own data: at the right while
    // nothing runs there, and for a moment when the gearbox changes.
    void set_cars(CarModel model);
    void open_garage(int index) { garage_open_=true; garage_index_=index; garage_first_=true; }
    bool garage_open() const { return garage_open_; }
    bool has_cars() const;
    // What the scene at the right shows in front of the live races.
    enum class Scene { None, Cars, Course, Players };
    Scene scene() const { return scene_; }
    unsigned layout() const { return players_ > 1 ? 0 : selected_; }
    rt::RaceCourse course() const { return rt::RaceCourse(courses::slot(layout())); }
    // The quick switches at the bottom right: sun shadows, sky light, 120 fps
    // smoothing (the settings' own; null: not offered). `ready`: the rendering
    // they need (hardware, double buffering); else they are shown off.
    struct Quick {
        bool *shadows = nullptr, *sky = nullptr, *smooth = nullptr;
        bool ready = false;
        // The setting belongs to the current profile. A zero applied level
        // with a positive request means the native pass is on hold.
        int *native_level = nullptr;
        int applied_level = -1;
    };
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

    bool language_changed() { const bool c = language_changed_; language_changed_ = false; return c; } // save i18n::current()

private:
    bool garage_open_=false,garage_first_=false;
    int garage_index_=0,preview_index_=-1;
    std::unique_ptr<stage::Cars> garage_preview_;
    bool language_changed_ = false;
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
    bool live_ = false, night_live_ = false;
    float dark_ = 0; // 0 day to 1 night, as the circuit in relief turns
    CourseMap maps_[courses::count];
    float map_shown_ = 0;      // 0 to 1, as it fades in over the races
    std::unique_ptr<stage::Cars> cars_;
    float cars_shown_ = 0, players_shown_ = 0;
    float gear_slide_ = 0; // the frame, from the automatic one (0) to the manual one (1)
    Scene scene_ = Scene::None;
    // The choice last changed, pointed at or reached with the keys: its picture
    // is the one shown, until a moment later.
    Scene wanted_ = Scene::None;
    double wanted_until_ = -1e9;
    unsigned aiming_ = 0;       // which were already so: a mouse left where it was does not take over again
    bool hdr_ = false, hdr_requested_ = false;
    Quick quick_;
    bool quick_changed_ = false;
    std::string hdr_reason_, loading_line_;
    std::string update_label_;
    bool update_busy_ = false;
};

// "HDR10", "SDR", or "SDR (why)" when HDR10 was asked for; translated.
const char *hdr10_status_text(bool active, bool requested, const std::string &reason);

} // namespace app
