#include "fake_cars.h"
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
        // Language changes invalidate the atlas. Normally the renderer uploads it here.
        ImGuiIO &io = ImGui::GetIO();
        if (!io.Fonts->IsBuilt()) {
            unsigned char *pixels = nullptr;
            int width = 0, height = 0;
            io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
            require(pixels && width > 0 && height > 0, "font atlas refresh failed");
        }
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
        if (home) for (auto label : {"###play", "Reprendre", "Retour", "##gearbox", "##daynight", "##race", "##solo-course",
                                     "Multijoueur", "Réglages", "Quitter", "Nouvelle course", "Volants", "##local-players", "##playlist-mode", "##music-folder", "##race-music", "##update"})
            if (home->GetID(label) == ImGui::GetCurrentContext()->NavId) return label;
        const auto &g = *ImGui::GetCurrentContext();
        if (home && ImHashStr("##language", 0, home->GetID("language")) == g.NavId) return "##language";
        if (!g.OpenPopupStack.empty() && g.OpenPopupStack.back().Window) // the languages' list
            for (const auto &l : app::i18n::languages())
                if (g.OpenPopupStack.back().Window->GetID(l.code) == g.NavId) return l.code;
        return "(none)";
    }
};

int main(int argc, char **argv) try {
    const bool deck=argc==2 && std::string_view(argv[1])=="--deck";
    require(SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE), "cannot select SDL dummy video");
    require(SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"), "cannot allow background test events");
    require(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD), SDL_GetError());
    auto *window = SDL_CreateWindow("Home input test", 1280, deck ? 800 : 720, SDL_WINDOW_HIDDEN);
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
#ifdef _WIN32
    if (!deck) {
        Screen g(window,nullptr);
        app::HomeMenu::Quick quick;
        quick.smooth=&g.config.interpolate;
        quick.native_level=&g.config.native_vibrance;
        quick.applied_level=0;
        g.menu.set_quick(quick);
        for(int i=0;i<4;++i)g.frame();
        auto click=[&](float x,float y) {
            auto &io=ImGui::GetIO();
            io.AddMousePosEvent(x,y);
            g.frame(); g.frame();
            io.AddMouseButtonEvent(0,true);g.frame();
            io.AddMousePosEvent(x,y);io.AddMouseButtonEvent(0,false);
            const auto result=g.frame();
            g.frame();
            return result;
        };
        for(int mode: {0,1,2}) {
            g.config.magpie_mode=mode;
            g.config.hdr10=mode==1;
            g.config.native_vibrance=0;
            require(click(1040,515)==app::HomeMenu::Stay && g.menu.quick_changed(),"native preset unavailable");
            require(g.config.native_vibrance==60 && g.config.hdr10==(mode==1) && g.config.magpie_mode==mode,
                    "native preset changed another effect");
            require(click(1040,515)==app::HomeMenu::Stay && g.config.native_vibrance==60,"native preset stacked");
            g.menu.quick_changed();
            g.config.native_vibrance=85;
            require(click(1177,515)==app::HomeMenu::AdjustGrade && !g.menu.quick_changed() && g.config.native_vibrance==85,
                    "adjust must only open the native slider");
        }
        quick.applied_level=-1;
        g.menu.set_quick(quick);
        require(click(1040,515)==app::HomeMenu::Stay && g.config.native_vibrance==85,"unavailable preset");
        quick.applied_level=0;g.menu.set_quick(quick);
        g.loading=true;
        require(click(1040,515)==app::HomeMenu::Stay && g.config.native_vibrance==85,"preset during loading");
        std::puts("home grade preset, no stacking, adjust, modes, disabled and loading passed");
    }
    if (argc==2 && std::string_view(argv[1])=="--garage") {
        Screen g(window,nullptr);
        g.config.renderer="hardware";
        for(int i=0;i<4;++i)g.frame();
        const auto layout=g.menu.layout();
        auto click=[&](float x,float y){
            auto &io=ImGui::GetIO();
            io.AddMousePosEvent(x,y);
            for(int i=0;i<2;i++)g.frame();
            for(bool b : {true,false}){
                io.AddMousePosEvent(x,y);
                io.AddMouseButtonEvent(0,b);
                require(g.frame()==app::HomeMenu::Stay,"unexpected action");
            }
            g.frame();
        };
        click(381,565);
        require(g.menu.garage_open(),"missing entry on home");
        click(535,165);click(598,568);
        require(g.config.garage_car==0,"saved on hover");
        click(850,650);
        require(g.config.garage_car==5 && !g.menu.garage_open() && g.menu.quick_changed(),"green choice not saved");
        click(381,565);click(907,165);click(466,570);click(370,650);
        require(g.config.garage_car==5 && !g.menu.garage_open(),"cancel changed choice");
        click(381,565);click(907,165);click(466,570);click(850,650);
        require(g.config.garage_car==12 && g.menu.quick_changed(),"Dreamcast choice not saved");
        click(381,565);click(743,165);click(725,570);click(850,650);
        require(g.config.garage_car==21 && g.menu.quick_changed(),"Championship Magic not saved");
        click(381,565);click(1000,570);click(850,650);
        require(g.config.garage_car==24 && g.menu.quick_changed(),"Championship Super Car not saved");
        click(381,565);click(366,165);click(850,650);
        require(g.config.garage_car==0 && g.menu.quick_changed(),"original not restored");
        require(g.menu.layout()==layout,"garage changed track");
        std::puts("garage: home, Saturn green, cancel, Dreamcast, Magic, Super Car, Arcade and same track passed");
    }
#endif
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
        // the music comes last: the arrows go through the circuit's, the
        // player's list and the studio's tracks, and back
        for (int i = 0; i < 12 && std::string_view(screen.focus()) != "##race-music"; ++i)
            expect_move(SDL_SCANCODE_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        require(std::string_view(screen.focus()) == "##race-music", "cannot focus the music selector");
        require(screen.press(SDL_SCANCODE_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT) == app::HomeMenu::MusicChanged &&
                screen.config.player.enabled && !screen.original_track, "right did not choose the playlist");
        require(confirm() == app::HomeMenu::MusicChanged && !screen.config.player.enabled && screen.original_track == 1,
                "a press did not choose the studio's first track");
        for (int i = 0; i < 2; ++i)
            require(screen.press(SDL_SCANCODE_LEFT, SDL_GAMEPAD_BUTTON_DPAD_LEFT) == app::HomeMenu::MusicChanged, "left did not go back");
        require(!screen.config.player.enabled && !screen.original_track, "the circuit's music did not come back");
        require(std::string_view(screen.focus()) == "##race-music", "changing the music moved the focus");
#endif
        // The language, in the band above everything: found without reading a word.
        const auto language = [&] { return screen.menu.language_changed(); };
        for (int i = 0; i < 14 && std::string_view(screen.focus()) != "##language"; ++i)
            expect_move(SDL_SCANCODE_UP, SDL_GAMEPAD_BUTTON_DPAD_UP);
        if (std::string_view(screen.focus()) != "##language") expect_move(SDL_SCANCODE_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
        require(std::string_view(screen.focus()) == "##language", "cannot focus the language");
        require(confirm() == app::HomeMenu::Stay && !language(), "opening the languages changed one");
        require(std::string_view(screen.focus()) == "fr", "the list does not start on the language in use");
        expect_move(SDL_SCANCODE_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
        require(confirm() == app::HomeMenu::Stay && language() && app::i18n::current() == "en", "English was not chosen");
        app::i18n::set("fr");
        require(std::string_view(screen.focus()) == "##language", "choosing a language lost the focus");
        for (int i = 0; i < 14 && std::string_view(screen.focus()) != "###play" && std::string_view(screen.focus()) != "Multijoueur"; ++i)
            expect_move(SDL_SCANCODE_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        // the gearbox is one switch now: focus it, a press turns Automatic into Manual
        // (the day or night switch is on its right, above Multiplayer)
        for (int i = 0; i < 12 && std::string_view(screen.focus()) != "##gearbox"; ++i) {
            if (std::string_view(screen.focus()) == "##daynight") {
                require(confirm() == app::HomeMenu::Night, "the switch does not ask for the night");
                expect_move(SDL_SCANCODE_LEFT, SDL_GAMEPAD_BUTTON_DPAD_LEFT);
            } else expect_move(SDL_SCANCODE_UP, SDL_GAMEPAD_BUTTON_DPAD_UP);
        }
        require(std::string_view(screen.focus()) == "##gearbox", "cannot focus the gearbox switch");
        require(confirm() == app::HomeMenu::Stay && screen.menu.request().transmission == rt::RaceTransmission::Manual,
                "Manual choice not applied");
        for (int i = 0; i < 4 && std::string_view(screen.focus()) != "###play"; ++i)
            expect_move(SDL_SCANCODE_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        require(std::string_view(screen.focus()) == "###play", "cannot return to Play");
        expect_move(SDL_SCANCODE_UP, SDL_GAMEPAD_BUTTON_DPAD_UP); // the course is right above Play
        // Left and right change it, and stay on it.
        auto pick = [&](unsigned index) {
            require(std::string_view(screen.focus()) == "##solo-course", "cannot focus the course");
            for (int i = 0; i < 20 && screen.menu.layout() != index; ++i) {
                const auto from = screen.menu.layout();
                if (from < index) expect_move(SDL_SCANCODE_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
                else expect_move(SDL_SCANCODE_LEFT, SDL_GAMEPAD_BUTTON_DPAD_LEFT);
                require(screen.menu.layout() == (from < index ? from + 1 : from - 1), "one press is not one course");
            }
            require(screen.menu.layout() == index, "course selection failed");
            require(std::string_view(screen.focus()) == "##solo-course", "changing the course moved the focus");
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
        expect_move(SDL_SCANCODE_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        require(confirm() == app::HomeMenu::Play, "Expert Manual did not request Play");
        // the number of local players, at the top right: each press, one more
        auto go = [&](const char *target, SDL_Scancode key, SDL_GamepadButton button) {
            for (int i = 0; i < 12 && std::string_view(screen.focus()) != target; ++i) expect_move(key, button);
            require(std::string_view(screen.focus()) == target, target);
        };
        go("##race", SDL_SCANCODE_UP, SDL_GAMEPAD_BUTTON_DPAD_UP);
        go("##local-players", SDL_SCANCODE_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
        for (int count : {2, 3})
            require(confirm() == app::HomeMenu::Stay && screen.menu.local_players() == count, "player count did not advance once");
        go("Multijoueur", SDL_SCANCODE_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN); // the right column
        go("###play", SDL_SCANCODE_LEFT, SDL_GAMEPAD_BUTTON_DPAD_LEFT);
        require(confirm() == app::HomeMenu::DualScreen, "Play did not request the selected local race");
        go("##race", SDL_SCANCODE_UP, SDL_GAMEPAD_BUTTON_DPAD_UP);
        go("##local-players", SDL_SCANCODE_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
        require(confirm() == app::HomeMenu::Stay && screen.menu.local_players() == 1, "solo choice missing");
        go("Multijoueur", SDL_SCANCODE_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN); // the right column
        go("###play", SDL_SCANCODE_LEFT, SDL_GAMEPAD_BUTTON_DPAD_LEFT);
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
    {   // The updates, in the white band: reached from the languages, before and after a race.
        Screen screen(window, nullptr);
        for (bool race : {false, true}) {
            screen.has_race = race;
            for (int i = 0; i < 3; ++i) screen.frame();
            auto *home = ImGui::FindWindowByName("Daytona accueil");
            ImGui::GetCurrentContext()->NavWindow = home;
            ImGui::SetNavID(ImHashStr("##language", 0, home->GetID("language")), ImGuiNavLayer_Main, 0, {});
            ImGui::SetNavCursorVisible(true);
            screen.frame(), screen.frame();
            screen.press(SDL_SCANCODE_LEFT, SDL_GAMEPAD_BUTTON_DPAD_LEFT);
            require(std::string_view(screen.focus()) == "##update", "the updates are not beside the languages");
            screen.menu.set_update("", true); // a search is running
            require(screen.press(SDL_SCANCODE_RETURN, SDL_GAMEPAD_BUTTON_SOUTH) == app::HomeMenu::Stay, "a second search was started");
            screen.menu.set_update("", false);
            require(screen.press(SDL_SCANCODE_RETURN, SDL_GAMEPAD_BUTTON_SOUTH) == app::HomeMenu::Update, "the updates' button does nothing");
        }
    }
    {   // The picture at the right follows the choice aimed at last, at once.
        using Scene = app::HomeMenu::Scene;
        Screen screen(window, nullptr);
        const FakeCars fake;
        screen.menu.set_cars(app::read_car_model(fake.source(), fake.mem()));
        app::CourseMap map;
        for (int i = 0; i < 40; ++i) map.line.push_back({std::cos(i * .157f) * 50, 0, std::sin(i * .157f) * 30});
        map.width = 8;
        for (unsigned i = 0; i < app::courses::count; ++i) screen.menu.set_course_map(i, map);
        screen.menu.set_live(true);
        auto &io = ImGui::GetIO();
        const auto step = [&](int count = 2) { while (count--) screen.frame(); };
        const auto point = [&](const char *id) {
            step(3);
            const float s = std::min(io.DisplaySize.x / 1920, io.DisplaySize.y / 1080);
            const bool gears = std::string_view(id) == "##gearbox";
            io.AddMousePosEvent(200 * s, (gears ? 418 : 590) * s);
            step(3);
        };
        const auto focus = [&](const char *id) {
            auto *home = ImGui::FindWindowByName("Daytona accueil");
            ImGui::GetCurrentContext()->NavWindow = home;
            ImGui::SetNavID(home->GetID(id), ImGuiNavLayer_Main, 0, {});
            ImGui::SetNavCursorVisible(true);
            step(3);
        };
        step(4);
        point("##gearbox");
        require(screen.menu.scene() == Scene::Cars, "the gearbox does not show the cars");
        io.AddMouseButtonEvent(0, true), step(), io.AddMouseButtonEvent(0, false), step();
        require(screen.menu.request().transmission == rt::RaceTransmission::Manual, "the gearbox was not changed");
        point("##solo-course");
        require(screen.menu.scene() == Scene::Course, "the circuit waits for the cars");
        focus("##local-players");
        require(screen.menu.scene() == Scene::Players, "the players' choice shows no picture");
        point("##gearbox");
        require(screen.menu.scene() == Scene::Cars, "the cars wait for the circuit");
        focus("##solo-course"); // the mouse stays on the gearbox
        require(screen.menu.scene() == Scene::Course, "the keys do not take over from the mouse");
        step(200);
        require(screen.menu.scene() == Scene::Course, "a still mouse took over again");
        focus("##gearbox");
        require(screen.menu.scene() == Scene::Cars, "the keys do not bring the cars back");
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
