// Optional Windows hardware smoke test. Never show, focus or fullscreen a window.
#include "app/panorama.h"
#include <cstdio>
#include <SDL3/SDL_main.h>
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static bool check(bool ok, const char *what) {
    if (!ok) std::fprintf(stderr, "FAIL %s (%s)\n", what, SDL_GetError());
    return ok;
}

int main(int argc, char **) {
    (void)argc;
    using namespace app::panorama;
    if (!check(SDL_Init(SDL_INIT_VIDEO), "SDL video")) return 1;
    configure_styles();
    auto *win = SDL_CreateWindow("Daytona window test", 960, 540,
        SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!check(win != nullptr, "hidden window")) return 1;
    auto hwnd = static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(win),
        SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    if (!check(hwnd != nullptr, "native window handle")) return 1;
    app::Config cfg;
    bool ok = check(SDL_SetWindowHitTest(win, drag, nullptr), "drag handler");
    auto bounds = [&]() {
        SDL_Rect r{};
        SDL_GetWindowPosition(win, &r.x, &r.y);
        SDL_GetWindowSizeInPixels(win, &r.w, &r.h);
        return r;
    };
    for (int i : {0, 1, 2, 3}) {
        const int width = i ? i * 3840 : 960;
        const int height = i ? 2160 : 540;
        ok &= check(resize(win, {50, 65, width, height}), "set client area");
        SDL_Rect initial = bounds();
        for (bool hide : {true, false}) {
            ok &= check(hotkey(win, cfg, SDL_KMOD_CTRL), "Ctrl+F11");
            const auto flags = SDL_GetWindowFlags(win);
            const auto now = bounds();
            auto style = GetWindowLongPtrW(hwnd, GWL_STYLE);
            ok &= check(hide ? !(style & (WS_CAPTION | WS_THICKFRAME)) : (style & WS_CAPTION) == WS_CAPTION,
                        "native frame");
            RECT outer{}, client{};
            GetWindowRect(hwnd, &outer);
            GetClientRect(hwnd, &client);
            POINT pos{0, 0};
            ClientToScreen(hwnd, &pos);
            ok &= check(client.right == width && client.bottom == height && pos.x == 50 && pos.y == 65,
                "native client size and position");
            if (hide) ok &= check(outer.right - outer.left == width && outer.bottom - outer.top == height,
                                "no residual Windows border");
            ok &= check(initial.x == now.x && initial.y == now.y && now.w == width && now.h == height, "fixed client area");
            ok &= check(cfg.window_borderless == hide && bool(flags & SDL_WINDOW_BORDERLESS) == hide, "frame style");
            ok &= check(!cfg.fullscreen && !(flags & SDL_WINDOW_FULLSCREEN) && (flags & SDL_WINDOW_HIDDEN), "still windowed and hidden");
            std::printf("%d x %d at %d,%d borderless=%d fullscreen=%d\n", now.w, now.h, now.x, now.y,
                int(bool(flags & SDL_WINDOW_BORDERLESS)), int(bool(flags & SDL_WINDOW_FULLSCREEN)));
        }
    }
    SDL_Rect available_span{};
    if (!available(win, 3, available_span)) {
        const auto old = bounds();
        ok &= check(!preset(win, cfg, 3), "oversize desktop refused");
        const auto after = bounds();
        ok &= check(SDL_RectsEqual(&old, &after) && cfg.window_4k == 0, "no partial placement");
    }
    cfg.window_4k = 3;
    cfg.aspect = "48:9";
    ok &= check(frame(win, cfg, true) && hotkey(win, cfg, SDL_KMOD_CTRL | SDL_KMOD_SHIFT), "recovery");
    auto small = bounds();
    ok &= check(!cfg.window_borderless && cfg.window_4k == 0 && !cfg.fullscreen && cfg.aspect.empty() &&
                small.w <= 1440 && small.h <= 810, "normal window");
    std::printf("Reset %dx%d, framed=%d\n", small.w, small.h, !cfg.window_borderless);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return ok ? 0 : 1;
}
