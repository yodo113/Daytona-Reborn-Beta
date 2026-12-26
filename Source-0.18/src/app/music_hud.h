#pragma once
#include "app/folder_player.h"
#include "app/music_panel.h"
#include "app/music_display.h"
#include "app/cassette_deck.h"
#include "imgui.h"
#include <cfloat>
#include <cstdio>

namespace app {
// Shared by the launcher preview and race. The coordinates refer to the fitted
// picture, never the letterbox or the cabinet's original 496-pixel surface.
inline void draw_music_panel(ImDrawList *draw, ImVec2 origin, const MusicPanel::Rect &rect,
                             const FolderPlayer::Status &song, float volume, MusicPanel::Skin skin,
                             bool selected = false, double travel = music_display::CassetteDeck::closed) {
    if (rect.w<=0 || rect.h<=0) return;
    if (skin!=MusicPanel::Skin::Compact) {
        music_display::Face face{draw, {origin.x+rect.x,origin.y+rect.y}, rect.h/MusicPanel::dimensions(skin).height};
        if (MusicPanel::is_tape(skin)) music_display::draw_deck(face,song,volume,selected,travel,skin);
        else if (skin==MusicPanel::Skin::Modern) face.modern(song,volume,selected);
        else face.radio(song,volume,skin==MusicPanel::Skin::Amber,selected);
        return;
    }
    const float s = rect.w / 292.f;
    if (s <= 0) return;
    auto pt = [&](float x, float y) { return ImVec2(origin.x + rect.x + x*s, origin.y + rect.y + y*s); };
    const auto accent = song.paused ? IM_COL32(255,198,97,255) : IM_COL32(114,250,210,255);
    draw->AddRectFilled(pt(0,0), pt(292,68), IM_COL32(6,20,31,231), 9*s);
    draw->AddRect(pt(0,0), pt(292,68), selected ? accent : IM_COL32(154,206,210,100), 9*s);
    draw->PushClipRect(pt(3,2), pt(289,66), true);
    draw->AddRectFilled(pt(11,10), pt(53,52), IM_COL32(33,62,76,250), 6*s);
    if (song.paused) {
        for (float x : {24.f,34.f}) draw->AddRectFilled(pt(x,21),pt(x+5,41),accent,s);
    } else {
        for (int i=0; i<5; ++i) {
            const int band = 9*i/4;
            float x = 18.f + 6*i, a = 1.f + 13.f*std::max({song.levels[band],song.levels[band+1],song.levels[band+2]});
            draw->AddRectFilled(pt(x,31-a),pt(x+3,31+a),accent,s);
        }
    }
    auto *font = ImGui::GetFont();
    const char *title = song.title.c_str(), *end = nullptr;
    const float font_size = 18.f*s;
    auto width_of = [&](const char *text) { return font->CalcTextSizeA(font_size, FLT_MAX, 0, text).x; };
    if (width_of(title) > 216*s) {
        // Keep the mix suffix as well as the opening words, at UTF-8 boundaries.
        const char *suffix = title + song.title.size();
        while (suffix > title) {
            const char *prev = suffix - 1;
            while (prev > title && (static_cast<unsigned char>(*prev) & 0xc0) == 0x80) --prev;
            if (width_of(prev) > 87*s) break;
            suffix = prev;
        }
        const float limit = 216*s - width_of(suffix) - width_of("...");
        const float len = font->CalcTextSizeA(font_size, limit, 0, title, nullptr, &end).x;
        draw->AddText(font, font_size, pt(64+len/s,10), IM_COL32_WHITE, "...");
        draw->AddText(font, font_size, pt(64+(len+width_of("..."))/s,10), IM_COL32_WHITE, suffix);
    }
    draw->AddText(font, font_size, pt(64,10), IM_COL32_WHITE, title, end);
    char info[90];
    const int sec = int(song.elapsed);
    std::snprintf(info, sizeof info, "%02d/%02d  %d:%02d", song.index, song.count, sec/60, sec%60);
    draw->PushClipRect(pt(63,32),pt(178,53),true);
    draw->AddText(font, 14*s, pt(64,34), accent, info);
    draw->PopClipRect();
    music_display::Face{draw,pt(0,0),s}.play_mode(181,33,20,accent,song.mode);
    std::snprintf(info, sizeof info, "%s %d%%", TX("VOL"), int(100*volume+.5f));
    const float width = font->CalcTextSizeA(14*s, FLT_MAX, 0, info).x;
    draw->AddText(font, 14*s, pt(280-width/s,34), IM_COL32(201,220,233,255), info);
    draw->AddRectFilled(pt(12,57),pt(280,60), IM_COL32(73,98,107,255),1*s);
    if (song.duration > 0) {
        const float fraction = std::clamp(float(song.elapsed/song.duration),0.f,1.f);
        draw->AddRectFilled(pt(12,57),pt(12+268*fraction,60),accent,s);
    }
    draw->PopClipRect();
}

inline void draw_race_music(const MusicPanel &panel, const FolderPlayer::Status &song,
                            float volume, float aspect, double travel, MusicPanel::Skin skin) {
    const auto *view = ImGui::GetMainViewport();
    const float w = std::min(view->Size.x, view->Size.y * aspect);
    const float h = w / aspect;
    ImVec2 origin{view->Pos.x + (view->Size.x - w)*.5f, view->Pos.y + (view->Size.y - h)*.5f};
    draw_music_panel(ImGui::GetForegroundDrawList(), origin, panel.rect(w,h), song, volume, skin, false, travel);
}
} // namespace app
