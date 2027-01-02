// One flat panorama, one driver. Never change display modes to span monitors.
#pragma once
#include "app/config.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <charconv>
#include <string_view>
#include <vector>

namespace app::panorama {
inline bool parse_size(std::string_view arg, int &w, int &h) {
    int x = 0, y = 0;
    const auto end = arg.data() + arg.size();
    const auto a = std::from_chars(arg.data(), end, x);
    if (a.ec != std::errc{} || a.ptr == end || *a.ptr != 'x') return false;
    const auto b = std::from_chars(a.ptr + 1, end, y);
    // Keep old custom modes, including 8K, within the previous pixel budget.
    if (b.ec != std::errc{} || b.ptr != end || x < 496 || x > 11520 || y < 360 ||
        y > 4320 || int64_t(x) * y > 7680 * 4320) return false;
    w = x;
    h = y;
    return true;
}

#if defined(_WIN32) && !defined(M2_MOBILE)
inline void configure_styles() {
    // SDL on Windows may retain both WS_CAPTION and WS_THICKFRAME by default.
    SDL_SetHint("SDL_BORDERLESS_WINDOWED_STYLE", "0");
    SDL_SetHint("SDL_BORDERLESS_RESIZABLE_STYLE", "0");
}

inline constexpr const char *formats[] = {"", "16:9", "32:9", "48:9"};

// Cover a horizontal strip even with negative origins, mixed widths and
// vertically offset monitors. A bounding box alone would also accept gaps.
inline bool place(const std::vector<SDL_Rect> &screens, int panels, SDL_Rect &area) {
    if (panels < 1 || panels > 3) return false;
    for (const auto &start : screens) {
        for (const auto &top : screens) {
            if (top.y < start.y || top.y + 2160 > start.y + start.h) continue;
            int right = start.x;
            for (;;) {
                int next = right;
                for (const auto &r : screens)
                    if (r.x <= right && r.y <= top.y && top.y + 2160 <= r.y + r.h)
                        next = std::max(next, r.x + r.w);
                if (next == right) break;
                right = next;
                if (right - start.x >= panels * 3840) {
                    area = {start.x, top.y, panels * 3840, 2160};
                    return true;
                }
            }
        }
    }
    return false;
}

inline bool available(SDL_Window *window, int panels, SDL_Rect &area) {
    const auto preferred = SDL_GetDisplayForWindow(window);
    std::vector<SDL_Rect> screens;
    int count = 0;
    auto ids = SDL_GetDisplays(&count);
    if (!ids) return false;
    for (int i = 0; i < count; ++i) {
        SDL_Rect bounds{};
        if (SDL_GetDisplayBounds(ids[i], &bounds)) {
            if (ids[i] == preferred) screens.insert(screens.begin(), bounds);
            else screens.push_back(bounds);
        }
    }
    SDL_free(ids);
    return place(screens, panels, area);
}

inline bool normal(SDL_Window *window) {
    if (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) return false;
    if (SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED)
        return SDL_RestoreWindow(window) && SDL_SyncWindow(window);
    return true;
}

inline bool frame(SDL_Window *window, Config &cfg, bool hide) {
    if (!normal(window)) return false;
    // SDL's Windows backend keeps the client rectangle through STYLE changes.
    if (!SDL_SetWindowBordered(window, !hide)) return false;
    cfg.window_borderless = hide;
    return true;
}

inline SDL_HitTestResult SDLCALL drag(SDL_Window *win, const SDL_Point *, void *) {
    if ((SDL_GetWindowFlags(win) & (SDL_WINDOW_BORDERLESS | SDL_WINDOW_FULLSCREEN)) == SDL_WINDOW_BORDERLESS &&
        (SDL_GetModState() & SDL_KMOD_SHIFT)) return SDL_HITTEST_DRAGGABLE;
    return SDL_HITTEST_NORMAL;
}

inline bool resize(SDL_Window *window, const SDL_Rect &area) {
    if (!normal(window)) return false;
    int x, y, w, h;
    if (!SDL_GetWindowPosition(window, &x, &y) || !SDL_GetWindowSize(window, &w, &h)) return false;
    int px = 0, py = 0;
    if (SDL_SetWindowPosition(window, area.x, area.y) && SDL_SetWindowSize(window, area.w, area.h) &&
        SDL_SyncWindow(window) && SDL_GetWindowSizeInPixels(window, &px, &py) &&
        px == area.w && py == area.h) return true;
    SDL_SetWindowSize(window, w, h);
    SDL_SetWindowPosition(window, x, y);
    return false;
}

inline bool preset(SDL_Window *window, Config &cfg, int panels) {
    SDL_Rect area{};
    if (panels == 0) {
        if (!SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &area)) return false;
        int w = std::min(1440, std::max(496, area.w - 48));
        int h = std::min(810, std::max(360, area.h - 96));
        area = {area.x + (area.w - w) / 2, area.y + (area.h - h) / 2, w, h};
    } else if (!available(window, panels, area)) return false;
    if (!resize(window, area)) return false;
    cfg.window_4k = panels;
    return true;
}

// Recover even if a screen was unplugged while playing or the menu is off-screen.
inline bool reset(SDL_Window *window, Config &cfg) {
    if (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) {
        if (!SDL_SetWindowFullscreen(window, false) || !SDL_SyncWindow(window)) return false;
    }
    cfg.fullscreen = false;
    if (!frame(window, cfg, false) || !preset(window, cfg, 0)) return false;
    cfg.aspect.clear();
    return true;
}

inline bool hotkey(SDL_Window *window, Config &cfg, SDL_Keymod mod) {
    if ((mod & SDL_KMOD_CTRL) && (mod & SDL_KMOD_SHIFT)) return reset(window, cfg);
    if (mod & SDL_KMOD_CTRL) return frame(window, cfg, !(SDL_GetWindowFlags(window) & SDL_WINDOW_BORDERLESS));
    const bool enter = !(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN);
    if (!SDL_SetWindowFullscreen(window, enter)) return false;
    cfg.fullscreen = enter;
    return true;
}
#endif
} // namespace app::panorama
