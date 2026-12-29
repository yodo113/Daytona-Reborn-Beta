// Windows uses the local checker. Other systems show releases for their platform.
#pragma once
#include "app/i18n.h"
#include <SDL3/SDL.h>
#include <string>

namespace app {

inline SDL_Process *&update_checker() {
    static SDL_Process *process = nullptr;
    return process;
}

// The search is running, or its answer is still on the screen.
inline bool update_busy() {
    SDL_Process *&p = update_checker();
    if (p && SDL_WaitProcess(p, false, nullptr)) {
        SDL_DestroyProcess(p);
        p = nullptr;
    }
    return p != nullptr;
}

inline void check_for_updates(SDL_Window *window) {
    if (update_busy()) return;
#ifdef _WIN32
    if (const char *base = SDL_GetBasePath()) {
        const std::string exe = std::string(base) + "Daytona-CheckUpdate.exe";
        const char *args[] = {exe.c_str(), i18n::current().c_str(), nullptr};
        update_checker() = SDL_CreateProcess(args, false);
    }
    const bool started = update_checker() != nullptr;
#else
    constexpr const char *releases = "https://github.com/yodo113/Daytona-Reborn-Beta/releases";
#if defined(__APPLE__)
    const char *query = "?q=mac";
#elif defined(__linux__)
    const char *query = SDL_GetHintBoolean("DAYTONA_STEAMDECK", false) ? "?q=steamdeck" : "?q=linux";
#else
    const char *query = "";
#endif
    const bool started = SDL_OpenURL((std::string(releases) + query).c_str());
#endif
    if (!started)
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Daytona Reborn", TX("Impossible de lancer la recherche de mises à jour."), window);
}

} // namespace app
