#pragma once
#include "app/arcade_style.h"
#include "app/i18n.h"
#include <SDL3/SDL.h>
#include <process.h>
#include <string>

// The NVIDIA App controls its own per-game filter. Do not save its status
// in launcher.ini, install a driver profile, or use the legacy NGX pass.
namespace app::nvfilter {
enum Result : int {
    Unknown = 0, On = 40, Off, Absent, Focus, Unsupported, Refused, Uncertain, Untrusted
};
struct Control {
    SDL_Process *child = nullptr;
    int observed = Unknown;
    int last_frame = -2;
    bool focused = false;
    Uint64 started = 0;

    void poll() {
        if (!child) return;
        int code = 0;
        if (!SDL_WaitProcess(child, false, &code)) {
            if (SDL_GetTicks() - started < 22000) return;
            SDL_KillProcess(child, true);
            code = Uncertain;
        }
        SDL_DestroyProcess(child);
        child = nullptr;
        observed = code >= On && code <= Untrusted ? code : Uncertain;
    }

    void run(const char *op) {
        if (child) return;
        const std::string pid = std::to_string(_getpid());
        const char *args[] = {M2_NVAPP_PYTHON, "-I", "-B", M2_NVAPP_SCRIPT, op, pid.c_str(), nullptr};
        child = SDL_CreateProcess(args, false);
        observed = child ? Unknown : Uncertain;
        started = SDL_GetTicks();
    }
    bool known() const { return observed == On || observed == Off; }
};
inline Control ui;

inline const char *notice(int code) {
    switch (code) {
    case On: return TX("Actif · Intensité et saturation dans NVIDIA App avec Alt + F3.");
    case Off: return TX("Désactivé · Activez ce filtre pour Daytona uniquement.");
    case Absent: return TX("Commande NVIDIA App absente. Essayez Alt + F3 en jeu.");
    case Focus: return TX("Daytona doit être reconnu au premier plan. Réessayez en pause.");
    case Unsupported: return TX("Commande indisponible. Vérifiez les filtres NVIDIA avec Alt + F3.");
    case Refused: return TX("Accès refusé par NVIDIA. Aucun nouvel essai automatique.");
    case Uncertain: return TX("État non confirmé. Vérifiez le filtre avec Alt + F3.");
    case Untrusted: return TX("Signature NVIDIA non vérifiée. Commande bloquée.");
    default: return TX("Vérification auprès de NVIDIA App…");
    }
}

inline void draw(SDL_Window *window) {
    const int frame = ImGui::GetFrameCount();
    const bool focused = SDL_GetKeyboardFocus() == window && window;
    const bool entering = ui.last_frame + 1 != frame || (!ui.focused && focused);
    ui.last_frame = frame;
    ui.focused = focused;
    ui.poll();
    const bool visible = window && !(SDL_GetWindowFlags(window) & SDL_WINDOW_HIDDEN);
    if (!visible && !ui.child) ui.observed = Focus;
    if (visible && entering && !ui.child && ui.observed != Refused && ui.observed != Untrusted)
        ui.run("status");
    const bool can_change = ui.known() && focused && !ui.child;
#ifdef M2_NVAPP_TEST_BUILD
    if (std::getenv("LAB_NV_READ_ONLY")) ImGui::BeginDisabled();
#endif
    if (ui.known()) {
        ImGui::BeginDisabled(!can_change);
        bool on = ui.observed == On;
        const bool clicked = arcade::Checkbox(TX("Éclat dynamique RTX"), &on);
        ImGui::EndDisabled();
        if (can_change && clicked) ui.run(on ? "on" : "off");
    } else {
        // An unverified state must never look like a confirmed OFF switch.
        ImGui::BeginDisabled();
        arcade::row(TX("Éclat dynamique RTX"), 0);
        ImGui::EndDisabled();
    }
    arcade::explain("%s", notice(ui.observed));
    const bool can_read = !ui.child && focused && ui.observed != Refused &&
                          ui.observed != Untrusted && ui.observed != Absent;
    ImGui::BeginDisabled(!can_read);
    if (arcade::Button(TX("Relire l’état du filtre NVIDIA")) && can_read) ui.run("status");
    ImGui::EndDisabled();
#ifdef M2_NVAPP_TEST_BUILD
    if (std::getenv("LAB_NV_READ_ONLY")) ImGui::EndDisabled();
#endif
}
} // namespace app::nvfilter
