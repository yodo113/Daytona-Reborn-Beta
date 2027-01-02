// Control bindings: each arcade control is bound to a key, a gamepad input (a
// button, or one half of an axis) and a joystick input: any connected
// joystick, so a wheel, its pedals and a shifter, even as separate devices
// (by device GUID: an axis, a button or a hat direction). Axis bindings are
// analogue: triggers give the accelerator and brake their full travel, a stick
// or a wheel gives steering. A joystick axis is calibrated when it is bound:
// where it rests and how far it was moved (pedals that rest at either end, or
// short of full range; how far a wheel turns to full lock).
#pragma once

#include "runtime/m2_board.h"

#include <SDL3/SDL.h>

#include <cstdio>
#include <string>
#include <array>
#include <vector>

namespace app {

// The name of the key at a physical place, in the keyboard's own layout.
inline std::string key_label(SDL_Scancode sc) {
    const char *n = SDL_GetKeyName(SDL_GetKeyFromScancode(sc, SDL_KMOD_NONE, false));
    return n && *n ? n : SDL_GetScancodeName(sc);
}

enum Action {
    SteerLeft, SteerRight, Accelerate, Brake,
    Gear1, Gear2, Gear3, Gear4, GearUp, GearDown,
    View1, View2, View3, View4,
    Coin, Start, Test, Service,
    kNumActions
};
// Keep legacy bindings in profiles, but only offer actions that reach the PC race.
constexpr bool cabinet_only(int action) {
    return action == Coin || action == Test || action == Service;
}
inline void filter_pc_controls(rt::Inputs &input) {
    input.in0 |= 0x0d; // active low: coin, test, service
}
const char *action_name(Action a);   // for the UI
const char *action_key(Action a);    // for the config file

struct PadInput {
    enum Kind { None, Button, Axis } kind = None;
    int index = 0; // SDL_GamepadButton or SDL_GamepadAxis
    int dir = 1;   // axis: +1 the positive half, -1 the negative half
    std::string describe() const;
    std::string save() const;
    static PadInput parse(const std::string &s);
};

// The connected input devices: every gamepad and every joystick.
//
// A gamepad binding is captured from whichever gamepad was pressed, so it is
// read from every connected gamepad: the same input on any of them gives the
// action, whatever order they were plugged in (a wheel that SDL also sees as a
// gamepad, a virtual pad from a driver, a second controller).
//
// A joystick binding names its device by SDL GUID. Several devices can share
// one GUID (two identical USB boxes, a composite wheel base with several
// interfaces), and a firmware update or another SDL backend changes the
// version and driver bytes of a device's GUID. A binding reads from every
// device with its exact GUID, or, when none is connected, from the devices
// with the same vendor, product and name (SDL's CRC of it).
struct Devices {
    SDL_Gamepad *pad = nullptr; // the first gamepad: the one shown and vibrated
    std::vector<SDL_Gamepad *> pads;
    std::vector<SDL_Joystick *> joys;
    // SDL device events: opens and closes devices as they come and go.
    void handle_event(const SDL_Event &e);
    void add_pad(SDL_Gamepad *p); // a gamepad opened elsewhere (startup on mobile, tests)
    void close_all();
    SDL_Joystick *find(const std::string &guid) const; // the first joystick a binding with this GUID reads
    // Every joystick a binding with this GUID reads, at most `max` (see above).
    int matching(const std::string &guid, SDL_Joystick **out, int max) const;
};

// The GUID string of a joystick, as bindings store it.
std::string joystick_guid(SDL_Joystick *j);
// Two GUIDs that name the same model: equal, or the same vendor, product and
// name CRC with a vendor set (the version and the SDL backend may differ).
bool same_model(const std::string &saved, const std::string &connected);

// Diagnostic of the whole chain, one line each: device events (buttons, hats,
// gamepad buttons, with the device's name and GUID) here, and in
// Controls::sample the actions as they turn on and off with the input that
// gave them. M2_INPUT_TRACE=FILE, or the launcher's checkbox (daytona.log).
void trace_input_event(std::FILE *f, const SDL_Event &e, uint64_t frame);

struct JoyInput {
    enum Kind { None, Button, Axis, Hat } kind = None;
    std::string guid; // the device (SDL_GUIDToString)
    int index = 0;    // button, axis or hat number
    int rest = 0, full = 32767; // axis: raw value at rest and at full travel
    int mask = 0;     // hat: the SDL_HAT_ direction
    float value(const Devices &d, float deadzone) const; // 0..1
    std::string describe(const Devices &d) const;
    std::string save() const;
    static JoyInput parse(const std::string &s);
    // A binding as the launcher and the wheel screen capture it, from the
    // event's device: the press of a button, a hat pushed one way.
    static JoyInput button(SDL_JoystickID device, int button);
    static JoyInput hat(SDL_JoystickID device, int hat, int direction);
};

struct Binding {
    SDL_Scancode key = SDL_SCANCODE_UNKNOWN;
    PadInput pad;
    JoyInput joy;
    // Additional digital inputs are opt-in for the six gearbox actions.
    // Keep the primary input in the legacy .joy field.
    std::vector<JoyInput> extra;
    const JoyInput &input(size_t i) const { return i == 0 ? joy : extra[i - 1]; }
    void replace_joy(const JoyInput &in) { joy = in; extra.clear(); }
    bool add_button(const JoyInput &in);
    void remove_input(size_t i);
    float joystick_value(const Devices &d, float zone) const;
};

struct Controls {
    std::array<float, kNumActions> touch{};
    bool touch_steering = false;
    Binding bind[kNumActions];
    float deadzone = 0.08f;       // gamepad axis dead zone, capped at 2% for triggers
    float joy_deadzone = 0.02f;   // wheel / joystick, separate from pedals
    float accelerator_deadzone = 0.02f;
    float brake_deadzone = 0.02f;
    float axis_deadzone(Action a) const {
        return a == Accelerate ? accelerator_deadzone : a == Brake ? brake_deadzone : joy_deadzone;
    }
    static uint8_t steering_adc(float normalized);
    // 0 = no direct selection, -1 = overlapping contacts.
    int direct_gear(const bool *keys, const Devices &d) const;
    float wheel_sensitivity = 1.0f; // response curve, 0.25..3; 1 is linear
    // Linear share of the stick response (0.25..1), blended with a cubic
    // curve for finer adjustments near centre. Both reach full lock.
    // Pad speed caps the change per simulation tick (0.02..1; 1 is instant
    // from centre to either lock).
    float pad_steer_sensitivity = 0.55f;
    float pad_steer_speed = 0.07f;
    bool steer_invert = false;

    void set_defaults(bool pc_only = false);
    // Current value of an action, 0..1 (keys and buttons are 0 or 1).
    float value(Action a, const bool *keys, const Devices &d) const;
    bool analog_source(Action a, const Devices &d) const; // an axis binding is in use

    // Build this frame's I/O board inputs. Keyboard steering ramps; analogue
    // steering and pedals are direct.
    rt::Inputs sample(const bool *keys, const Devices &d);

    // What gives an action now, for the trace and the wheel screen:
    // "key", "pad", "joy", "touch" or nullptr.
    const char *source(Action a, const bool *keys, const Devices &d) const;
    void log_bindings(std::FILE *f, const Devices &d) const;

    // Live values for the UI
    float steer = 0, accel = 0, brake = 0;
    int gear = 1;
    std::FILE *trace = nullptr; // see trace_input_event
    uint64_t trace_frame = 0;
private:
    bool held_[kNumActions] = {};
    bool traced_[kNumActions] = {};
};

// Binding capture, shared by the launcher's table and the wheel screen: the
// same press gives the same saved binding wherever it is made. A key, a
// gamepad input (any gamepad), or a joystick input: a button press, a hat
// pushed one way, or an axis moved well away from rest and let go (its rest
// and the furthest it went are its calibrated range). `only` limits a
// joystick capture to one device (the wheel screen's selected device).
class BindingCapture {
public:
    enum Kind { Key, Pad, Joy };
    void start(int action, Kind kind, const Devices &devices, SDL_JoystickID only = 0);
    void cancel() { action_ = -1, tracking_ = false, held_ = 0; }
    bool active() const { return action_ >= 0; }
    // After a button capture, until that button is let go: the press is the
    // binding's, never Back (a PS4's Circle is the gamepad's East and also a
    // joystick button: two events for one press, the second after the capture).
    bool holding() const { return held_ != 0; }
    bool capturing(int action, Kind kind) const { return action_ == action && kind_ == kind; }
    bool tracking() const { return tracking_; } // an axis is being moved
    // Returns true if the event was used. `changed` is set when a binding was made.
    bool handle_event(const SDL_Event &e, Controls &controls, bool &changed);

private:
    int action_ = -1;
    SDL_JoystickID held_ = 0; // the device whose button just made a binding, until it is let go
    Kind kind_ = Key;
    SDL_JoystickID only_ = 0;
    std::vector<std::pair<std::pair<SDL_JoystickID, int>, int>> rest_; // every axis's value at the start
    bool tracking_ = false;
    SDL_JoystickID joy_id_ = 0;
    int joy_axis_ = 0, joy_from_ = 0, joy_extreme_ = 0;
};

} // namespace app
