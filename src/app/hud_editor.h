#pragma once
#include "app/config.h"
#include "runtime/game_loop.h"
#include "imgui.h"
#include <algorithm>
#include <cmath>

namespace app {
inline void draw_hud_editor(Config &config, bool french, int &selected, ImVec2 &grab, SDL_GPUTexture *photo) {
    using Layout = rt::HudLayout;
    const char *names[] = {french ? "Temps" : "Lap times", french ? "Position" : "Position", french ? "Minicarte" : "Minimap"};
    ImGui::TextWrapped("%s", french ? "Glissez un élément dans l’image, ou sélectionnez son nom puis cliquez à l’endroit voulu." :
        "Drag an item in the picture, or select its name and click where you want it.");
    for (int i = 0; i < Layout::Count; ++i) {
        if (i) ImGui::SameLine();
        if (ImGui::RadioButton(names[i], selected == i)) selected = i;
    }
    const auto screen = ImGui::GetMainViewport()->Size;
    const double aspect = config.solo_race_aspect(screen.x / std::max(1.f, screen.y));
    const int margin = rt::GameLoop::wide_margin(aspect);
    const int raster_width = 496 + 2 * margin;
    const float ratio = aspect > 0 ? float(aspect) : 4.f/3.f;
    const auto room = ImGui::GetContentRegionAvail();
    const float w = std::max(1.f, std::min(room.x, std::max(150.f, room.y - 85.f) * ratio));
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
    if (ImGui::IsItemClicked()) {
        bool hit = false;
        for (int k=0; k<=Layout::Count && !hit; ++k) {
            int i = k == 0 ? selected : k-1;
            auto b=Layout::bounds[i]; auto p=corner(i);
            if (mx>=p.x && mx<=p.x+b.w && my>=p.y && my<=p.y+b.h) {
                selected=i; grab={mx-p.x,my-p.y}; hit=true;
            }
        }
        if (!hit) { auto b=Layout::bounds[selected]; grab={b.w*.5f,b.h*.5f}; }
    }
    if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        const auto b=Layout::bounds[selected];
        auto coordinate=[](float v,int extent) {
            return int(std::lround(std::clamp(v/extent,0.f,1.f)*Layout::units));
        };
        config.hud_layout.anchors[selected]={coordinate(mx-grab.x,raster_width-b.w),coordinate(my-grab.y,384-b.h)};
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
    draw_item(selected);
    d->PopClipRect();
    if (ImGui::Button(french ? "Rétablir au centre" : "Reset to centre")) {
        config.hud_layout={}; config.hud_edges=false; config.save();
    }
    ImGui::SameLine();
    if (ImGui::Button(french ? "Rétablir aux bords" : "Reset to edges")) {
        config.hud_layout={}; config.hud_edges=true; config.save();
    }
}
} // namespace app
