#pragma once
#include "app/controls.h"
#include "app/i18n.h"

namespace app {
// Media buttons are actions rather than printable keys. Use the same caption
// in the key editor and the home legend, keeping normal keys in the OS layout.
inline std::string music_key_label(SDL_Scancode key) {
    switch (key) {
    case SDL_SCANCODE_UNKNOWN: return "-";
    case SDL_SCANCODE_MEDIA_PREVIOUS_TRACK: return TX("Précédent");
    case SDL_SCANCODE_MEDIA_NEXT_TRACK: return TX("Suivant");
    case SDL_SCANCODE_MEDIA_PLAY_PAUSE: return TX("Lecture / Pause");
    case SDL_SCANCODE_MEDIA_PLAY: return TX("Lire");
    case SDL_SCANCODE_MEDIA_PAUSE: return TX("Pause");
    case SDL_SCANCODE_MUTE: return TX("Muet");
    case SDL_SCANCODE_VOLUMEDOWN: return TX("Vol -");
    case SDL_SCANCODE_VOLUMEUP: return TX("Vol +");
    default: return key_label(key);
    }
}
} // namespace app
