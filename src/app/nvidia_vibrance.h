#pragma once
#include "app/arcade_style.h"
#include "app/i18n.h"
#include <SDL3/SDL.h>
#include <process.h>
#include <string>

// The NVIDIA App controls its own per-game filter. Do not save its status
// in launcher.ini or install a driver profile. The native Daytona
// grade has a separate preference and never writes to the NVIDIA App.
namespace app::nvfilter {
enum Result : int {
    Unknown = 0, On = 40, Off, Absent, Focus, Unsupported, Refused, Uncertain, Untrusted,
    Throttled, WaitBase = 10000 // scripts/nvidia_vibrance.py
};
// One explicit session-only confirmation is possible when the overlay
// cannot identify this process. Never override a positive or pending read.
constexpr bool can_confirm(int status) {
    return status == Focus || status == Unsupported || status == Uncertain || status == Throttled;
}
constexpr bool allow_local_color(int status, bool pending, bool confirmed=false) {
    return !pending && (status == Off || status == Absent || (confirmed && can_confirm(status)));
}
struct Control {
    SDL_Process *child = nullptr;
    int observed = Unknown;
    int last_frame = -2;
    Uint64 started = 0;
    Uint64 retry_at = 0;
    Uint64 refresh_at = 0;
    bool retry_pending = false;
    bool retry_used = false;
    bool entered = false;

    void result(int code, Uint64 now) {
        // Reserve one read after backoff. Never store or replay a write.
        retry_pending = false;
        retry_at = 0;
        refresh_at = now + 30000;
        if (code > WaitBase && code <= WaitBase + 86400) {
            observed = Throttled;
            retry_at = now + Uint64(code - WaitBase) * 1000;
            retry_pending = !retry_used;
            return;
        }
        observed = code >= On && code <= Untrusted ? code : Uncertain;
    }

    int remaining(Uint64 now) const {
        return now < retry_at ? int((retry_at - now + 999) / 1000) : 0;
    }

    bool readable(Uint64 now) const {
        return !child && !remaining(now) && observed != Untrusted && observed != Absent;
    }

    // A new process can be reported as unknown while the overlay attaches.
    // One more read is safe. Never infer Off, repeat writes or skip backoff.
    bool local_probe_pending() const {
        return !retry_used && (observed == Uncertain || observed == Focus);
    }
    bool retry_local_probe(Uint64 now) const {
        return local_probe_pending() && now >= started + 1500 && readable(now);
    }
    bool needs_focus_check(Uint64 now) const {
        // Startup overlays may briefly take focus. Don't discard a fresh
        // per-process result or query a different process during startup.
        return readable(now) && (!known() || now >= refresh_at);
    }

    bool should_read(int frame, bool active, Uint64 now) {
        // A window regaining focus is not a new visit to this settings tab.
        if (last_frame + 1 != frame && last_frame != frame) entered = true;
        last_frame = frame;
        if (!active) return false;
        const bool visit = entered;
        entered = false;
        if (!readable(now)) return false;
        if (retry_pending) return true;
        return visit && now >= refresh_at && observed != Refused && observed != Throttled;
    }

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
        result(code, SDL_GetTicks());
    }

    void run(const char *op, bool retry = false) {
        if (!readable(SDL_GetTicks())) return;
        retry_pending = false;
        retry_used = retry;
        const std::string pid = std::to_string(_getpid());
        const char *args[] = {M2_NVAPP_PYTHON, "-I", "-B", M2_NVAPP_SCRIPT, retry ? "status" : op, pid.c_str(), nullptr};
        child = SDL_CreateProcess(args, false);
        started = SDL_GetTicks();
        observed = Unknown;
        if (!child) result(Uncertain, started);
    }
    bool known() const { return observed == On || observed == Off; }
};
inline Control ui;
#ifdef M2_MAGPIE
// A read-only probe on entry and on returning from another window. Never enable
// a second layer over a known NVIDIA filter. Never persist a manual assertion.
inline bool local_confirmed=false;
inline bool local_allowed(bool requested) {
    static bool was_requested=false;
    const auto now=SDL_GetTicks();
    ui.poll();
    if (requested && !was_requested && ui.needs_focus_check(now))
        ui.run("status");
    else if (requested && ((ui.retry_pending && ui.readable(now)) ||
                           (!local_confirmed && ui.retry_local_probe(now))))
        ui.run("status",true);
    was_requested=requested;
    if (ui.observed==On || ui.observed==Untrusted || ui.observed==Refused) local_confirmed=false;
    return requested && allow_local_color(ui.observed, ui.child != nullptr, local_confirmed);
}
#endif

inline const char *notice(int code) {
    switch (code) {
    case On: return TX("Actif · Intensité et saturation dans NVIDIA App avec Alt + F3.");
    case Off: return TX("Désactivé · Activez ce filtre pour Daytona uniquement.");
    case Absent: return TX("Commande NVIDIA App absente. Essayez Alt + F3 en jeu.");
    case Focus: return TX("Daytona doit être reconnu au premier plan. Réessayez en pause.");
    case Unsupported: return TX("Commande indisponible. Vérifiez les filtres NVIDIA avec Alt + F3.");
    case Refused: return TX("Accès refusé par NVIDIA. Aucun nouvel essai automatique.");
    case Throttled: return TX("NVIDIA limite les demandes. Relisez l’état du filtre.");
    case Uncertain: return TX("État non confirmé. Vérifiez le filtre avec Alt + F3.");
    case Untrusted: return TX("Signature NVIDIA non vérifiée. Commande bloquée.");
    default: return TX("Vérification auprès de NVIDIA App…");
    }
}

inline void draw(SDL_Window *window) {
    const int frame = ImGui::GetFrameCount();
    const bool focused = SDL_GetKeyboardFocus() == window && window;
    ui.poll();
    const bool visible = window && !(SDL_GetWindowFlags(window) & SDL_WINDOW_HIDDEN);
    const Uint64 now = SDL_GetTicks();
    const bool active = visible && focused;
    if (ui.should_read(frame, active, now)) ui.run("status", ui.retry_pending);
    const bool can_change = ui.known() && active && !ui.child;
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
    const int seconds = ui.remaining(now);
    if (seconds && ui.retry_pending)
        arcade::explain("%s", TXF("NVIDIA limite les demandes. Vérification dans %d s.", seconds).c_str());
    else if (seconds)
        arcade::explain("%s", TXF("NVIDIA limite les demandes. Réessayez dans %d s.", seconds).c_str());
    else
        arcade::explain("%s\n%s", notice(ui.observed),
            TX("Ce bouton et Alt + F3 règlent le même filtre NVIDIA. Évitez un second effet de vibrance."));
    const bool can_read = active && ui.readable(now);
    ImGui::BeginDisabled(!can_read);
    if (arcade::Button(TX("Relire l’état du filtre NVIDIA")) && can_read) ui.run("status");
    ImGui::EndDisabled();
#ifdef M2_NVAPP_TEST_BUILD
    if (std::getenv("LAB_NV_READ_ONLY")) ImGui::EndDisabled();
#endif
}
} // namespace app::nvfilter
