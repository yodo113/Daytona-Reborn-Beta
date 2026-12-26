// Wheel screen catalogue: which brand and model a connected device is, and
// what it is for (a wheel base, pedals, a shifter...). The bases are SDL's own
// list of wheels (src/joystick/SDL_joystick.c, by USB vendor and product);
// pedals, shifters and handbrakes connected on their own are recognised by
// their name. A rim fitted to a base sends its buttons through the base: SDL
// does not tell which rim is fitted, so the rim is shown through the base.
// Anything else falls back to a generic profile the player can change.
#pragma once

#include <cstdint>
#include <string>

namespace app::wheels {

enum class Role { Base, Pedals, Shifter, Handbrake, ButtonBox, Gamepad, Generic };

struct Model {
    const char *id;     // saved in launcher.ini (wheel_model)
    const char *brand;  // "" for the generic profiles
    const char *name;
    uint16_t vendor, product; // 0: chosen by hand only
    Role role;
};

// Every model and generic profile, the generic profiles first.
const Model *models(int &count);
const Model *model_by_id(const std::string &id);

// What a connected device is: by vendor and product, else by its name and
// what SDL says it is (gamepad, throttle...). Never null: a generic profile.
// `exact` says whether the model itself was recognised.
const Model &identify(uint16_t vendor, uint16_t product, const char *name, bool is_gamepad, bool &exact);
const char *brand_of_vendor(uint16_t vendor); // "" when unknown
const char *role_name(Role r);                // translated

// The player's choice for each device (by GUID), as saved: "guid:id,guid:id".
std::string chosen(const std::string &saved, const std::string &guid);
std::string choose(const std::string &saved, const std::string &guid, const std::string &id); // "" id: automatic

} // namespace app::wheels
