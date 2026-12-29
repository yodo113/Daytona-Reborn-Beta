#pragma once
#include "app/config.h"
#include "app/i18n.h"
#include "app/music_hud.h"
#include "runtime/game_loop.h"
#include "imgui.h"
#include <algorithm>
#include <cmath>

namespace app {
inline void draw_hud_editor(Config &config, int &selected, ImVec2 &grab, SDL_GPUTexture *photo) {
    using Layout = rt::HudLayout;
    const char *names[] = {TX("Temps"), TX("Position"), TX("Minicarte")};
    ImGui::TextWrapped("%s", TX("Glissez un élément dans l’image, ou sélectionnez son nom puis cliquez à l’endroit voulu."));
    for (int i = 0; i < Layout::Count; ++i) {
        if (i) ImGui::SameLine();
        if (ImGui::RadioButton(names[i], selected == i)) selected = i;
    }
    auto &player = config.player;
    constexpr int music = Layout::Count;
    if (ImGui::Checkbox(TX("Lecteur visible en course"), &player.visible))
        config.save();
    if (!player.visible && selected == music) selected = 0;
    if (player.visible) {
        ImGui::SameLine();
        if (ImGui::RadioButton(TX("Musique"), selected == music)) selected = music;
        ImGui::SameLine();
        ImGui::TextUnformatted(TX("Taille"));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(150);
        ImGui::SliderInt("##player-scale", &player.size, 75, 160, "%d%%", ImGuiSliderFlags_AlwaysClamp);
        if (ImGui::IsItemDeactivatedAfterEdit()) config.save();
        const char *reset = TX("Replacer en bas à gauche");
        const auto &style = ImGui::GetStyle();
        if (ImGui::GetItemRectMax().x + style.ItemSpacing.x + ImGui::CalcTextSize(reset).x +
            2 * style.FramePadding.x <= ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x)
            ImGui::SameLine();
        if (ImGui::Button(reset)) {
            const MusicPanel defaults;
            player.x=defaults.x;
            player.y=defaults.y;
            player.size=defaults.size;
            config.save();
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(TX("Style du lecteur"));
        ImGui::SameLine();
        const char *skins[] = {TX("Compact"), TX("Autoradio vert"),
                               TX("Autoradio ambre"), TX("Moderne"),
                               TX("Cassette audio"),
                               TX("Cassette or"),
                               TX("Cassette argent"),
                               TX("Cassette aléatoire")};
        static_assert(IM_ARRAYSIZE(skins)==MusicPanel::skin_ids.size());
        int skin=int(player.skin);
        float width = ImGui::GetFontSize()*13.f;
        for (const char *label : skins)
            width = std::max(width, ImGui::CalcTextSize(label).x + ImGui::GetFrameHeight() + 2*style.FramePadding.x);
        ImGui::SetNextItemWidth(std::min(width, ImGui::GetContentRegionAvail().x));
        if (ImGui::Combo("##player-skin",&skin,skins,IM_ARRAYSIZE(skins))) {
            player.skin=MusicPanel::Skin(skin);
            selected=music;
            config.save();
        }
        if (MusicPanel::is_tape(player.skin)) {
            if (ImGui::GetContentRegionAvail().x>ImGui::GetFontSize()*36.f) ImGui::SameLine();
            if (ImGui::Checkbox(TX("Masquer après 5 s"),&player.hide_cassette))
                config.save();
        }
        if (!player.enabled)
            ImGui::TextDisabled("%s", TX("Aperçu. Activez la liste de lecture dans Son."));
    }
    const auto screen = ImGui::GetMainViewport()->Size;
    const double aspect = config.solo_race_aspect(screen.x / std::max(1.f, screen.y));
    const int margin = rt::GameLoop::wide_margin(aspect);
    const int raster_width = 496 + 2 * margin;
    const float ratio = aspect > 0 ? float(aspect) : 4.f/3.f;
    const auto room = ImGui::GetContentRegionAvail();
    const float visible_height = std::max(150.f, room.y - ImGui::GetFrameHeightWithSpacing() - 2.f);
    const float w = std::max(1.f, std::min(room.x, visible_height * ratio));
    const float h = w / ratio;
    const auto origin = ImGui::GetCursorScreenPos();
    auto xy = [&](float x, float y) { return ImVec2(origin.x + x*w, origin.y + y*h); };
    auto *d = ImGui::GetWindowDrawList();
    ImGui::InvisibleButton("##hud_scene", ImVec2(w,h));
    const auto mouse = ImGui::GetIO().MousePos;
    const float mx = (mouse.x - origin.x)*raster_width/w, my = (mouse.y-origin.y)*384/h;
    auto corner = [&](int i) {
        auto b = Layout::bounds[i];
        auto delta = config.hud_layout.offset(i,margin,config.hud_edges);
        return ImVec2(float(margin+b.x+delta.x), float(b.y+delta.y));
    };
    const auto panel = player.rect(w,h);
    const float px = mouse.x-origin.x, py = mouse.y-origin.y;
    if (ImGui::IsItemClicked()) {
        bool hit = false;
        if (player.visible && px>=panel.x && px<=panel.x+panel.w && py>=panel.y && py<=panel.y+panel.h) {
            selected=music; grab={px-panel.x,py-panel.y}; hit=true;
        }
        for (int k=(selected==music ? 1 : 0); k<=Layout::Count && !hit; ++k) {
            int i = k == 0 ? selected : k-1;
            auto b=Layout::bounds[i]; auto p=corner(i);
            if (mx>=p.x && mx<=p.x+b.w && my>=p.y && my<=p.y+b.h) {
                selected=i; grab={mx-p.x,my-p.y}; hit=true;
            }
        }
        if (!hit && selected==music) grab={panel.w*.5f,panel.h*.5f};
        else if (!hit) { auto b=Layout::bounds[selected]; grab={b.w*.5f,b.h*.5f}; }
    }
    if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        if (selected==music) {
            auto pos=[](float v, float extent) {
                return int(std::lround(std::clamp(v/std::max(1.f,extent),0.f,1.f)*1000));
            };
            player.x=pos(px-grab.x,w-panel.w);
            player.y=pos(py-grab.y,h-panel.h);
        } else {
            const auto b=Layout::bounds[selected];
            auto coordinate=[](float v,int extent) {
                return int(std::lround(std::clamp(v/extent,0.f,1.f)*Layout::units));
            };
            config.hud_layout.anchors[selected]={coordinate(mx-grab.x,raster_width-b.w),coordinate(my-grab.y,384-b.h)};
        }
    }
    if (ImGui::IsItemDeactivated()) config.save();
    d->PushClipRect(origin,xy(1,1),true);
    if (photo) {
        // The local preview is a 48:9 race photograph. Crop to the selected
        // aspect around the camera centre instead of squeezing the scenery.
        const float half = std::min(0.5f, ratio * 9.f / 96.f);
        d->AddImage((ImTextureID)(intptr_t)photo, origin, xy(1,1), ImVec2(.5f-half,0), ImVec2(.5f+half,1));
    } else {
        d->AddRectFilledMultiColor(origin,xy(1,1),IM_COL32(43,101,147,255),IM_COL32(43,101,147,255),
                                   IM_COL32(196,215,212,255),IM_COL32(196,215,212,255));
        d->AddRectFilled(xy(0,.46f),xy(1,1),IM_COL32(65,104,73,255));
        for (int i=0;i<13;++i) {
            const float x=float(i)/12;
            d->AddTriangleFilled(xy(x-.13f,.47f),xy(x,.27f+.1f*std::sin(i*2.f)),xy(x+.14f,.47f),IM_COL32(68,98,103,255));
        }
        d->AddQuadFilled(xy(.48f,.46f),xy(.53f,.46f),xy(.96f,1),xy(.05f,1),IM_COL32(66,72,78,255));
        for(int i=1;i<=4;++i) {
            float y=.46f+.019f*i*i, len=.007f*i;
            d->AddLine(xy(.505f,y),xy(.505f,y+len),IM_COL32(240,229,189,255),float(i));
        }
    }
    if (ratio >= 5.f) for (int i=1;i<=2;++i)
        d->AddLine(xy(i/3.f,0),xy(i/3.f,1),IM_COL32(210,229,236,170),2.f);
    auto draw_item=[&](int i) {
        auto b=Layout::bounds[i]; auto p=corner(i);
        auto a=xy(p.x/raster_width,p.y/384.f), z=xy((p.x+b.w)/raster_width,(p.y+b.h)/384.f);
        d->AddRectFilled(a,z,IM_COL32(10,24,33,195),4.f);
        d->AddRect(a,z,i==selected?IM_COL32(122,244,229,255):IM_COL32(212,224,232,230),4.f);
        d->PushClipRect(a,z,true);
        auto point=[&](float u,float v){return ImVec2(a.x+(z.x-a.x)*u,a.y+(z.y-a.y)*v);};
        if(i==Layout::Map) {
            ImVec2 loop[]={point(.16f,.45f),point(.35f,.27f),point(.76f,.3f),point(.85f,.57f),point(.54f,.74f),point(.25f,.72f)};
            d->AddPolyline(loop,6,IM_COL32(221,232,237,255),ImDrawFlags_Closed,2.f);
            d->AddCircleFilled(loop[1],3.f,IM_COL32(255,117,63,255));
        } else {
            const char *value=i==Layout::Times?"0'47\"32":"2 / 30";
            const float font=std::max(7.f,std::min((z.x-a.x)/4.f,(z.y-a.y)*.5f));
            d->AddText(ImGui::GetFont(),font,point(.07f,.15f),IM_COL32(255,235,157,255),value);
        }
        d->PopClipRect();
    };
    for(int i=0;i<Layout::Count;++i) if(i!=selected) draw_item(i);
    if (selected!=music) draw_item(selected);
    // No music is played by the editor. Only this preview uses sample levels.
    auto preview_skin=player.skin;
    if (preview_skin==MusicPanel::Skin::RandomTape) {
        using Deck=music_display::CassetteDeck;
        constexpr MusicPanel::Skin models[]{MusicPanel::Skin::Gold,MusicPanel::Skin::Silver,MusicPanel::Skin::Cassette};
        const int cycle=int((ImGui::GetTime()+Deck::closed)/(2*Deck::closed+Deck::hold));
        preview_skin=models[cycle%IM_ARRAYSIZE(models)];
    }
    FolderPlayer::Status sample{"Chasing the Sunrise",1,3,std::fmod(ImGui::GetTime(),120.),120};
    sample.mode=player.mode;
    if (player.visible) {
        for (size_t i=0; i<sample.levels.size(); ++i)
            sample.levels[i]=.51f+.27f*float(std::sin(5*sample.elapsed+i))+.19f*float(std::sin(9*sample.elapsed-3.1*i));
        draw_music_panel(d,origin,player.rect(w,h),sample,config.music_volume,preview_skin,selected==music);
    }
    d->PopClipRect();
    // A legible sample alongside the scaled placement view when space allows.
    const float sample_width = std::min({room.x-w-48.f,ImGui::GetFontSize()*25.f,
                                        (h-ImGui::GetTextLineHeightWithSpacing()-12.f)*player.width_units()/player.height_units()});
    if (player.visible && sample_width >= (MusicPanel::is_tape(player.skin) ? 142.f : 260.f)) {
        const ImVec2 left{origin.x+w+32.f,origin.y+12.f};
        const float scale = std::min(sample_width/player.width_units(),player.scale_percent()/100.f*ImGui::GetFontSize()/16.f);
        d->AddText(left,IM_COL32(170,209,225,255),TX("Aperçu simulé"));
        draw_music_panel(d,left,{0,ImGui::GetTextLineHeightWithSpacing(),player.width_units()*scale,player.height_units()*scale},
                         sample,config.music_volume,preview_skin,false,
                         player.hide_cassette ? music_display::CassetteDeck::demo(ImGui::GetTime())
                                              : music_display::CassetteDeck::closed);
    }
    if (ImGui::Button(TX("Rétablir au centre"))) {
        config.hud_layout={}; config.hud_edges=false; config.save();
    }
    ImGui::SameLine();
    if (ImGui::Button(TX("Rétablir aux bords"))) {
        config.hud_layout={}; config.hud_edges=true; config.save();
    }
}
} // namespace app
