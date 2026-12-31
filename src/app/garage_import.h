#pragma once
// The chooser can finish on another thread. Its callback only hands over a path.
// The garage owns polling and the preview is reloaded after a successful import.
#include <SDL3/SDL.h>
#include <mutex>
#include <string>
#include <utility>

namespace app::garage {
class Import {
    std::mutex guard_;
    std::string file_;
    bool picking_ = false;
    SDL_Process *worker_ = nullptr;
    int group_ = 0;
    int result_ = -1;

    static void SDLCALL picked(void *opaque, const char *const *paths, int) {
        auto &state = *static_cast<Import *>(opaque);
        std::lock_guard lock(state.guard_);
        state.picking_ = false;
        if (!paths) state.result_ = 10;
        else if (paths[0]) state.file_ = paths[0];
        else state.group_ = 0;
    }

public:
    void choose(int group, SDL_Window *parent) {
        static constexpr SDL_DialogFileFilter saturn[] = {
            {"Saturn", "zip;7z;rar;cue;bin;iso;img;chd;ccd;mds;mdf;raw"}, {"*", "*"}};
        static constexpr SDL_DialogFileFilter dc[] = {
            {"Dreamcast USA MK-51037 V1.004", "zip;7z;cue;chd"}};
        {
            std::lock_guard lock(guard_);
            if (group < 1 || group > 3 || picking_ || worker_ || !file_.empty()) return;
            group_ = group;
            picking_ = true;
            result_ = -1;
        }
        // SDL may invoke picked synchronously. Never hold guard_ during this call.
        SDL_ShowOpenFileDialog(picked, this, parent, group == 2 ? dc : saturn, group == 2 ? 1 : 2, nullptr, false);
    }

    struct Status { int group, result; bool busy, refresh; };
    Status poll() {
        std::lock_guard lock(guard_);
        bool refresh = false;
        if (!file_.empty()) {
            static const char *names[] = {"", "saturn", "dreamcast", "championship"};
            const char *dir = SDL_GetBasePath();
            std::string script = M2_DISC_SCRIPT;
            script.resize(script.find_last_of("/\\") + 1);
            script += "import_garage.py";
            const auto game = dir ? std::string(dir) + "." : "";
            const char *args[] = {M2_NVAPP_PYTHON, "-I", "-B", script.c_str(), "--game", game.c_str(),
                                  "--family", names[group_], "--disc", file_.c_str(), nullptr};
            if (dir) worker_ = SDL_CreateProcess(args, false);
            if (!worker_) result_ = 11;
            file_.clear();
        }
        int code;
        if (worker_ && SDL_WaitProcess(worker_, false, &code)) {
            SDL_DestroyProcess(worker_);
            worker_ = nullptr;
            result_ = code;
            refresh = code == 0;
        }
        return {group_, result_, picking_ || worker_ != nullptr, refresh};
    }
};
inline Import &importer() {
    // The native picker may still be returning during application shutdown.
    static Import *state = new Import;
    return *state;
}
} // namespace app::garage
