// The launcher, the game's settings: a Dear ImGui interface in the game's
// window, in large text, one page per tab. The tabs change with L and R:
// the gamepad's shoulder buttons or triggers, the two keys left and right of
// the top letter row's start (Q and E on QWERTY, A and E on AZERTY), Page Up
// and Page Down, or the wheel's paddles (the buttons bound to gear down and
// up). Game page: the ROM set (browse, per-file verification), language.
// Display, Enhancements, Sound and Network pages. Controls page: every arcade
// control's key, gamepad and wheel/joystick binding (press to bind; a
// joystick axis is moved fully and let go, which calibrates it), live meters,
// dead zones. Wheels page: the wheel screen (app/wheel_screen.h). Settings
// are saved as they change.
#pragma once

#include "app/config.h"
#ifndef M2_MOBILE
#include "app/wheel_screen.h"
#endif
#include "imgui.h"
#include "runtime/rom_import.h"

#include <SDL3/SDL.h>

#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

struct ImFont;

namespace app {

// Fullscreen in Config::fullscreen_mode ("WxH@Hz", "*density" when not 1):
// the display's closest exclusive mode, or borderless at the desktop's ("").
void apply_fullscreen_mode(SDL_Window *window, const std::string &mode);

class Launcher {
public:
    Launcher(Config &cfg, SDL_Window *window);

    enum Result { Stay, StartGame, Resume, Reset, Quit, Back };
    enum Page { PageGame, PageDisplay, PageEnhancements, PageControls, PageWheels, PageSound, PageNight, PageNetwork, kNumPages };
    // Returns true if the event was consumed (binding capture, a tab change).
    bool handle_event(const SDL_Event &e);
    // Escape or the gamepad's East is the launcher's own now (cancels a
    // capture; East is being tested on the Wheels page): do not leave on it.
    bool keeps_back(const SDL_Event &e) const;
    void open(Page page); // shows that page (the home's Wheels button)
    void leave();         // the settings close: stops any capture and wheel test
    Page page() const { return page_; }
    // The home's typefaces (headline, body); the default font otherwise.
    void set_fonts(ImFont *display, ImFont *body) { display_ = display, body_ = body; }
    // Draw the interface (between ImGui::NewFrame and ImGui::Render).
    Result draw(bool game_running, const Devices &devices, bool from_home = false);

    void set_hud_preview(SDL_GPUTexture *texture) { hud_preview_ = texture; }
    bool rom_ok() const { return rom_ok_; }
    const std::string &error() const { return error_; }
    void set_error(const std::string &e) { error_ = e; }
    void set_ffb_device(const char *kind) { ffb_device_ = kind; } // what force feedback is playing on
    void set_link_status(const std::string &s) { link_status_ = s; } // link play, for the Game tab
    void set_pacing_status(const std::string &s) { pacing_status_ = s; } // frame pacing now, for the Game tab
    void set_hdr_status(const std::string &s) { hdr_status_ = s; } // HDR10 or SDR (why), under the box

private:
    void check_rom();
    void change_page(int step);
    bool wheel_paddle(const SDL_Event &e, int &step) const;
    // The pages, inside the scrolling panel; `u` scales the widths (1 at the
    // old launcher's 13 px text).
    void page_game(bool game_running, bool from_home, float u);
    void page_display(float u);
    void page_enhancements(float u);
    void page_controls(const Devices &devices, float u);
    void page_sound(float u);
    void page_night(float u);
    void page_network(float u);
    void heading(const char *title);
    void browse();
    static void SDLCALL dialog_done(void *self, const char *const *files, int filter);

    SDL_GPUTexture *hud_preview_ = nullptr;
    int hud_selected_ = 0;
    ImVec2 hud_grab_{};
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
    Page page_ = PageGame;
    bool page_changed_ = true;  // scroll the new page to its top
    bool trigger_held_[2] = {}; // the gamepad's triggers past half travel
    ImFont *display_ = nullptr, *body_ = nullptr;
    float scale_ = 1;           // this frame's, for the headings
#ifndef M2_MOBILE
    WheelScreen wheels_;
    const Devices *devices_ = nullptr; // the last drawn frame's, for the Wheels page's events
#endif
};

} // namespace app
