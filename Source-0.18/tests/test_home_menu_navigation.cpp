#include "app/home_menu.h"
#include "app/config.h"
#include "app/i18n.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "backends/imgui_impl_sdl3.h"
#include <SDL3/SDL.h>
#include <cstdio>
#include <initializer_list>
#include <stdexcept>
#include <string_view>

void require(bool ok, const char *message) {
    if (!ok) throw std::runtime_error(message);
}

struct Screen {
    app::HomeMenu menu;
    app::Config config;
    SDL_Window *window;
    SDL_Gamepad *pad;
    bool has_race = false;
    bool loading = false;
    bool shown = true;
    int original_track = 0;

    Screen(SDL_Window *surface, SDL_Gamepad *gamepad) : window(surface), pad(gamepad) {
        ImGui::CreateContext();
        auto &io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
        require(ImGui_ImplSDL3_InitForOther(window), "ImGui SDL setup failed");
        ImGui_ImplSDL3_SetGamepadMode(ImGui_ImplSDL3_GamepadMode_Manual, pad ? &pad : nullptr, pad ? 1 : 0);
        menu.init();
        unsigned char *pixels = nullptr;
        int width = 0, height = 0;
        io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
        require(pixels && width > 0 && height > 0, "font atlas is missing");
    }
    ~Screen() { ImGui_ImplSDL3_Shutdown(); ImGui::DestroyContext(); }

    app::HomeMenu::Action frame() {
        SDL_Event event;
        while (SDL_PollEvent(&event)) ImGui_ImplSDL3_ProcessEvent(&event);
        ImGui_ImplSDL3_NewFrame();
        ImGui::GetIO().DeltaTime = 1.f / 60.f;
        ImGui::NewFrame();
        const auto result = shown ? menu.draw(has_race, loading, false, nullptr, 1.f, {}, 0, original_track, 2, &config) : app::HomeMenu::Stay;
        ImGui::Render();
        return result;
    }
    app::HomeMenu::Action press(SDL_Scancode key, SDL_GamepadButton button) {
        app::HomeMenu::Action action = app::HomeMenu::Stay;
        for (bool down : {true, false}) {
            if (pad) {
                require(SDL_SetJoystickVirtualButton(SDL_GetGamepadJoystick(pad), button, down), "virtual button failed");
                SDL_UpdateJoysticks();
            } else {
                SDL_Event event{};
                event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
                event.key.windowID = SDL_GetWindowID(window);
                event.key.scancode = key;
                event.key.key = SDL_GetKeyFromScancode(key, SDL_KMOD_NONE, false);
                event.key.down = down;
                require(ImGui_ImplSDL3_ProcessEvent(&event), "keyboard event was not handled");
            }
            const auto result = frame();
            if (result != app::HomeMenu::Stay) {
                require(action == app::HomeMenu::Stay, "a single press produced two actions");
                action = result;
            }
        }
        require(frame() == app::HomeMenu::Stay, "released input repeated an action");
        return action;
    }
    const char *focus() const {
        auto *home = ImGui::FindWindowByName("Daytona accueil");
        if (home) for (auto label : {"###play", "Reprendre", "Retour", "##gearbox", "##daynight", "01", "02", "03", "##solo-course",
                                     "Multijoueur", "Réglages", "Quitter", "Nouvelle course", "##local-players", "##playlist-mode", "##music-folder", "##race-music"})
            if (home->GetID(label) == ImGui::GetCurrentContext()->NavId) return label;
        return "(none)";
    }
};

int main() try {
    require(SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE), "cannot select SDL dummy video");
    require(SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"), "cannot allow background test events");
    require(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD), SDL_GetError());
    auto *window = SDL_CreateWindow("Home input test", 1280, 720, SDL_WINDOW_HIDDEN);
    require(window, SDL_GetError());
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.name = "Home input virtual pad";
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    const auto id = SDL_AttachVirtualJoystick(&desc);
    require(id, SDL_GetError());
    auto *pad = SDL_OpenGamepad(id);
    require(pad, SDL_GetError());
    for (SDL_Gamepad *input : {static_cast<SDL_Gamepad *>(nullptr), pad}) {
        Screen screen(window, input);
        for (int i = 0; i < 3; ++i) screen.frame();
        auto expect_move = [&](SDL_Scancode key, SDL_GamepadButton button) {
            require(screen.press(key, button) == app::HomeMenu::Stay, "navigation launched an action");
        };
        auto confirm = [&]() { return screen.press(SDL_SCANCODE_RETURN, SDL_GAMEPAD_BUTTON_SOUTH); };
        require(std::string_view(screen.focus()) == "###play", "home default action is not Play");
        // multiplayer is right beside Play, and opens its own page
        expect_move(SDL_SCANCODE_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
        require(std::string_view(screen.focus()) == "Multijoueur", "multiplayer is not beside Play");
        require(confirm() == app::HomeMenu::Multiplayer, "multiplayer did not open");
#ifdef _WIN32
        // the music comes last
        for (int i = 0; i < 12 && std::string_view(screen.focus()) != "##playlist-mode"; ++i)
            expect_move(SDL_SCANCODE_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        require(std::string_view(screen.focus())=="##playlist-mode","cannot focus the cassette mode switch");
        for (auto expected : {app::MusicMode::One,app::MusicMode::Shuffle,app::MusicMode::All}) {
            require(confirm()==app::HomeMenu::MusicChanged && screen.config.player.mode==expected,
                    "cassette mode did not advance once");
            require(!screen.config.player.enabled && !screen.original_track,"mode changed music source");
        }
        expect_move(SDL_SCANCODE_UP, SDL_GAMEPAD_BUTTON_DPAD_UP);
        if (std::string_view(screen.focus())=="##music-folder")
            expect_move(SDL_SCANCODE_LEFT, SDL_GAMEPAD_BUTTON_DPAD_LEFT);
        require(std::string_view(screen.focus())=="##race-music", "cannot focus the music selector");
#endif
        // the gearbox is one switch now: focus it, a press turns Automatic into Manual
        for (int i = 0; i < 12 && std::string_view(screen.focus()) != "##gearbox"; ++i)
            expect_move(SDL_SCANCODE_UP, SDL_GAMEPAD_BUTTON_DPAD_UP);
        require(std::string_view(screen.focus()) == "##gearbox", "cannot focus the gearbox switch");
        require(confirm() == app::HomeMenu::Stay && screen.menu.request().transmission == rt::RaceTransmission::Manual,
                "Manual choice not applied");
        for (int i = 0; i < 4 && std::string_view(screen.focus()) != "###play"; ++i)
            expect_move(SDL_SCANCODE_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        require(std::string_view(screen.focus()) == "###play", "cannot return to Play");
        expect_move(SDL_SCANCODE_UP, SDL_GAMEPAD_BUTTON_DPAD_UP); // the course is right above Play
#ifdef M2_EXTRA_COURSES
        auto pick = [&](unsigned index) {
            require(std::string_view(screen.focus()) == "##solo-course", "cannot focus course list");
            const auto from = screen.menu.layout();
            require(confirm() == app::HomeMenu::Stay, "opening list started a game");
            for (auto n = from; n < index; ++n) expect_move(SDL_SCANCODE_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
            for (auto n = from; n > index; --n) expect_move(SDL_SCANCODE_UP, SDL_GAMEPAD_BUTTON_DPAD_UP);
            require(confirm() == app::HomeMenu::Stay && screen.menu.layout() == index, "course selection failed");
            require(unsigned(screen.menu.request().course) == (index < 3 ? index : 0), "invalid arcade slot");
            require(screen.menu.request().transmission == rt::RaceTransmission::Manual, "lost gearbox");
        };
        for (unsigned i = 1; i < app::courses::count; ++i) {
            pick(i);
            expect_move(SDL_SCANCODE_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
            require(confirm() == app::HomeMenu::Play && screen.menu.layout() == i, "wrong Play layout");
            expect_move(SDL_SCANCODE_UP, SDL_GAMEPAD_BUTTON_DPAD_UP);
        }
        pick(2);
#else
        for (int i = 0; i < 2 && std::string_view(screen.focus()) != "03"; ++i)
            expect_move(SDL_SCANCODE_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
        require(std::string_view(screen.focus()) == "03", "cannot focus Expert");
        require(confirm() == app::HomeMenu::Stay && screen.menu.request().course == rt::RaceCourse::Expert,
                "Expert choice not applied");
#endif
        expect_move(SDL_SCANCODE_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
#ifndef M2_EXTRA_COURSES
        // "03" is on the right: what is below it is Multiplayer, Play is beside
        require(std::string_view(screen.focus()) == "Multijoueur", "multiplayer is not below Expert");
        expect_move(SDL_SCANCODE_LEFT, SDL_GAMEPAD_BUTTON_DPAD_LEFT);
#endif
        require(confirm() == app::HomeMenu::Play, "Expert Manual did not request Play");
#ifdef _WIN32
        for (int i = 0; i < 12 && std::string_view(screen.focus()) != "##local-players"; ++i)
            expect_move(SDL_SCANCODE_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        require(std::string_view(screen.focus()) == "##local-players", "cannot focus local player count");
        require(confirm() == app::HomeMenu::Stay, "player count opened a race");
        expect_move(SDL_SCANCODE_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        expect_move(SDL_SCANCODE_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        require(confirm() == app::HomeMenu::Stay && screen.menu.local_players() == 3, "three-player choice missing");
        for (int i = 0; i < 12 && std::string_view(screen.focus()) != "###play"; ++i)
            expect_move(SDL_SCANCODE_UP, SDL_GAMEPAD_BUTTON_DPAD_UP);
        require(confirm() == app::HomeMenu::DualScreen, "Play did not request the selected local race");
        for (int i = 0; i < 12 && std::string_view(screen.focus()) != "##local-players"; ++i)
            expect_move(SDL_SCANCODE_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        require(confirm() == app::HomeMenu::Stay, "count could not be reopened");
        expect_move(SDL_SCANCODE_UP, SDL_GAMEPAD_BUTTON_DPAD_UP);
        expect_move(SDL_SCANCODE_UP, SDL_GAMEPAD_BUTTON_DPAD_UP);
        require(confirm() == app::HomeMenu::Stay && screen.menu.local_players() == 1, "solo choice missing");
#endif
        screen.loading = true;
        for (int i = 0; i < 3; ++i) screen.frame();
        require(confirm() == app::HomeMenu::Cancel, "default loading action did not cancel");
        screen.loading = false;
        for (int i = 0; i < 3; ++i) screen.frame();
        require(screen.menu.request().course == rt::RaceCourse::Expert &&
                screen.menu.request().transmission == rt::RaceTransmission::Manual,
                "cancel lost the selected race");
        require(confirm() == app::HomeMenu::Play, "play did not recover after cancelling load");
        screen.shown = false;
        for (int i = 0; i < 8; ++i) screen.frame();
        // A direct launch or a mouse selection can leave the nav cursor hidden.
        ImGui::SetNavCursorVisible(false);
        screen.has_race = true;
        screen.shown = true;
        for (int i = 0; i < 3; ++i) screen.frame();
        require(confirm() == app::HomeMenu::Resume, "default paused action did not resume");
        std::printf("%s: Expert Manual, cancel, play and resume passed\n", input ? "gamepad" : "keyboard");

    }
    // A finished race returns to Ready after the loading screen was hidden.
    // Having keyboard focus alone does not make the primary button activatable.
    for (SDL_Gamepad *input : {static_cast<SDL_Gamepad *>(nullptr), pad}) {
        for (unsigned layout : {0u, 6u}) {
            if (layout >= app::courses::count) continue;
            Screen screen(window, input);
            screen.menu.select(screen.menu.request(), layout);
            screen.loading = true;
            for (int i = 0; i < 3; ++i) screen.frame();
            screen.shown = screen.loading = false;
            for (int i = 0; i < 8; ++i) screen.frame();
            ImGui::SetNavCursorVisible(false);
            screen.shown = true;
            for (int i = 0; i < 3; ++i)
                require(screen.frame() == app::HomeMenu::Stay, "return from race started a new race");
            require(std::string_view(screen.focus()) == "###play", "return from race lost Play focus");
            require(screen.press(SDL_SCANCODE_RETURN, SDL_GAMEPAD_BUTTON_SOUTH) == app::HomeMenu::Play,
                    "cannot play again after returning from a race");
            require(screen.menu.layout() == layout, "restart changed the selected track");
            std::printf("%s: return to Play on layout %u passed\n", input ? "gamepad" : "keyboard", layout + 1);
        }
    }
    {
        Screen screen(window, nullptr);
        screen.config.player.enabled = true;
        screen.config.player.mode = app::MusicMode::Shuffle;
        for (const auto &language : app::i18n::languages()) {
            app::i18n::set(language.code);
            require(screen.frame() == app::HomeMenu::Stay, "language change triggered an action");
            require(screen.config.player.enabled && screen.config.player.mode == app::MusicMode::Shuffle,
                    "language change reset the playlist");
        }
    }
    SDL_CloseGamepad(pad);
    SDL_DetachVirtualJoystick(id);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
} catch (const std::exception &error) {
    std::fprintf(stderr,"%s\n",error.what());
    return 1;
}
