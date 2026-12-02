// The launcher: a Dear ImGui interface in the game's window. Game tab: the
// ROM set (browse, per-file verification), graphics API, fullscreen.
// Controls tab: every arcade control's key, gamepad and wheel/joystick
// binding (press to bind; a joystick axis is moved fully and let go, which
// calibrates it), live steering and pedal meters, dead zones. Settings are
// saved as they change.
#pragma once

#include "app/config.h"
#include "runtime/rom_import.h"

#include <SDL3/SDL.h>

#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace app {

// Fullscreen in Config::fullscreen_mode ("WxH@Hz", "*density" when not 1):
// the display's closest exclusive mode, or borderless at the desktop's ("").
void apply_fullscreen_mode(SDL_Window *window, const std::string &mode);

class Launcher {
public:
    Launcher(Config &cfg, SDL_Window *window);

    enum Result { Stay, StartGame, Resume, Reset, Quit, Back };
    // Returns true if the event was consumed (binding capture).
    bool handle_event(const SDL_Event &e);
    // Draw the interface (between ImGui::NewFrame and ImGui::Render).
    Result draw(bool game_running, const Devices &devices, bool from_home = false);

    bool rom_ok() const { return rom_ok_; }
    const std::string &error() const { return error_; }
    void set_error(const std::string &e) { error_ = e; }
    void set_ffb_device(const char *kind) { ffb_device_ = kind; } // what force feedback is playing on
    void set_link_status(const std::string &s) { link_status_ = s; } // link play, for the Game tab
    void set_pacing_status(const std::string &s) { pacing_status_ = s; } // frame pacing now, for the Game tab
    void set_hdr_status(const std::string &s) { hdr_status_ = s; } // HDR10 or SDR (why), under the box

private:
    void check_rom();
    void browse();
    static void SDLCALL dialog_done(void *self, const char *const *files, int filter);

    Config &cfg_;
    std::string hdr_status_;
    SDL_Window *window_;
    std::vector<rt::RomCheck> checks_;
    bool rom_ok_ = false;
    std::string rom_message_, error_;
    const char *ffb_device_ = "none";
    std::string link_status_ = "off";
    std::string pacing_status_;
    char link_next_buf_[256] = {};
    char path_buf_[1024] = {};

    std::mutex dialog_mutex_;
    std::string dialog_result_;
    bool dialog_pending_ = false;

    BindingCapture capture_; // the binding being captured (app/controls.h)
};

} // namespace app
