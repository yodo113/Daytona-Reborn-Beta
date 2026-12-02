// The wheel screen's force feedback test, started by the player: one effect
// at a time on the selected device, short and weak by default, stopped at its
// end, by the stop button, on leaving the screen and when the device goes.
// What the device exposes decides what can be tested: a constant force (a
// push one way, which also checks the direction), the spring and the friction
// (conditions), or only rumble (gamepads, some pedals and rims). Each test
// says whether SDL accepted it; whether it was felt, and which way, is the
// player's answer.
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>
#include <string>

namespace app {

class HapticTest {
public:
    enum Effect { Pulse, Constant, Spring, Friction, Rumble, kEffects };
    struct Caps {
        bool haptic = false, rumble = false, trigger_rumble = false;
        bool effect[kEffects] = {};
        std::string name; // the haptic device's own name
        std::string why;  // when nothing can be tested
    };

    // What the device can do. Opens its haptics for a moment if not open.
    Caps probe(SDL_Joystick *joy);
    // Plays one effect for `ms`: strength 0..1, direction +1 right / -1 left
    // (after the race's "Invert the force" setting). Returns whether it was sent.
    bool play(SDL_Joystick *joy, Effect effect, float strength, int direction, bool invert, int ms);
    void update();                      // stops an effect whose time is up
    void stop();                        // now
    void device_removed(SDL_JoystickID id);
    bool running() const { return until_ != 0; }
    const std::string &error() const { return error_; }
    static const char *effect_name(Effect e); // translated

private:
    void release();
    SDL_Haptic *haptic_ = nullptr;
    SDL_Joystick *joy_ = nullptr;
    SDL_JoystickID id_ = 0;
    int effect_ = -1;
    bool rumbling_ = false;
    uint64_t until_ = 0;
    std::string error_;
};

} // namespace app
