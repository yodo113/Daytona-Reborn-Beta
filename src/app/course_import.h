#pragma once
#include "app/course_presence.h"
#include "app/arcade_style.h"
#include "app/i18n.h"
#include "imgui.h"
#include <mutex>

namespace app::course_import {
struct State {
    std::mutex mutex;
    bool choosing = false;
    std::string disc;
    SDL_Process *worker = nullptr;
    unsigned tracks = installed();
    int result = -1;
};

inline void SDLCALL picked(void *data, const char *const *files, int) {
    auto &ui = *static_cast<State *>(data);
    std::lock_guard<std::mutex> lock(ui.mutex);
    ui.choosing = false;
    if (!files) ui.result = 10;
    else if (files[0]) {
        ui.disc = files[0];
        ui.result = -1;
    }
}

inline void start(State &ui, bool verify, const std::string &arcade) {
    const char *base = SDL_GetBasePath();
    if (!base) { ui.result = 11; return; }
    // Never put the player's filename through a shell or the arcade ROM picker.
    const std::string dir = std::string(base) + ".";
    const char *args[] = {M2_DISC_PYTHON, "-I", "-B", M2_DISC_SCRIPT,
                          "--game", dir.c_str(),
#ifdef M2_EXTRA_COURSES
                          "--catalogue",
#else
                          "--arcade-only",
#endif
                          "--rom", arcade.c_str(), verify ? "--verify" : "--disc",
                          verify ? nullptr : ui.disc.c_str(), nullptr};
    ui.worker = SDL_CreateProcess(args, false);
    ui.result = ui.worker ? -1 : 11;
}

inline const char *message(int code) {
    switch (code) {
    case 0: return TX("5 circuits vérifiés. Relancez le jeu pour les retrouver dans Circuit.");
    case 10: return TX("Impossible d’ouvrir le sélecteur de disque.");
    case 11: return TX("Outil d’import indisponible. Vérifiez Python et le dossier d’installation.");
    case 12: return TX("Un autre import est en cours.");
    case 13: return TX("Disque refusé. Vérifiez la version USA et la présence de la piste 3.");
    case 14: return TX("Installation incomplète. Les fichiers existants ont été conservés.");
    case 15: return TX("Les 5 circuits Dreamcast sont vérifiés.");
    case 16: return TX("Préparation impossible. Vérifiez les outils et la connexion. Voir dreamcast-import.log.");
    case 17: return TX("Les circuits sont prêts. Le chemin du disque n’a pas été mémorisé.");
    case -1: return "";
    default: return TX("Import interrompu. Consultez le journal Dreamcast dans le dossier du jeu.");
    }
}

inline void draw(SDL_Window *window, bool rom_ok, const std::string &arcade) {
    static State ui;
    std::unique_lock<std::mutex> guard(ui.mutex);
    int code = 0;
    if (ui.worker && SDL_WaitProcess(ui.worker, false, &code)) {
        ui.result = code;
        SDL_DestroyProcess(ui.worker);
        ui.worker = nullptr;
        ui.tracks = installed();
        if (ui.result == 0 || ui.result == 17) ui.disc.clear();
    }
    ImGui::TextWrapped("%s", TXF("%u/5 installés · Solo de jour · Édition USA MK-51037 V1.004", ui.tracks).c_str());
    ImGui::TextWrapped("%s", TX("Image personnelle ZIP, 7z, CHD ou CUE avec la piste 3."));
#ifndef M2_EXTRA_COURSES
    ImGui::TextWrapped("%s", TX("La première activation prépare aussi le jeu à 8 circuits. L’exécutable précédent sera sauvegardé."));
#endif
    if (!ui.disc.empty()) ImGui::TextWrapped("%s", ui.disc.c_str());
    if (ui.worker) {
        std::error_code ec;
        const char *base = SDL_GetBasePath();
        bool ready = base && std::filesystem::exists(std::filesystem::u8path(base) / ".dreamcast-ready", ec);
        ImGui::TextWrapped("%s", ready ? TX("Quittez Daytona et attendez la confirmation avant de le relancer.")
                                        : TX("Préparation et contrôle en cours… Gardez le disque accessible."));
        return;
    }
    ImGui::BeginDisabled(ui.choosing);
    const bool browse = arcade::Button(ui.disc.empty() ? TX("Choisir un disque Dreamcast…") : TX("Changer de disque…"));
    if (ui.tracks > 0) {
        if (ImGui::GetContentRegionAvail().x > 31.f * ImGui::GetFontSize()) ImGui::SameLine();
        if (arcade::Button(TX("Vérifier les circuits"))) start(ui, true, arcade);
    }
    if (!ui.disc.empty()) {
        ImGui::TextWrapped("%s", TX("Les outils manquants seront téléchargés avant la conversion."));
        ImGui::BeginDisabled(!rom_ok || ui.worker != nullptr);
        if (arcade::Button(TX("Ajouter les 5 circuits Dreamcast"), {0, 0}, arcade::kYellowPaint)) start(ui, false, arcade);
        ImGui::EndDisabled();
        if (!rom_ok) ImGui::TextWrapped("%s", TX("Vérifiez d’abord le jeu de ROM arcade."));
    }
    ImGui::EndDisabled();
    if (ui.result != -1) ImGui::TextWrapped("%s", message(ui.result));
    if (browse) {
        static const SDL_DialogFileFilter types[] = {{"Daytona USA Dreamcast (USA) · MK-51037 V1.004", "zip;7z;chd;cue"}};
        ui.choosing = true;
        guard.unlock(); // SDL can invoke the callback synchronously.
        SDL_ShowOpenFileDialog(picked, &ui, window, types, 1, nullptr, false);
    }
}
} // namespace app::course_import
