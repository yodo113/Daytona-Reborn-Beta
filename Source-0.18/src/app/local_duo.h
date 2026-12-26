#pragma once

#include "app/controls.h"
#include <algorithm>
#include <cstring>

namespace app {

// Each Windows player enumerates the devices independently. Never route
// by vector order or by model GUID (two identical pads share a GUID).
struct LocalDuoPads {
    SDL_JoystickID owners[2]{};

    static bool before(SDL_Gamepad *a, SDL_Gamepad *b) {
        const char *pa = SDL_GetGamepadPath(a), *pb = SDL_GetGamepadPath(b);
        if (int order = std::strcmp(pa ? pa : "", pb ? pb : "")) return order < 0;
        int ia = SDL_GetGamepadPlayerIndex(a), ib = SDL_GetGamepadPlayerIndex(b);
        if (ia != ib) return ia < ib;
        return SDL_GetGamepadID(a) < SDL_GetGamepadID(b);
    }

    SDL_Gamepad *choose(int seat, const Devices &devices, bool wheel) {
        SDL_Gamepad *first = nullptr, *second = nullptr;
        for (auto *p : devices.pads) {
            if (SDL_GetJoystickType(SDL_GetGamepadJoystick(p)) == SDL_JOYSTICK_TYPE_WHEEL) continue;
            if (!first || before(p, first)) {
                second = first;
                first = p;
            } else if (!second || before(p, second)) second = p;
        }
        if (!first) return nullptr;
        // Keep the single-pad and steering-wheel layouts. Once split,
        // unplugging one pad must never transfer its partner to another car.
        if (!owners[0] && (wheel || !second)) return seat == 2 ? first : nullptr;
        return split(seat, first, second);
    }

    // In a trio P1 uses the keyboard/wheel. Wait for two pads before
    // assigning P2/P3, retaining the original path then instance-ID order.
    SDL_Gamepad *choose_trio(int seat, std::vector<SDL_Gamepad *> pads) {
        if (seat < 2 || seat > 3 || pads.empty()) return nullptr;
        // A spare that was already plugged in is not a returning player.
        if (!spares.empty()) {
            std::erase_if(spares, [&](auto id) {
                return std::none_of(pads.begin(), pads.end(), [=](auto *p) { return SDL_GetGamepadID(p) == id; });
            });
            std::erase_if(pads, [&](auto *p) {
                return std::find(spares.begin(), spares.end(), SDL_GetGamepadID(p)) != spares.end();
            });
        }
        if (pads.empty() || (!owners[0] && pads.size() < 2)) return nullptr;
        if (!owners[0] || pads.size() > 2) {
            std::sort(pads.begin(), pads.end(), [&](auto *a, auto *b) {
                auto known = [&](auto id) { return id == owners[0] || id == owners[1]; };
                auto ia = SDL_GetGamepadID(a), ib = SDL_GetGamepadID(b);
                if (known(ia) != known(ib)) return known(ia);
                const char *pa = SDL_GetGamepadPath(a), *pb = SDL_GetGamepadPath(b);
                int order = std::strcmp(pa ? pa : "", pb ? pb : "");
                return order ? order < 0 : ia < ib;
            });
            for (size_t i = 2; i < pads.size(); ++i) spares.push_back(SDL_GetGamepadID(pads[i]));
        }
        return split(seat - 1, pads[0], pads.size() > 1 ? pads[1] : nullptr);
    }

private:
    std::vector<SDL_JoystickID> spares;

    SDL_Gamepad *split(int seat, SDL_Gamepad *first, SDL_Gamepad *second) {
        const auto id = SDL_GetGamepadID(first);
        if (!second) return id == owners[seat - 1] ? first : nullptr;
        const auto other = SDL_GetGamepadID(second);
        if (id == owners[1] || other == owners[0]) {
            owners[0] = other;
            owners[1] = id;
        } else {
            owners[0] = id;
            owners[1] = other;
        }
        return owners[seat - 1] == id ? first : second;
    }
};

} // namespace app
