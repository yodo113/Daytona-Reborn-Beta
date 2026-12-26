// The "Volants" screen, from the PC home: every connected wheel base, pedal
// set, shifter and other controller, identified by brand and model when it
// can be (app/wheel_catalog.h), chosen by hand otherwise. The selected
// device is drawn as a diagram whose buttons, hat directions and axes light
// up as they are used; clicking one shows and changes the arcade control it
// gives. The bindings are the race's own (Config::controls) and are made with
// the launcher's capture (app/controls.h BindingCapture), so what is tested
// here is what the race reads. Gauges show the steering, accelerator and
// brake as the race computes them, and the gear from the bound shifter. The
// force feedback test (app/haptic_test.h) runs only when the player starts it.
#pragma once

#include "app/config.h"
#include "app/haptic_test.h"

#include <SDL3/SDL.h>

#include <string>

namespace app {

class WheelScreen {
public:
    enum Result { Stay, Back };
    // Captures and device removal; returns true if the event was used.
    bool handle_event(const SDL_Event &e, Config &cfg, const Devices &devices);
    void preview_event(const SDL_Event &event);
    bool draw_preview(const Config &cfg, const Devices &devices);
    // `embedded`: inside the settings' Wheels page (app/launcher.h), in its
    // window and its text size, without a Back button.
    Result draw(Config &cfg, const Devices &devices, bool embedded = false, bool from_home = true);
    bool capturing() const { return capture_.active(); }
    void close(); // leaving the screen: stop any test and capture

private:
    SDL_JoystickID preview_id_ = 0;
    SDL_JoystickID selected_ = 0;
    BindingCapture capture_;
    HapticTest haptic_;
    HapticTest::Caps caps_;
    SDL_JoystickID caps_for_ = 0;
    int strength_ = 20;      // percent, the test's
    int last_effect_ = -1;   // the test just sent, for the question
    int last_direction_ = 1;
    std::string answer_;     // the player's answer, shown back
    int popup_kind_ = 0, popup_index_ = 0, popup_mask_ = 0; // the input clicked in the diagram
};

} // namespace app
