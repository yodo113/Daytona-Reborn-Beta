#pragma once

#include <SDL3/SDL.h>

#include <cstdlib>

namespace app {

// M2_TEST_DISPLAY=1 (trials only): the window is created on a secondary
// display, without ever crossing the primary one nor taking the keyboard.
// Unset, the normal launch is unchanged. Without a second display the window is
// refused, so that a trial can never land on the screen in use.
inline bool test_display_wanted() {
    const char *v = std::getenv("M2_TEST_DISPLAY");
    return v && *v == '1';
}

inline SDL_Window *create_window_on_test_display(const char *title, int w, int h, SDL_WindowFlags flags) {
    const SDL_DisplayID primary = SDL_GetPrimaryDisplay();
    SDL_DisplayID other = 0;
    int count = 0;
    if (SDL_DisplayID *list = SDL_GetDisplays(&count)) {
        for (int i = 0; i < count && !other; ++i)
            if (list[i] != primary) other = list[i];
        SDL_free(list);
    }
    if (!primary || !other) {
        SDL_SetError("M2_TEST_DISPLAY: no secondary display");
        return nullptr;
    }
    SDL_Rect area{};
    if (!SDL_GetDisplayUsableBounds(other, &area)) return nullptr;
    if (!(flags & SDL_WINDOW_FULLSCREEN) && (w > area.w || h + 40 > area.h)) {
        SDL_SetError("M2_TEST_DISPLAY: %dx%d does not fit the secondary display (%dx%d)", w, h, area.w, area.h);
        return nullptr;
    }
    SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
    SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_RAISED, "0");
    const SDL_PropertiesID props = SDL_CreateProperties();
    if (!props) return nullptr;
    SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, title);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER, Sint64(SDL_WINDOWPOS_CENTERED_DISPLAY(other)));
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, Sint64(SDL_WINDOWPOS_CENTERED_DISPLAY(other)));
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, w);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, h);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER, Sint64(flags | SDL_WINDOW_NOT_FOCUSABLE));
    SDL_Window *window = SDL_CreateWindowWithProperties(props);
    SDL_DestroyProperties(props);
    return window;
}

} // namespace app
