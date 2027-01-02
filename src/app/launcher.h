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

#include "app/billboard_preview.h"
#include "app/config.h"
#ifndef M2_MOBILE
#include "app/folder_player.h"
#endif
#ifndef M2_MOBILE
#include "app/wheel_screen.h"
#endif
#include "imgui.h"
#include "runtime/rom_import.h"

#include <SDL3/SDL.h>

#include <map>
#include <mutex>
#include <memory>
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
    void open_native_grade() {
        open(PageDisplay);
        page_changed_ = true; // Also reset an already open, scrolled display tab.
        focus_native_grade_ = true;
    }
    void open_invitation_lobby();
    bool in_invitation_lobby() const { return invitation_lobby_; }
#ifndef M2_MOBILE
    void preview_tick(); // every frame: stops the Sound page's song once the page is gone
#endif
    void leave();         // the settings close: stops any capture and wheel test
    Page page() const { return page_; }
    // The home's typefaces (headline, body); the default font otherwise.
    void set_fonts(ImFont *display, ImFont *body) { display_ = display, body_ = body; }
    // Draw the interface (between ImGui::NewFrame and ImGui::Render).
    Result draw(bool game_running, const Devices &devices, bool from_home = false);

    void set_song_count(int count) { song_count_ = count; }
    void set_circuit_track_count(int count) { circuit_track_count_ = count; }
    bool refresh_music() { return std::exchange(refresh_music_,false); }
    void set_hud_preview(SDL_GPUTexture *texture) { hud_preview_ = texture; }
    BillboardPreview &billboard() { return billboard_; }
    bool rom_ok() const { return rom_ok_; }
    void language_changed() { check_rom(); } // chosen on the home: its message again
    const std::string &error() const { return error_; }
    void set_error(const std::string &e) { error_ = e; }
    void set_ffb_device(const char *kind) { ffb_device_ = kind; } // what force feedback is playing on
    void set_link_status(const std::string &s) { link_status_ = s; } // link play, for the Game tab
    // Network game in a star (app/hub_link.h), on the Network page: the
    // host's party code, everyone's status. The buttons leave a request.
    struct Party {
        enum Mode { None, Host, Guest } mode = None;
        std::string code, status, internet; // internet: the router's port, for players outside the house
        std::string relay;                  // the Internet relay (app/relay_bridge.h), when one is set
        std::string invite_url, invite_status;
        bool can_announce = false;
        bool ready = false;
        int ready_count = 0;
        int players = 0, length = 0, course = 0; // the lobby's race, as the host set it
        bool lobby = false, relay_ready = false;
        bool can_start = false, failed = false, internet_failed = false, relay_failed = false;
    };
    enum class PartyRequest { None, Host, HostAndInvite, HostAndInviteWhatsApp, Join, InviteDiscord, InviteWhatsApp, ToggleReady, Start, Leave };
    void ask_party(PartyRequest r) { party_request_ = r; } // as its button (tests)
    void set_party(Party p) { party_ = std::move(p); }
    // The host's race (length: Config::game_length, course 0..2) and this
    // player's gearbox, chosen on the Network page.
    int party_length() const { return party_length_; }
    int party_course() const { return party_course_; }
    bool party_manual() const { return party_manual_; }
    void set_party_choice(int length, int course, bool manual) { party_length_ = length, party_course_ = course, party_manual_ = manual; }
    void set_join_code(const std::string &code); // fills the Join field (--join)
    PartyRequest take_party_request(std::string &code) {
        const auto r = party_request_;
        party_request_ = PartyRequest::None;
        code = join_buf_;
        return r;
    }
    void set_pacing_status(const std::string &s) { pacing_status_ = s; } // frame pacing now, for the Game tab
    void set_native_grade(int grade) { native_grade_ = grade; }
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
    void page_controls(const Devices &devices, bool from_home, float u);
    void page_sound(float u);
#ifndef M2_MOBILE
    void music_loop_editor();
#endif
    void page_night(float u);
    void page_network(bool from_home, float u);
    void draw_invitation_lobby(float scale);
    void heading(const char *title);
    void browse();
    static void SDLCALL dialog_done(void *self, const char *const *files, int filter);

    SDL_GPUTexture *hud_preview_ = nullptr;
    BillboardPreview billboard_;
    int hud_selected_ = 0;
    ImVec2 hud_grab_{};
    Config &cfg_;
    bool focus_native_grade_ = false;
    int native_grade_ = -1; // -1 when the active display path cannot apply the grade.
    bool window_unavailable_ = false;
    std::string hdr_status_;
    SDL_Window *window_;
    std::vector<rt::RomCheck> checks_;
    bool rom_ok_ = false;
    std::string rom_message_, error_;
    const char *ffb_device_ = "none";
    std::string link_status_ = "off";
    std::string pacing_status_;
    char link_next_buf_[256] = {};
    char join_buf_[256] = {};
    char relay_buf_[256] = {};
    Party party_;
    bool invitation_lobby_ = false;
    int party_length_ = 0, party_course_ = 0;
    bool party_manual_ = false;
    PartyRequest party_request_ = PartyRequest::None;
    char path_buf_[1024] = {};

    struct FolderPicker {
        std::mutex lock;
        bool pending = false;
        std::string result;
    };
    std::shared_ptr<FolderPicker> picker_ = std::make_shared<FolderPicker>();
    int music_key_ = -1, song_count_ = -1, circuit_track_count_ = -1;
    bool key_conflict_ = false, refresh_music_ = false;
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
    MusicPreview preview_; // the Sound page's song, with its part from A to B
    MusicLoop loop_;
    std::string loop_file_;
    int loop_drag_ = 0;    // 1 A, 2 B, 3 the place in the song
    bool loop_unsaved_ = false;
    Uint64 preview_drawn_ = 0;
    WheelScreen wheels_;
    const Devices *devices_ = nullptr; // the last drawn frame's, for the Wheels page's events
#endif
};

} // namespace app
