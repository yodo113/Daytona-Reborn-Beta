#pragma once
#include "app/folder_player.h"
#include "app/music_panel.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>
#include <functional>
#endif

namespace app {

// A keyboard can report one press through both SDL and a Windows app command.
// Pair only opposite sources. Two taps on the same keyboard still count twice.
class MusicKeys {
    SDL_Scancode last_ = SDL_SCANCODE_UNKNOWN;
    bool native_ = false;
    Uint64 when_ = 0;
public:
    bool press(SDL_Scancode key, bool native, Uint64 now, FolderPlayer &player,
               MusicPanel &panel, const Controls &controls, float &volume) {
        if (!player.active()) return false;
        const int command = panel.command(key,controls);
        if (command < 0) return false;
        if (key == last_ && native != native_ && now - when_ < 80) {
            last_ = SDL_SCANCODE_UNKNOWN;
            return true;
        }
        last_ = key;
        native_ = native;
        when_ = now;
        switch (command) {
        case MusicPanel::Previous: player.skip(-1); break;
        case MusicPanel::Pause: player.pause(); break;
        case MusicPanel::PlayOnly: player.set_paused(false); break;
        case MusicPanel::PauseOnly: player.set_paused(true); break;
        case MusicPanel::Next: player.skip(1); break;
        case MusicPanel::CycleMode: panel.mode = next_mode(panel.mode); break;
        case MusicPanel::Quieter: volume = std::max(0.f,volume-.05f); break;
        case MusicPanel::Louder: volume = std::min(1.f,volume+.05f); break;
        case MusicPanel::Mute: player.mute(!player.muted()); break;
        default: return false;
        }
        return true;
    }
};

#ifdef _WIN32
// Some multimedia keyboards send WM_APPCOMMAND directly to the foreground
// window. Listen only on our own SDL window. Never register global hotkeys.
class MusicWindowCommands {
    HWND window_ = nullptr;
    std::function<bool(SDL_Scancode)> handle_;
    static SDL_Scancode translate(int cmd) {
        switch (cmd) {
        case APPCOMMAND_MEDIA_PLAY_PAUSE: return SDL_SCANCODE_MEDIA_PLAY_PAUSE;
        case APPCOMMAND_MEDIA_PLAY: return SDL_SCANCODE_MEDIA_PLAY;
        case APPCOMMAND_MEDIA_PAUSE: return SDL_SCANCODE_MEDIA_PAUSE;
        case APPCOMMAND_MEDIA_NEXTTRACK: return SDL_SCANCODE_MEDIA_NEXT_TRACK;
        case APPCOMMAND_MEDIA_PREVIOUSTRACK: return SDL_SCANCODE_MEDIA_PREVIOUS_TRACK;
        case APPCOMMAND_MEDIA_FAST_FORWARD: return SDL_SCANCODE_MEDIA_FAST_FORWARD;
        case APPCOMMAND_MEDIA_REWIND: return SDL_SCANCODE_MEDIA_REWIND;
        case APPCOMMAND_VOLUME_MUTE: return SDL_SCANCODE_MUTE;
        case APPCOMMAND_VOLUME_UP: return SDL_SCANCODE_VOLUMEUP;
        case APPCOMMAND_VOLUME_DOWN: return SDL_SCANCODE_VOLUMEDOWN;
        default: return SDL_SCANCODE_UNKNOWN;
        }
    }
    static LRESULT CALLBACK receive(HWND window, UINT msg, WPARAM wp, LPARAM lp,
                                    UINT_PTR id, DWORD_PTR data) {
        auto &self = *reinterpret_cast<MusicWindowCommands *>(data);
        if (msg == WM_APPCOMMAND) {
            const auto key = translate(GET_APPCOMMAND_LPARAM(lp));
            if (key != SDL_SCANCODE_UNKNOWN && self.handle_(key)) return TRUE;
        } else if (msg == WM_NCDESTROY) {
            RemoveWindowSubclass(window,receive,id);
            self.window_ = nullptr;
        }
        return DefSubclassProc(window,msg,wp,lp);
    }
public:
    MusicWindowCommands(HWND window, std::function<bool(SDL_Scancode)> handle)
        : handle_(std::move(handle)) {
        if (window && SetWindowSubclass(window, receive, 1, reinterpret_cast<DWORD_PTR>(this)))
            window_ = window;
    }
    MusicWindowCommands(const MusicWindowCommands &) = delete;
    MusicWindowCommands &operator=(const MusicWindowCommands &) = delete;
    ~MusicWindowCommands() { if (window_) RemoveWindowSubclass(window_,receive,1); }
};
#endif
} // namespace app
