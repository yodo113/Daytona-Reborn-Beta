#include "app/controls.h"
#include "app/i18n_mark.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

namespace app {

namespace {
const struct {
    const char *name, *key;
} kActions[kNumActions] = {
    {TXR("Tourner à gauche"), "steer_left"}, {TXR("Tourner à droite"), "steer_right"}, {TXR("Accélérer"), "accelerate"}, {TXR("Freiner"), "brake"},
    {TXR("Vitesse 1"), "gear1"},          {TXR("Vitesse 2"), "gear2"},            {TXR("Vitesse 3"), "gear3"},           {TXR("Vitesse 4"), "gear4"},
    {TXR("Monter un rapport"), "gear_up"},      {TXR("Descendre un rapport"), "gear_down"},    {TXR("Vue 1 (rouge)"), "view1"},    {TXR("Vue 2 (bleue)"), "view2"},
    {TXR("Vue 3 (jaune)"), "view3"}, {TXR("Vue 4 (verte)"), "view4"},    {TXR("Pièce"), "coin"},              {TXR("Start"), "start"},
    {TXR("Test"), "test"},             {TXR("Service"), "service"},
};
} // namespace

const char *action_name(Action a) { return TXR(kActions[a].name); }
const char *action_key(Action a) { return kActions[a].key; }

std::string PadInput::describe() const {
    switch (kind) {
    case Button: {
        const char *n = SDL_GetGamepadStringForButton(SDL_GamepadButton(index));
        return std::string(TXR("Bouton ")) + (n ? n : "?");
    }
    case Axis: {
        const char *n = SDL_GetGamepadStringForAxis(SDL_GamepadAxis(index));
        const bool trigger = index == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || index == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
        return std::string(trigger ? TXR("Gâchette ") : TXR("Axe ")) + (n ? n : "?") + (trigger ? "" : (dir > 0 ? " +" : " -"));
    }
    default: return "-";
    }
}

std::string PadInput::save() const {
    switch (kind) {
    case Button: return std::string("button:") + SDL_GetGamepadStringForButton(SDL_GamepadButton(index));
    case Axis: return std::string("axis:") + SDL_GetGamepadStringForAxis(SDL_GamepadAxis(index)) + (dir > 0 ? ":+" : ":-");
    default: return "none";
    }
}

PadInput PadInput::parse(const std::string &s) {
    PadInput p;
    if (s.compare(0, 7, "button:") == 0) {
        const SDL_GamepadButton b = SDL_GetGamepadButtonFromString(s.substr(7).c_str());
        if (b != SDL_GAMEPAD_BUTTON_INVALID) p.kind = Button, p.index = b;
    } else if (s.compare(0, 5, "axis:") == 0) {
        const auto c = s.find(':', 5);
        const SDL_GamepadAxis a = SDL_GetGamepadAxisFromString(s.substr(5, c - 5).c_str());
        if (a != SDL_GAMEPAD_AXIS_INVALID) p.kind = Axis, p.index = a, p.dir = (c != std::string::npos && s[c + 1] == '-') ? -1 : 1;
    }
    return p;
}

void Devices::add_pad(SDL_Gamepad *p) {
    if (!p) return;
    if (std::find(pads.begin(), pads.end(), p) == pads.end()) pads.push_back(p);
    if (!pad) pad = p;
}

void Devices::handle_event(const SDL_Event &e) {
    switch (e.type) {
    case SDL_EVENT_JOYSTICK_ADDED:
        if (SDL_Joystick *j = SDL_OpenJoystick(e.jdevice.which)) { // our own reference (a gamepad holds another)
            if (std::find(joys.begin(), joys.end(), j) == joys.end()) joys.push_back(j);
            else SDL_CloseJoystick(j);
        }
        break;
    case SDL_EVENT_JOYSTICK_REMOVED:
        for (auto it = joys.begin(); it != joys.end(); ++it)
            if (SDL_GetJoystickID(*it) == e.jdevice.which) {
                SDL_CloseJoystick(*it);
                joys.erase(it);
                break;
            }
        break;
    case SDL_EVENT_GAMEPAD_ADDED:
        for (SDL_Gamepad *p : pads)
            if (SDL_GetGamepadID(p) == e.gdevice.which) return;
        add_pad(SDL_OpenGamepad(e.gdevice.which));
        break;
    case SDL_EVENT_GAMEPAD_REMOVED:
        for (auto it = pads.begin(); it != pads.end(); ++it)
            if (SDL_GetGamepadID(*it) == e.gdevice.which) {
                SDL_CloseGamepad(*it);
                pads.erase(it);
                break;
            }
        pad = pads.empty() ? nullptr : pads.front(); // the next one takes over
        break;
    default: break;
    }
}

void Devices::close_all() {
    for (SDL_Gamepad *p : pads) SDL_CloseGamepad(p);
    if (pad && std::find(pads.begin(), pads.end(), pad) == pads.end()) SDL_CloseGamepad(pad);
    pads.clear();
    pad = nullptr;
    for (SDL_Joystick *j : joys) SDL_CloseJoystick(j);
    joys.clear();
}

std::string joystick_guid(SDL_Joystick *j) {
    char b[64];
    SDL_GUIDToString(SDL_GetJoystickGUID(j), b, sizeof b);
    return b;
}

bool same_model(const std::string &saved, const std::string &connected) {
    if (saved == connected) return true;
    if (saved.size() != 32 || connected.size() != 32) return false;
    Uint16 v1 = 0, p1 = 0, c1 = 0, v2 = 0, p2 = 0, c2 = 0;
    SDL_GetJoystickGUIDInfo(SDL_StringToGUID(saved.c_str()), &v1, &p1, nullptr, &c1);
    SDL_GetJoystickGUIDInfo(SDL_StringToGUID(connected.c_str()), &v2, &p2, nullptr, &c2);
    return v1 != 0 && v1 == v2 && p1 == p2 && c1 == c2;
}

int Devices::matching(const std::string &guid, SDL_Joystick **out, int max) const {
    int n = 0;
    for (SDL_Joystick *j : joys)
        if (n < max && joystick_guid(j) == guid) out[n++] = j;
    if (n) return n;
    for (SDL_Joystick *j : joys) // none exactly: the same model (firmware, backend)
        if (n < max && same_model(guid, joystick_guid(j))) out[n++] = j;
    return n;
}

SDL_Joystick *Devices::find(const std::string &guid) const {
    SDL_Joystick *j = nullptr;
    return matching(guid, &j, 1) ? j : nullptr;
}

float JoyInput::value(const Devices &d, float deadzone) const {
    if (kind == None) return 0.f;
    SDL_Joystick *found[8];
    const int n = d.matching(guid, found, 8);
    if (!n) return 0.f;
    switch (kind) {
    case Button: // the button on any device of this model
        for (int i = 0; i < n; i++)
            if (SDL_GetJoystickButton(found[i], index)) return 1.f;
        return 0.f;
    case Hat:
        for (int i = 0; i < n; i++)
            if (SDL_GetJoystickHat(found[i], index) & mask) return 1.f;
        return 0.f;
    case Axis: { // an axis is one device's: the first one
        if (full == rest) return 0.f;
        const float x = std::clamp(float(SDL_GetJoystickAxis(found[0], index) - rest) / float(full - rest), 0.f, 1.f);
        return x <= deadzone ? 0.f : (x - deadzone) / (1.f - deadzone);
    }
    default: return 0.f;
    }
}

std::string JoyInput::describe(const Devices &d) const {
    if (kind == None) return "-";
    SDL_Joystick *j = d.find(guid);
    std::string what;
    if (kind == Button) what = TXR("Bouton ") + std::to_string(index + 1);
    else if (kind == Hat) what = std::string(TXR("Croix ")) + (mask == SDL_HAT_UP ? TXR("haut") : mask == SDL_HAT_DOWN ? TXR("bas") : mask == SDL_HAT_LEFT ? TXR("gauche") : TXR("droite"));
    else what = TXR("Axe ") + std::to_string(index + 1) + (full > rest ? " +" : " -");
    const char *name = j ? SDL_GetJoystickName(j) : nullptr;
    return what + (j ? std::string(" (") + (name ? name : "joystick") + ")" : TXR(" (non connecté)"));
}

std::string JoyInput::save() const {
    switch (kind) {
    case Button: return "button:" + guid + ":" + std::to_string(index);
    case Hat: return "hat:" + guid + ":" + std::to_string(index) + ":" + std::to_string(mask);
    case Axis: return "axis:" + guid + ":" + std::to_string(index) + ":" + std::to_string(rest) + ":" + std::to_string(full);
    default: return "none";
    }
}

JoyInput JoyInput::parse(const std::string &s) {
    JoyInput j;
    std::vector<std::string> f;
    for (size_t at = 0;;) {
        const size_t c = s.find(':', at);
        f.push_back(s.substr(at, c - at));
        if (c == std::string::npos) break;
        at = c + 1;
    }
    auto num = [&](size_t i) { return i < f.size() ? std::atoi(f[i].c_str()) : 0; };
    if (f.size() >= 3 && f[0] == "button") j.kind = Button, j.guid = f[1], j.index = num(2);
    else if (f.size() >= 4 && f[0] == "hat") j.kind = Hat, j.guid = f[1], j.index = num(2), j.mask = num(3);
    else if (f.size() >= 5 && f[0] == "axis") j.kind = Axis, j.guid = f[1], j.index = num(2), j.rest = num(3), j.full = num(4);
    return j;
}

namespace {
std::string guid_for_id(SDL_JoystickID id) {
    char g[64] = "";
    SDL_GUIDToString(SDL_GetJoystickGUIDForID(id), g, sizeof g);
    return g;
}
} // namespace

JoyInput JoyInput::button(SDL_JoystickID device, int button) {
    JoyInput j;
    j.kind = Button, j.guid = guid_for_id(device), j.index = button;
    return j;
}

JoyInput JoyInput::hat(SDL_JoystickID device, int hat, int direction) {
    JoyInput j;
    j.kind = Hat, j.guid = guid_for_id(device), j.index = hat, j.mask = direction;
    return j;
}

bool Binding::add_button(const JoyInput &in) {
    if (extra.size() >= 3 || joy.kind != JoyInput::Button || in.kind != JoyInput::Button ||
        in.index < 0 || in.index > 255 || in.guid.empty()) return false;
    for (size_t i = 0; i <= extra.size(); ++i) {
        const JoyInput &old = input(i);
        if (old.index == in.index && same_model(old.guid, in.guid)) return false;
    }
    extra.push_back(in);
    return true;
}

void Binding::remove_input(size_t i) {
    if (i > extra.size()) return;
    if (!i && extra.empty()) { joy = {}; return; }
    if (!i) joy = extra.front();
    extra.erase(extra.begin() + (i ? i - 1 : 0));
}

float Binding::joystick_value(const Devices &d, float zone) const {
    float v = joy.value(d, zone);
    for (const JoyInput &in : extra) v = std::max(v, in.value(d, zone));
    return v;
}

void BindingCapture::start(int action, Kind kind, const Devices &devices, SDL_JoystickID only) {
    action_ = action;
    kind_ = kind;
    only_ = only;
    tracking_ = false;
    rest_.clear();
    if (kind == Joy)
        for (SDL_Joystick *j : devices.joys)
            for (int i = 0; i < SDL_GetNumJoystickAxes(j); i++)
                rest_.push_back({{SDL_GetJoystickID(j), i}, SDL_GetJoystickAxis(j, i)});
}

bool BindingCapture::handle_event(const SDL_Event &e, Controls &controls, bool &changed) {
    changed = false;
    if (held_) { // the press that made the binding: its twin event and its release
        const bool down = e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_JOYSTICK_BUTTON_DOWN;
        const bool up = e.type == SDL_EVENT_GAMEPAD_BUTTON_UP || e.type == SDL_EVENT_JOYSTICK_BUTTON_UP;
        const SDL_JoystickID id = e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP
                                      ? e.gbutton.which : e.jbutton.which;
        if ((down || up) && id == held_) {
            if (up) held_ = 0;
            return true;
        }
        if (e.type == SDL_EVENT_JOYSTICK_REMOVED || e.type == SDL_EVENT_GAMEPAD_REMOVED) held_ = 0;
    }
    if (action_ < 0) return false;
    Binding &b = controls.bind[action_];
    auto done = [&] {
        if (kind_ == Joy) b.extra.clear();
        action_ = -1;
        tracking_ = false;
        changed = true;
    };
    auto device_ok = [&](SDL_JoystickID id) { return !only_ || id == only_; };
    if (e.type == SDL_EVENT_KEY_DOWN) {
        if (e.key.scancode == SDL_SCANCODE_ESCAPE) {
            cancel();
        } else if (kind_ == Key) {
            b.key = (e.key.scancode == SDL_SCANCODE_BACKSPACE || e.key.scancode == SDL_SCANCODE_DELETE) ? SDL_SCANCODE_UNKNOWN
                                                                                                         : e.key.scancode;
            done();
        }
        return true;
    }
    if (kind_ == Pad && e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        b.pad.kind = PadInput::Button;
        b.pad.index = e.gbutton.button;
        done();
        held_ = e.gbutton.which;
        return true;
    }
    if (kind_ == Pad && e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && std::abs(int(e.gaxis.value)) > 20000) {
        b.pad.kind = PadInput::Axis;
        b.pad.index = e.gaxis.axis;
        b.pad.dir = e.gaxis.value > 0 ? 1 : -1;
        done();
        return true;
    }
    if (kind_ == Joy && e.type == SDL_EVENT_JOYSTICK_BUTTON_DOWN && !tracking_ && device_ok(e.jbutton.which)) {
        b.joy = JoyInput::button(e.jbutton.which, e.jbutton.button);
        done();
        held_ = e.jbutton.which;
        return true;
    }
    if (kind_ == Joy && e.type == SDL_EVENT_JOYSTICK_HAT_MOTION && !tracking_ && device_ok(e.jhat.which)) {
        const int v = e.jhat.value;
        if (v == SDL_HAT_UP || v == SDL_HAT_DOWN || v == SDL_HAT_LEFT || v == SDL_HAT_RIGHT) {
            b.joy = JoyInput::hat(e.jhat.which, e.jhat.hat, v);
            done();
        }
        return true;
    }
    if (kind_ == Joy && e.type == SDL_EVENT_JOYSTICK_AXIS_MOTION && device_ok(e.jaxis.which)) {
        // An axis binds once it has moved well away from where it rested and
        // come back: its rest value and the furthest it went are its range.
        int rest = 0;
        for (const auto &r : rest_)
            if (r.first.first == e.jaxis.which && r.first.second == int(e.jaxis.axis)) rest = r.second;
        const int v = e.jaxis.value;
        if (!tracking_) {
            if (std::abs(v - rest) > 12000) {
                tracking_ = true;
                joy_id_ = e.jaxis.which, joy_axis_ = e.jaxis.axis, joy_from_ = rest, joy_extreme_ = v;
            }
        } else if (e.jaxis.which == joy_id_ && e.jaxis.axis == joy_axis_) {
            if (std::abs(v - joy_from_) > std::abs(joy_extreme_ - joy_from_)) joy_extreme_ = v;
            if (std::abs(v - joy_from_) * 10 < std::abs(joy_extreme_ - joy_from_) * 3) { // let go: back within 30%
                b.joy = JoyInput{};
                b.joy.kind = JoyInput::Axis;
                b.joy.guid = guid_for_id(joy_id_);
                b.joy.index = joy_axis_;
                b.joy.rest = joy_from_;
                b.joy.full = joy_extreme_;
                done();
            }
        }
        return true;
    }
    return e.type == SDL_EVENT_KEY_UP || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP || e.type == SDL_EVENT_JOYSTICK_BUTTON_UP;
}

void Controls::set_defaults(bool pc_only) {
    auto b = [&](Action a, SDL_Scancode k, PadInput::Kind kind, int index, int dir = 1) {
        if (pc_only && cabinet_only(a)) return;
        bind[a].key = k;
        bind[a].pad.kind = kind;
        bind[a].pad.index = index;
        bind[a].pad.dir = dir;
        bind[a].replace_joy({});
    };
    b(SteerLeft, SDL_SCANCODE_LEFT, PadInput::Axis, SDL_GAMEPAD_AXIS_LEFTX, -1);
    b(SteerRight, SDL_SCANCODE_RIGHT, PadInput::Axis, SDL_GAMEPAD_AXIS_LEFTX, +1);
    b(Accelerate, SDL_SCANCODE_UP, PadInput::Axis, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
    b(Brake, SDL_SCANCODE_DOWN, PadInput::Axis, SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
    b(Gear1, SDL_SCANCODE_1, PadInput::None, 0);
    b(Gear2, SDL_SCANCODE_2, PadInput::None, 0);
    b(Gear3, SDL_SCANCODE_3, PadInput::None, 0);
    b(Gear4, SDL_SCANCODE_4, PadInput::None, 0);
    b(GearUp, SDL_SCANCODE_W, PadInput::Button, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    b(GearDown, SDL_SCANCODE_Q, PadInput::Button, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
    b(View1, SDL_SCANCODE_A, PadInput::Button, SDL_GAMEPAD_BUTTON_SOUTH);
    b(View2, SDL_SCANCODE_S, PadInput::Button, SDL_GAMEPAD_BUTTON_EAST);
    b(View3, SDL_SCANCODE_D, PadInput::Button, SDL_GAMEPAD_BUTTON_WEST);
    b(View4, SDL_SCANCODE_F, PadInput::Button, SDL_GAMEPAD_BUTTON_NORTH);
    b(Coin, SDL_SCANCODE_5, PadInput::Button, SDL_GAMEPAD_BUTTON_BACK);
    b(Start, SDL_SCANCODE_RETURN, PadInput::Button, SDL_GAMEPAD_BUTTON_START);
    b(Test, SDL_SCANCODE_F2, PadInput::None, 0);
    b(Service, SDL_SCANCODE_F3, PadInput::None, 0);
    deadzone = 0.08f;
    joy_deadzone = accelerator_deadzone = brake_deadzone = 0.02f;
    wheel_sensitivity = 1.0f;
    pad_steer_sensitivity = 0.55f;
    pad_steer_speed = 0.07f;
    steer_invert = false;
}

namespace {
// A gamepad binding on any connected gamepad (captured from any of them).
float pad_value(const PadInput &p, const Devices &d, float deadzone) {
    float v = 0.f;
    auto read = [&](SDL_Gamepad *pad) {
        if (p.kind == PadInput::Button && SDL_GetGamepadButton(pad, SDL_GamepadButton(p.index))) v = 1.f;
        if (p.kind == PadInput::Axis) {
            const auto axis = SDL_GamepadAxis(p.index);
            const bool trigger = axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
            // Triggers have a mechanical stop. Keep a small rest margin without
            // applying the stick's wider drift compensation to the triggers.
            const float zone = trigger ? std::min(deadzone, 0.02f) : deadzone;
            float x = SDL_GetGamepadAxis(pad, axis) / 32767.f * float(p.dir);
            x = std::clamp(x, 0.f, 1.f);
            x = x <= zone ? 0.f : (x - zone) / (1.f - zone); // full travel still reaches 1
            v = std::max(v, x);
        }
    };
    if (p.kind == PadInput::None) return 0.f;
    for (SDL_Gamepad *pad : d.pads) read(pad);
    if (d.pad && std::find(d.pads.begin(), d.pads.end(), d.pad) == d.pads.end()) read(d.pad);
    return v;
}
} // namespace

float Controls::value(Action a, const bool *keys, const Devices &d) const {
    const Binding &b = bind[a];
    float v = (b.key != SDL_SCANCODE_UNKNOWN && keys && keys[b.key]) ? 1.f : 0.f;
    v = std::max(v, pad_value(b.pad, d, deadzone));
    float joy = b.joystick_value(d, axis_deadzone(a));
    if ((a == SteerLeft || a == SteerRight) && b.joy.kind == JoyInput::Axis) {
        const float sensitivity = std::isfinite(wheel_sensitivity)
            ? std::clamp(wheel_sensitivity, 0.25f, 3.0f) : 1.0f;
        // Apply after calibration/dead zone, preserving centre and full lock.
        if (sensitivity != 1.0f) joy = std::pow(joy, 1.0f / sensitivity);
    }
    return std::max({v, joy, touch[a]});
}

bool Controls::analog_source(Action a, const Devices &d) const {
    return (touch_steering && (a == SteerLeft || a == SteerRight)) ||
           ((d.pad || !d.pads.empty()) && bind[a].pad.kind == PadInput::Axis) || (bind[a].joy.kind == JoyInput::Axis && d.find(bind[a].joy.guid));
}

uint8_t Controls::steering_adc(float normalized) {
    return uint8_t(std::lround(0x80 + std::clamp(normalized, -1.f, 1.f) * 0x60));
}

int Controls::direct_gear(const bool *keys, const Devices &d) const {
    int selected = 0;
    for (int g = 0; g < 4; ++g) {
        if (value(Action(Gear1 + g), keys, d) <= 0.5f) continue;
        if (selected) return -1;
        selected = g + 1;
    }
    return selected;
}

rt::Inputs Controls::sample(const bool *keys, const Devices &d) {
    rt::Inputs in;
    // Steering: an analogue stick sets the position directly; keys ramp toward full lock and back.
    const float l = value(SteerLeft, keys, d), r = value(SteerRight, keys, d);
    float target = r - l;
    if (steer_invert) target = -target;
    const bool analog = (analog_source(SteerLeft, d) || analog_source(SteerRight, d)) &&
                        !(keys && (keys[bind[SteerLeft].key] || keys[bind[SteerRight].key]));
    const bool wheel = (bind[SteerLeft].joy.kind == JoyInput::Axis && d.find(bind[SteerLeft].joy.guid)) ||
                       (bind[SteerRight].joy.kind == JoyInput::Axis && d.find(bind[SteerRight].joy.guid));
    const bool pad_stick = analog && !wheel && !touch_steering && (d.pad || !d.pads.empty()) &&
                           (bind[SteerLeft].pad.kind == PadInput::Axis || bind[SteerRight].pad.kind == PadInput::Axis);
    if (pad_stick) {
        // Gamepad: a response curve (full lock kept), then the wheel turned
        // toward the stick at a limited rate, as a hand turns a wheel.
        const float s = std::clamp(std::isfinite(pad_steer_sensitivity) ? pad_steer_sensitivity : 1.0f, 0.25f, 1.0f);
        // Blend linear and cubic response. The linear share keeps small
        // corrections visible after conversion to the cabinet's 8-bit ADC.
        const float curved = std::lerp(target * target * target, target, s);
        const float rate = std::clamp(std::isfinite(pad_steer_speed) ? pad_steer_speed : 1.0f, 0.02f, 1.0f);
        steer += std::clamp(curved - steer, -rate, rate);
    } else {
        steer = analog ? target : steer + std::clamp(target - steer, -0.12f, 0.12f);
    }
    accel = value(Accelerate, keys, d);
    brake = value(Brake, keys, d);
    // ADC ranges (MAME's daytona ports): steering 0x20-0xe0 centred on 0x80, pedals 0x20 (up) to 0xe0 (floored)
    in.steer = steering_adc(steer);
    in.accel = uint8_t(std::lround(0x20 + std::clamp(accel, 0.f, 1.f) * 0xc0));
    in.brake = uint8_t(std::lround(0x20 + std::clamp(brake, 0.f, 1.f) * 0xc0));

    // An engaged gate owns the gearbox. Consume paddle edges even during
    // a direct selection so releasing the lever cannot replay a shift.
    const int direct = direct_gear(keys, d);
    const bool up = value(GearUp, keys, d) > 0.5f;
    const bool down = value(GearDown, keys, d) > 0.5f;
    if (direct > 0) gear = direct;
    else if (direct == 0 && up != down && !(up ? held_[GearUp] : held_[GearDown]))
        gear = std::clamp(gear + (up ? 1 : -1), 1, 4);
    held_[GearUp] = up;
    held_[GearDown] = down;
    static const uint8_t gearvalue[5] = {0, 2, 1, 6, 5}; // MAME daytona_gearbox_r: neutral, 1-4
    in.in1 = uint8_t((in.in1 & ~0x70) | (gearvalue[gear] << 4));

    auto low = [&](uint8_t &port, uint8_t bit, Action a) { if (value(a, keys, d) > 0.5f) port &= uint8_t(~bit); };
    low(in.in0, 0x01, Coin);
    low(in.in0, 0x04, Test);
    low(in.in0, 0x08, Service);
    low(in.in0, 0x10, Start);
    low(in.in0, 0x20, View1);
    low(in.in0, 0x40, View2);
    low(in.in0, 0x80, View3);
    low(in.in1, 0x01, View4);
    if (trace) {
        // The digital actions as they turn on and off, and what gave them.
        for (int a = Gear1; a < kNumActions; a++) {
            const bool on = value(Action(a), keys, d) > 0.5f;
            if (on == traced_[a]) continue;
            traced_[a] = on;
            const char *from = on ? source(Action(a), keys, d) : nullptr;
            std::fprintf(trace, "input: frame %llu: action %s %s%s%s (in0 %02x in1 %02x gear %d)\n",
                         (unsigned long long)trace_frame, action_key(Action(a)), on ? "on" : "off",
                         from ? " from " : "", from ? from : "", in.in0, in.in1, gear);
        }
        std::fflush(trace);
    }
    return in;
}

const char *Controls::source(Action a, const bool *keys, const Devices &d) const {
    const Binding &b = bind[a];
    if (b.key != SDL_SCANCODE_UNKNOWN && keys && keys[b.key]) return "key";
    if (pad_value(b.pad, d, deadzone) > 0.5f) return "pad";
    if (b.joystick_value(d, axis_deadzone(a)) > 0.5f) return "joy";
    if (touch[a] > 0.5f) return "touch";
    return nullptr;
}

void Controls::log_bindings(std::FILE *f, const Devices &d) const {
    if (!f) return;
    for (int a = 0; a < kNumActions; a++) {
        const Binding &b = bind[a];
        if (b.joy.kind == JoyInput::None && b.pad.kind == PadInput::None) continue;
        std::fprintf(f, "input: binding %s: pad %s, joy %s -> %s\n", action_key(Action(a)), b.pad.save().c_str(),
                     b.joy.save().c_str(), b.joy.kind == JoyInput::None ? "-" : b.joy.describe(d).c_str());
        for (const JoyInput &extra : b.extra)
            std::fprintf(f, "input: binding %s: + %s -> %s\n", action_key(Action(a)),
                         extra.save().c_str(), extra.describe(d).c_str());
    }
    std::fflush(f);
}

void trace_input_event(std::FILE *f, const SDL_Event &e, uint64_t frame) {
    if (!f) return;
    auto joy = [&](SDL_JoystickID id, const char *what, int index, int value) {
        char g[64] = "";
        SDL_GUIDToString(SDL_GetJoystickGUIDForID(id), g, sizeof g);
        const char *name = SDL_GetJoystickNameForID(id);
        std::fprintf(f, "input: frame %llu: %s %d = %d on \"%s\" (id %u, guid %s, vid %04x pid %04x%s)\n",
                     (unsigned long long)frame, what, index, value, name ? name : "?", unsigned(id), g,
                     SDL_GetJoystickVendorForID(id), SDL_GetJoystickProductForID(id),
                     SDL_IsGamepad(id) ? ", also a gamepad" : "");
    };
    switch (e.type) {
    case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
    case SDL_EVENT_JOYSTICK_BUTTON_UP:
        joy(e.jbutton.which, "button", e.jbutton.button, e.jbutton.down); break;
    case SDL_EVENT_JOYSTICK_HAT_MOTION: joy(e.jhat.which, "hat", e.jhat.hat, e.jhat.value); break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        joy(e.gbutton.which, SDL_GetGamepadStringForButton(SDL_GamepadButton(e.gbutton.button)), e.gbutton.button, e.gbutton.down);
        break;
    case SDL_EVENT_JOYSTICK_ADDED: joy(e.jdevice.which, "joystick added", 0, 1); break;
    case SDL_EVENT_JOYSTICK_REMOVED:
        std::fprintf(f, "input: frame %llu: joystick %u removed\n", (unsigned long long)frame, unsigned(e.jdevice.which));
        break;
    default: return;
    }
    std::fflush(f);
}

} // namespace app
