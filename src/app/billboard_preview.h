// The billboard before Sonic, on Beginner, as the settings show it: the three
// pictures the game turns there (billboard_eyes.h), the studio's animated
// logo, or the colour chart.
#pragma once

#include "app/arcade_style.h"
#include "app/billboard_eyes.h"
#include "app/choix.h"
#include "app/gpu/colour_chart.h"

namespace app {

class BillboardPreview {
    BeginnerEyes eyes_;
    ImFontAtlasRectId ids_[3] = {ImFontAtlasRectId_Invalid, ImFontAtlasRectId_Invalid, ImFontAtlasRectId_Invalid};
    ImTextureID logo_ = 0;
    int frames_ = 1, columns_ = 1;

    bool picture(size_t i, ImFontAtlasRect &r) { // in the atlas of the menus, again if the fonts were loaded anew
        auto *atlas = ImGui::GetIO().Fonts;
        if (ids_[i] != ImFontAtlasRectId_Invalid && atlas->GetCustomRect(ids_[i], &r)) return true;
        ids_[i] = atlas->AddCustomRect(eyes_.side, eyes_.side, &r);
        if (ids_[i] == ImFontAtlasRectId_Invalid || atlas->TexData->BytesPerPixel != 4) return false;
        for (int y = 0; y < eyes_.side; ++y)
            std::memcpy(atlas->TexData->GetPixelsAt(r.x, r.y + y), &eyes_.pictures[i][size_t(y) * eyes_.side], size_t(eyes_.side) * 4);
        return true;
    }

public:
    // The studio's animation: `frames` square pictures, `columns` a row.
    void set_logo(ImTextureID logo, int frames, int columns) { logo_ = logo, frames_ = frames, columns_ = columns; }
    void set_eyes(BeginnerEyes eyes) { eyes_ = std::move(eyes); }
    bool has_eyes() const { return bool(eyes_); }

    // Not every one is there at the first start.
    bool has(rua::Pattern which) const { return which == rua::Pattern::Original ? bool(eyes_) : which != rua::Pattern::Rua || logo_ != 0; }

    // The chosen one, turning as fast as on the circuit.
    void draw(ImDrawList *d, ImVec2 a, ImVec2 b, rua::Pattern which, double time) {
        if (!has(which)) return;
        using arcade::tint;
        if (which == rua::Pattern::Original) {
            const int at = int(std::fmod(time * 57.524, 25)); // eight of the game's pictures each, then the middle one once more
            const size_t now = at < 8 ? 0 : at < 16 || at == 24 ? 1 : 2;
            ImFontAtlasRect r;
            for (size_t i = 0; i < 3; ++i) if (!picture(i, r)) return; // all in first: adding one may move the others
            picture(now, r);
            const ImVec2 one = ImGui::GetIO().Fonts->TexUvScale; // half a pixel in, away from the neighbours
            d->PrimReserve(6, 4);
            d->PrimRectUV(a, b, {(r.x + .5f) * one.x, (r.y + .5f) * one.y}, {(r.x + r.w - .5f) * one.x, (r.y + r.h - .5f) * one.y}, tint(arcade::kWhite));
        } else if (which == rua::Pattern::Rua) {
            const int frame = int(std::fmod(time, period) / period * frames_) % frames_, rows = (frames_ + columns_ - 1) / columns_;
            const float w = 1.f / float(columns_), h = 1.f / float(rows), u = float(frame % columns_) * w, v = float(frame / columns_) * h, in = .5f / 256;
            d->AddImage(logo_, a, b, {u + in * w, v + in * h}, {u + (1 - in) * w, v + (1 - in) * h}, tint(arcade::kWhite));
        } else {
            const auto edge = [&](float from, float to, int i, int n) { return from + std::round((to - from) * float(i) / float(n)); };
            for (int i = 0; i < int(chart::patches.size()); ++i)
                d->AddRectFilled({edge(a.x, b.x, i % 8, 8), edge(a.y, b.y, i / 8, 3)}, {edge(a.x, b.x, i % 8 + 1, 8), edge(a.y, b.y, i / 8 + 1, 3)}, tint(chart::patches[size_t(i)]));
        }
    }
    static constexpr double period = .96; // seconds, the logo's turn there
};

} // namespace app
