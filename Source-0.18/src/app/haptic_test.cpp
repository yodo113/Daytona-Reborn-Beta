#include "app/haptic_test.h"
#include "app/i18n_mark.h"

#include <algorithm>
#include <cmath>

namespace app {

namespace {
SDL_HapticDirection steering_axis() { // as the race sends its forces (app/ffb.cpp)
    SDL_HapticDirection dir{};
    dir.type = SDL_HAPTIC_STEERING_AXIS;
    return dir;
}
} // namespace

const char *HapticTest::effect_name(Effect e) {
    switch (e) {
    case Pulse: return TXR("Impulsion courte");
    case Constant: return TXR("Force constante");
    case Spring: return TXR("Effet ressort");
    case Friction: return TXR("Friction");
    case Rumble: return TXR("Vibrations");
    default: return "?";
    }
}

HapticTest::Caps HapticTest::probe(SDL_Joystick *joy) {
    Caps c;
    if (!joy) {
        c.why = TXR("Aucun périphérique choisi.");
        return c;
    }
    const SDL_PropertiesID props = SDL_GetJoystickProperties(joy);
    c.rumble = SDL_GetBooleanProperty(props, SDL_PROP_JOYSTICK_CAP_RUMBLE_BOOLEAN, false);
    c.trigger_rumble = SDL_GetBooleanProperty(props, SDL_PROP_JOYSTICK_CAP_TRIGGER_RUMBLE_BOOLEAN, false);
    c.effect[Rumble] = c.rumble;
    c.haptic = SDL_IsJoystickHaptic(joy);
    if (c.haptic) {
        // Shared with the race's force feedback when it holds it (SDL counts references).
        if (SDL_Haptic *h = SDL_OpenHapticFromJoystick(joy)) {
            const Uint32 f = SDL_GetHapticFeatures(h);
            c.effect[Pulse] = c.effect[Constant] = (f & SDL_HAPTIC_CONSTANT) != 0;
            c.effect[Spring] = (f & SDL_HAPTIC_SPRING) != 0;
            c.effect[Friction] = (f & SDL_HAPTIC_FRICTION) != 0;
            if (const char *n = SDL_GetHapticName(h)) c.name = n;
            SDL_CloseHaptic(h);
        } else {
            c.haptic = false;
            c.why = std::string(TXR("Le retour de force n'a pas pu être ouvert : ")) + SDL_GetError() +
                    TXR(" (un autre logiciel du volant l'utilise peut-être en exclusivité).");
        }
    }
    if (!c.haptic && !c.rumble && c.why.empty())
        c.why = TXR("Ce périphérique ne déclare ni retour de force ni vibrations à SDL : pilote absent, mode "
                    "de compatibilité, ou effets réservés au logiciel du fabricant.");
    return c;
}

void HapticTest::release() {
    if (haptic_) {
        if (effect_ >= 0) {
            SDL_StopHapticEffect(haptic_, effect_);
            SDL_DestroyHapticEffect(haptic_, effect_);
        }
        SDL_CloseHaptic(haptic_);
    }
    if (rumbling_ && joy_) SDL_RumbleJoystick(joy_, 0, 0, 0);
    haptic_ = nullptr;
    joy_ = nullptr;
    id_ = 0;
    effect_ = -1;
    rumbling_ = false;
    until_ = 0;
}

void HapticTest::stop() { release(); }

void HapticTest::device_removed(SDL_JoystickID id) {
    if (id && id == id_) release(); // before SDL closes the joystick
}

void HapticTest::update() {
    if (until_ && SDL_GetTicks() >= until_) release();
}

bool HapticTest::play(SDL_Joystick *joy, Effect effect, float strength, int direction, bool invert, int ms) {
    release();
    error_.clear();
    if (!joy) return false;
    strength = std::clamp(std::isfinite(strength) ? strength : 0.f, 0.f, 1.f);
    ms = std::clamp(ms, 50, 3000);
    joy_ = joy;
    id_ = SDL_GetJoystickID(joy);
    if (effect == Rumble) {
        const auto level = Uint16(std::lround(strength * 0xffff));
        rumbling_ = SDL_RumbleJoystick(joy, level, level, Uint32(ms));
        if (!rumbling_) {
            error_ = SDL_GetError();
            release();
            return false;
        }
        until_ = SDL_GetTicks() + Uint64(ms);
        return true;
    }
    if (!(haptic_ = SDL_OpenHapticFromJoystick(joy))) {
        error_ = SDL_GetError();
        release();
        return false;
    }
    SDL_HapticEffect e{};
    const Uint32 length = Uint32(ms);
    const int sign = (direction < 0 ? -1 : 1) * (invert ? -1 : 1);
    if (effect == Pulse || effect == Constant) {
        e.constant.type = SDL_HAPTIC_CONSTANT;
        e.constant.direction = steering_axis();
        e.constant.length = length;
        e.constant.level = Sint16(std::lround(sign * strength * 0x7fff));
        // A soft start and end: no knock at the start or the end of the test.
        e.constant.attack_length = e.constant.fade_length = Uint16(std::min(ms / 5, 150));
    } else {
        e.condition.type = Uint16(effect == Spring ? SDL_HAPTIC_SPRING : SDL_HAPTIC_FRICTION);
        e.condition.direction = steering_axis();
        e.condition.length = length;
        const auto coeff = Sint16(std::lround(strength * 0x7fff));
        const auto sat = Uint16(std::lround(strength * 0xffff));
        e.condition.right_coeff[0] = e.condition.left_coeff[0] = coeff;
        e.condition.right_sat[0] = e.condition.left_sat[0] = sat;
    }
    effect_ = SDL_CreateHapticEffect(haptic_, &e);
    if (effect_ < 0 || !SDL_RunHapticEffect(haptic_, effect_, 1)) {
        error_ = SDL_GetError();
        release();
        return false;
    }
    until_ = SDL_GetTicks() + Uint64(ms) + 100;
    return true;
}

} // namespace app
