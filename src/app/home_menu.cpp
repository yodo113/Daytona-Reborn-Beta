#include "app/dvc.h"
#include "app/home_menu.h"
#ifdef M2_DISC_SCRIPT
#include "app/course_presence.h"
#ifdef _WIN32
#include "app/garage_import.h"
#endif
#endif
#include "app/home_stage.h"
#include "app/players_picture.h"
#include "app/arcade_fonts.h"
#include "app/arcade_style.h"
#include "app/language_menu.h"
#include "app/i18n.h"
#include "app/music_cue.h"

#include "imgui.h"
#include <SDL3/SDL_stdinc.h>
#ifdef _WIN32
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_messagebox.h>
#include <SDL3/SDL_process.h>
#include "app/config.h"
#include "app/garage.h"
#include "app/music_display.h"
#include "app/music_labels.h"
#include <filesystem>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#endif

#include <cstdlib>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>

namespace app {


#ifdef _WIN32
static bool open_music_folder(const std::string &path, bool is_default) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const auto dir = fs::absolute(fs::path(std::u8string(path.begin(), path.end())), ec);
    if (ec) return false;
    if (is_default) fs::create_directories(dir, ec);
    if (ec || !fs::is_directory(dir, ec)) return false;
    return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
}

// A printed legend for the in-race keys, plus the deck's single mode switch.
// All positions are in the same 363-unit panel as the music selector.
static bool music_strip(Config &cfg, ImFont *font, ImVec2 origin, float s) {
    using P = MusicPanel;
    auto &panel = cfg.player;
    const music_display::Face f{ImGui::GetWindowDrawList(),origin,s};
    const auto color = [](ImVec4 c) { return ImGui::GetColorU32(c); };
    const ImU32 lit=color({1,.82f,.12f,1}), white=color({.94f,.98f,1,1});
    const ImU32 dim=color({.55f,.72f,1,1}), ink=color({.05f,.055f,.08f,1});
    const ImU32 icon=panel.enabled ? lit : dim;
    f.fill(0,0,363,49,color({.012f,.10f,.30f,1}),5);
    ImGui::SetCursorScreenPos(f.p(127,0));
    ImGui::PushStyleColor(ImGuiCol_Button,ImVec4(.024f,.19f,.50f,1));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,ImVec4(.05f,.30f,.75f,1));
    const bool cycle=ImGui::Button("##playlist-mode",{108*s,49*s});
    ImGui::PopStyleColor(2);
    if (cycle) panel.mode=next_mode(panel.mode);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
        ImGui::SetTooltip("%s",TX("Répéter la liste / Répéter le titre / Aléatoire"));

    for (float dir : {-1.f,1.f}) {
        const float x=63+dir*42;
        for (float offset : {-10.f,0.f}) {
            const float a=x+dir*offset;
            f.d->AddTriangleFilled(f.p(a,6),f.p(a+dir*9,14),f.p(a,22),icon);
        }
        f.fill(x+dir*11-1,6,2.5f,16,icon);
    }
    f.d->AddTriangleFilled(f.p(51,6),f.p(62,14),f.p(51,22),icon);
    f.fill(65,6,3.5f,16,icon);
    f.fill(71,6,3.5f,16,icon);
    const float centers[P::Count]={21,63,105,256,298,181,340};
    for (int slot : {P::Quieter,P::Louder,P::Mute}) {
        const float x=centers[slot];
        f.fill(x-12,10,6,8,icon);
        f.d->AddQuadFilled(f.p(x-7,10),f.p(x,5),f.p(x,23),f.p(x-7,18),icon);
        if (slot==P::Mute) {
            for (float dy : {-4.f,4.f})
                f.d->AddLine(f.p(x+4,14-dy),f.p(x+12,14+dy),icon,2.4f*s);
        } else {
            f.fill(x+3,13,11,2.5f,icon);
            if (slot==P::Louder) f.fill(x+7,9,2.5f,11,icon);
        }
    }
    float cx=148;
    for (auto mode : {MusicMode::All,MusicMode::One,MusicMode::Shuffle}) {
        const bool active=panel.mode==mode;
        if (active) f.fill(cx-15,2,30,24,lit,4);
        f.play_mode(cx-12,4,24,active ? ink : dim,mode);
        cx+=33;
    }
    ImGui::PushFont(font,17*s);
    for (int i=0; i<P::Count; ++i) {
        const auto key=panel.keys[i];
        const bool conflict=panel.conflict(i,key,cfg.controls);
        const auto full=music_key_label(key);
        const char *name=full.c_str();
        switch (key) {
        case SDL_SCANCODE_PAGEUP: name="PgUp"; break;
        case SDL_SCANCODE_PAGEDOWN: name="PgDn"; break;
        case SDL_SCANCODE_LSHIFT: name=TX("Maj G"); break;
        case SDL_SCANCODE_RSHIFT: name=TX("Maj D"); break;
        case SDL_SCANCODE_MEDIA_PREVIOUS_TRACK: name=TX("Préc."); break;
        case SDL_SCANCODE_MEDIA_NEXT_TRACK: name=TX("Suiv."); break;
        case SDL_SCANCODE_MEDIA_PLAY_PAUSE: name=TX("Lire"); break;
        case SDL_SCANCODE_VOLUMEDOWN: name=TX("Vol -"); break;
        case SDL_SCANCODE_VOLUMEUP: name=TX("Vol +"); break;
        case SDL_SCANCODE_MUTE: name=TX("Muet"); break;
        default: break;
        }
        if (conflict && key!=SDL_SCANCODE_UNKNOWN) name="!";
        const float limit=(i==P::CycleMode ? 100.f : 39.f)*s;
        const float width=ImGui::CalcTextSize(name).x;
        const bool long_key=width>1.35f*limit;
        const float fit=std::min(1.f,limit/std::max(width,1.f));
        const auto pos=f.p(centers[i],36.5f);
        const ImU32 text=conflict ? color({1,.76f,.43f,1}) : white;
        const float size=ImGui::GetFontSize()*fit;
        if (long_key) {
            const auto r=ImGui::CalcTextSize("...");
            f.d->AddText({pos.x-r.x/2,pos.y-r.y/2},text,"...");
        } else f.d->AddText(font,size,{pos.x-width*fit/2,pos.y-size/2},text,name);
        if ((long_key || conflict || name!=full.c_str()) && ImGui::IsMouseHoveringRect(
                {pos.x-limit/2,pos.y-10*s},{pos.x+limit/2,pos.y+10*s}))
            ImGui::SetTooltip("%s",conflict ? (TX("Vérifie la touche dans Réglages > Son")) : full.c_str());
    }
    ImGui::PopFont();
    return cycle;
}
#endif

HomeMenu::HomeMenu() : cars_(std::make_unique<stage::Cars>()) {}
HomeMenu::~HomeMenu() = default;
void HomeMenu::set_cars(CarModel model) { cars_->set(std::move(model)); }
bool HomeMenu::has_cars() const { return bool(*cars_); }

void HomeMenu::init() {
    auto *atlas = ImGui::GetIO().Fonts;
    auto *fallback = atlas->AddFontDefaultVector();
    i18n::add_fonts(); // CJK, Arabic and Cyrillic glyphs merged into it (the launcher's font)
    display_ = body_ = fallback;
    // The menus' own type (app/arcade_fonts.h), the same on every system, then
    // the system's for the other scripts.
    const auto own = [&](const unsigned char *data, int size) {
        auto *font = atlas->AddFontFromMemoryCompressedTTF(data, size, 20.f); // the size before any PushFont
        if (font) i18n::add_fonts();
        return font ? font : fallback;
    };
    display_ = own(kArcadeTitle_compressed_data, int(kArcadeTitle_compressed_size));
    body_ = own(kArcadeText_compressed_data, int(kArcadeText_compressed_size));
}

HomeMenu::Action HomeMenu::draw(bool has_race, bool loading, bool night, const char *message, float opacity, const std::function<bool()> &preview, int local_seat, int &original_track, int local_players, Config *config) {
    using namespace arcade;
    const auto *view = ImGui::GetMainViewport();
    const float w = view->Size.x, h = view->Size.y;
    // 1 at 1920x1080. Large text first (players without their glasses, 25/12):
    // nothing here is under 26 px at that size.
    const float s = std::max(0.13f, std::min(h / 1080.f, w / 1300.f));
    const float left = 64.f * s, panel_width = 810.f * s, edge = left + panel_width + 48.f * s;
    const auto px = [&](float x, float y) { return ImVec2(view->Pos.x + x, view->Pos.y + y); };
    ImGui::SetNextWindowPos(view->Pos);
    ImGui::SetNextWindowSize(view->Size);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, opacity);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 14.f * s);
    ImGui::Begin("Daytona accueil", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar);
    auto *draw = ImGui::GetWindowDrawList();
    const auto at = [&](float x, float y) { ImGui::SetCursorScreenPos(px(x, y)); };
    const auto caption = [&](const char *text, float x, float y, float room) {
        label(draw, body_, 26 * s, view->Pos.x + x, view->Pos.y + y + 13 * s, tint(kPale), text, room);
    };
    const auto button = [&](const char *text, float x, float y, float width, float height, const Paint &paint, float size, bool triangle = false) {
        at(x, y);
        const bool clicked = ImGui::InvisibleButton(text, {width, height}, ImGuiButtonFlags_EnableNav);
        const ImVec2 a = px(x, y), b = px(x + width, y + height);
        const float down = key(draw, a, b, paint, 24 * s, 10 * s, 4 * s, ImGui::IsItemHovered(), ImGui::IsItemActive());
        const float mark = triangle ? 58 * s : 0, cy = (a.y + b.y) / 2 + down, room = width - 44 * s - mark;
        ImGui::PushFont(display_, size * s);
        const float wide = std::min(room, ImGui::CalcTextSize(text, nullptr, true).x);
        ImGui::PopFont();
        const float from = (a.x + b.x - wide - mark) / 2;
        if (triangle) draw->AddTriangleFilled({from, cy - 22 * s}, {from + 38 * s, cy}, {from, cy + 22 * s}, tint(paint.text));
        label(draw, display_, size * s, from + mark + wide / 2, cy, tint(paint.text), text, room, true);
        if (focused()) focus_ring(draw, a, b, 24 * s, s);
        return clicked;
    };
    // A choice: the arrows go back and forth, a press anywhere else goes on.
    // `keys`: left and right change it (it has nothing beside it).
    const auto pick = [&](const char *id, const char *value, int index, int count, float x, float y, float width, float height, bool keys, bool big = false) {
        at(x, y);
        const bool clicked = ImGui::InvisibleButton(id, {width, height}, ImGuiButtonFlags_EnableNav);
        const ImVec2 a = px(x, y), b = px(x + width, y + height);
        const int side = arrow_under_mouse(a, b, ImGui::IsItemHovered());
        int step = clicked ? (side && !focused() ? side : 1) : 0;
        if (keys && !step) step = side_keys();
        choice(draw, a, b, big ? display_ : body_, (big ? 46.f : 29.f) * s, value, index, count, side, ImGui::IsItemActive(), s, big);
        if (focused()) focus_ring(draw, a, b, 20 * s, s);
        return step ? (index + step + count) % count : index;
    };

#ifdef _WIN32
    if (garage_open_ && config && !loading && !local_seat) {
        constexpr const char *titles[]={"Arcade","Saturn","Dreamcast","Saturn CCE"};
        constexpr int tabs[]={0,1,3,2}; // keep existing saved IDs stable
        const int old_family=garage::family(garage_index_);
        const float ox=.5f*(w-1250*s),oy=.5f*(h-1020*s);
        const auto pos=[&](float x,float y){return px(ox+s*x,oy+s*y);};
        const auto text=[&](const char* str,float x,float y,float width,float pt,ImU32 ink, bool bold=true){
            auto center=pos(x,y);
            label(draw,bold?display_:body_,pt*s,center.x,center.y,tint(ink),str,width*s,true);
        };
        const auto action=[&](const char* str,float x,float y,float width,float height,const Paint &paint,float size){
            return button(str,ox+x*s,oy+y*s,width*s,height*s,paint,size);
        };
        draw->AddRectFilledMultiColor(px(0,0),px(w,h),tint(IM_COL32(6,109,252,255)),tint(IM_COL32(0,64,200,255)),tint(IM_COL32(2,19,75,255)),tint(IM_COL32(7,38,128,255)));
        for(int i=0;i<34;++i) for(int j=0;j<2;++j) if((i+j)%2==0)
            draw->AddRectFilled(pos(410+i*13.f,32+j*13.f),pos(423+i*13.f,45+j*13.f),tint(kWhite));
        text(TX("Voitures"),625,114,1150,68,kWhite);
        if(garage_first_) ImGui::SetKeyboardFocusHere(tabs[old_family]);
        garage_first_=false;
        for(int tab=0;tab<4;tab++) {
            const int j=tabs[tab];
            if(action(titles[j],15+tab*309.f,179,293,82,j==old_family?kYellowPaint:kWhitePaint,34) && j!=old_family)
                garage_index_=garage::family(config->garage_car)==j?config->garage_car:garage::starts[j];
        }
        const int f=garage::family(garage_index_);
        const int first=garage::starts[f],n=garage::starts[f+1]-first;
        draw->AddRectFilled(pos(15,297),pos(1235,765),tint(IM_COL32(1,19,74,200)),30*s);
        draw->AddRect(pos(15,297),pos(1235,765),tint(IM_COL32(76,175,255,220)),30*s,0,3*s);
        draw->AddRectFilled(pos(48,330),pos(56,381),tint(kYellow),3*s);
        const auto active=garage_index_==config->garage_car;
        char line[32]; std::snprintf(line,sizeof line,"%02d  /  %02d",garage_index_-first+1,n);
        text(line,154,357,177,31,kWhite);
        if(active) text(TX("Sélection actuelle"),1036,357,354,28,kYellow,false);
        text(garage::names[garage_index_],625,357,588,44,kWhite);
#ifdef M2_DISC_SCRIPT
        auto &importer=garage::importer();
        const auto status=importer.poll();
        if(status.refresh)preview_index_=-1;
#endif
        if(garage_index_!=preview_index_) {
            if(!garage_preview_)garage_preview_=std::make_unique<stage::Cars>();
            auto m=garage::load(garage_index_);
            garage_preview_->set(m ? garage::preview(*m) : CarModel{});
            preview_index_=garage_index_;
        }
        auto& model=garage_index_?*garage_preview_:*cars_;
        bool ready=!garage_index_ || bool(model);
        if(model){
            auto foot=pos(625,674);
            draw->AddEllipseFilled(foot,{346*s,53*s},tint(IM_COL32(0,8,42,215)));
            auto eye=pos(625,382);
            model.draw(draw,eye,1140*s,garage_index_==0 && transmission_==rt::RaceTransmission::Manual,0,
                    -1.02f+.42f*float(ImGui::GetTime()),{-.5f,-.8f,.9f});
        } else {
#ifdef M2_DISC_SCRIPT
            if(!ready) {
                const char* message=status.busy ? TX("Import des voitures en cours…") :
                    status.group==f && status.result==12 ? TX("Un autre import est en cours.") :
                    status.group==f && status.result>0 ? TX("Import impossible. Vérifiez le disque et consultez garage-import.log.") :
                    f==2 ? TX("Les outils de conversion peuvent être téléchargés au premier import.") :
                    TX("Sélectionnez votre disque pour importer les voitures de cette édition.");
                text(message,625,457,1150,30,kWhite,false);
                text(f==2 ? "USA MK-51037 V1.004   ·   ZIP / 7Z / CHD / CUE" :
                            "ZIP / 7Z / RAR / CHD / CUE + BIN / ISO / IMG / CCD / MDF / MDS",
                     625,523,1130,26,kYellow,false);
                ImGui::BeginDisabled(status.busy);
                if(action(TX("Choisir le disque"),250,581,750,90,kYellowPaint,35))
                    importer.choose(f,SDL_GetKeyboardFocus());
                ImGui::EndDisabled();
            } else
#endif
            text(ready?TX("Aperçu après la première course"):TX("Données de voiture absentes"),625,521,1100,36,kWhite,false);
        }
        if(f==3 && config->uses_hardware_renderer())text("Championship Circuit Edition",625,740,1000,26,kWhite,false);
        if(n>1) {
            static constexpr ImU32 color[]={0xfff44838,0xff18b0ea,0xffe02e16,0xff1a13e1,0xff209411,
                0xffb47dfa,0xff363332,0xff056cef,0xffe89866,0xff12dfdf};
            const float span=1236.f/n;
            for(int j=0;j<n;++j) {
                const int id=first+j;
                const float x=15+j*span;
                ImGui::PushID(id);
                char num[10];std::snprintf(num,sizeof num,"%02d",j+1);
                if(action(f==1?num:garage::names[id],x,792,span-16,78,id==garage_index_?kYellowPaint:kWhitePaint,f==1?31:f==3?24:28))
                    garage_index_=id;
                if(f==3) {
                    static constexpr ImU32 colors[]={0xff1513cd,0xff95180c,0xff78750b,0xff312829,0xff1bcbea,
                        0xff148323,0xff253dc9,0xff4f96d2,0xffd55b31};
                    draw->AddRectFilled(pos(x+13,850),pos(x+span-29,860),tint(colors[j]),4*s);
                }
                if(f==1)draw->AddRectFilled(pos(x+13,850),pos(x+span-29,860),tint(color[j]),4*s);
                ImGui::PopID();
            }
        }else text(TX("La boîte de vitesses détermine la livrée arcade."),625,831,1170,30,kWhite,false);
        const bool back=action(TX("Retour"),15,909,392,88,kWhitePaint,36);
        ImGui::BeginDisabled(!ready || preview_index_!=garage_index_ || (garage_index_ && !config->uses_hardware_renderer()));
        if(action(TX("Choisir cette voiture"),435,909,800,88,kRedPaint,38)) {
            config->garage_car=garage::chosen=garage_index_;
            quick_changed_=true;
            garage_open_=false;
        }
        ImGui::EndDisabled();
        if(garage_index_ && !config->uses_hardware_renderer()) text("Direct3D 12 / Vulkan",625,719,1100,28,kYellow,false);
        if(back || ImGui::IsKeyPressed(ImGuiKey_Escape,false)||ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight,false))garage_open_=false;
        ImGui::End();
        ImGui::PopStyleVar(3);
        return Stay;
    }
#endif

    // ---- The scene at the right: the chosen circuit in relief, the game's own
    // races, or the two cars of its gearbox screen: while nothing runs there,
    // and for a moment when that choice changes
    const auto want = [&](Scene scene, double seconds) { wanted_ = scene, wanted_until_ = ImGui::GetTime() + seconds; };
    const Scene wanted = loading || local_seat || ImGui::GetTime() >= wanted_until_ ? Scene::None : wanted_;
    const bool gears = has_cars() && wanted == Scene::Cars, seats_drawn = wanted == Scene::Players;
    const bool relief = has_course_map(layout()) && !local_seat && !gears && !seats_drawn &&
        (loading ? loading_line_.empty() : wanted == Scene::Course || (!live_ && !has_cars()));
    scene_ = gears ? Scene::Cars : seats_drawn ? Scene::Players : relief ? Scene::Course : Scene::None;
    // The gearbox, the circuit and the players each show their picture: the
    // last one aimed at wins, at once. Call right after the item.
    const auto aim = [&](Scene scene) {
        const unsigned mouse = 1u << 2 * int(scene), keys = mouse * 2;
        const bool hovered = ImGui::IsItemHovered(), reached = focused();
        const ImVec2 moved = ImGui::GetIO().MouseDelta;
        if ((hovered && (!(aiming_ & mouse) || moved.x || moved.y)) || (reached && !(aiming_ & keys))) want(scene, 1.5);
        aiming_ = (aiming_ & ~(mouse | keys)) | (hovered ? mouse : 0) | (reached ? keys : 0);
        if (wanted_ == scene && (hovered || reached)) wanted_until_ = std::max(wanted_until_, ImGui::GetTime() + 1.5);
    };
    const float fade = ImGui::GetIO().DeltaTime * 5.f;
    const bool at_night = night && players_ == 1 && !local_seat && !courses::extra(layout());
    dark_ = at_night ? std::min(1.f, dark_ + fade * .3f) : std::max(0.f, dark_ - fade * .3f);
    map_shown_ = relief ? std::min(1.f, map_shown_ + fade) : std::max(0.f, map_shown_ - fade);
    const int chips_shown = loading || !(quick_.shadows || quick_.smooth) ? 0 : (quick_.shadows != nullptr) + (quick_.sky != nullptr) + (quick_.smooth != nullptr);
    const bool chips_stacked = w - edge - 56 * s < 820 * s;
    const bool show_grade = chips_shown && !local_seat && quick_.native_level;
    const float grade_space = show_grade ? (chips_stacked ? 166 : 122) * s : 0;
    const float stage_top = 176 * s, stage_bottom = h - (!chips_shown ? 40 : chips_stacked ? 138 + 84 * chips_shown : 262) * s - grade_space;
    draw->PushClipRect(px(edge, 160 * s), px(w, h), true);
    const bool manual_gears = players_ == 1 && !local_seat && transmission_ == rt::RaceTransmission::Manual;
    cars_shown_ = gears || !live_ ? std::min(1.f, cars_shown_ + fade) : std::max(0.f, cars_shown_ - fade);
    gear_slide_ = std::clamp(gear_slide_ + (manual_gears ? 1 : -1) * ImGui::GetIO().DeltaTime * 11.5f, 0.f, 1.f); // five of the game's pictures
    if (!live_ && map_shown_ < 1) sky(draw, px(edge, 0), px(w, h));
    if (has_cars() && cars_shown_ > 0 && map_shown_ < 1) {
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, opacity * cars_shown_);
        sky(draw, px(edge, 0), px(w, h));
        stage::draw_cars(draw, px(edge + 40 * s, stage_top + 24 * s), px(w - 32 * s, stage_bottom - 8 * s), *cars_, manual_gears, gear_slide_, ImGui::GetTime(), s, display_);
        ImGui::PopStyleVar();
    }
    if (map_shown_ > 0 && has_course_map(layout())) {
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, opacity * map_shown_);
        sky(draw, px(edge, 0), px(w, h));
        const float name_y = stage_bottom - 48 * s;
        stage::draw_course(draw, px(edge + 24 * s, stage_top + 10 * s), px(w - 16 * s, name_y - 62 * s), maps_[layout()], ImGui::GetTime(), s, dark_);
        label(draw, display_, 76 * s, view->Pos.x + (edge + w) / 2 + 3 * s, view->Pos.y + name_y + 4 * s, tint(kInk), courses::all[layout()].title, w - edge - 80 * s, true);
        label(draw, display_, 76 * s, view->Pos.x + (edge + w) / 2, view->Pos.y + name_y, tint(kYellow), courses::all[layout()].title, w - edge - 80 * s, true);
        ImGui::PopStyleVar();
    }
    players_shown_ = seats_drawn ? std::min(1.f, players_shown_ + fade) : std::max(0.f, players_shown_ - fade);
    if (players_shown_ > 0) {
        const char *titles[] = {TX("1 joueur (solo)"), TX("2 joueurs en local"), TX("3 joueurs en local (expérimental)")};
        const char *needs[] = {TX("Un PC et un écran. Manette, volant ou clavier."), TX("Un PC et deux écrans, un par joueur. Deux manettes, ou le joueur 1 au volant ou au clavier."), TX("Un PC et trois écrans, un par joueur. Joueur 1 au volant ou au clavier, une manette pour chacun des autres. S'il manque un écran, les trois images partagent le premier.")};
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, opacity * players_shown_);
        sky(draw, px(edge, 0), px(w, h));
        stage::draw_players(draw, px(edge + 40 * s, stage_top + 24 * s), px(w - 32 * s, stage_bottom - 8 * s), players_, titles[players_ - 1], needs[players_ - 1], *cars_, ImGui::GetTime(), s, display_, body_);
        ImGui::PopStyleVar();
    }
    draw->PopClipRect();

    // ---- The band and the blue column
    sky(draw, px(0, 160 * s), px(edge, h));
    draw->AddRectFilled(px(edge, 160 * s), px(edge + 8 * s, h), tint(kYellow));
    const float named = banner(draw, view->Pos, w, s, left, display_) - view->Pos.x;
    float facts = w - 32 * s; // at the right of the band: the language, the studio's mark, the version, the picture
    // The language by itself, or its flag alone in a narrow window.
    float language_w = local_seat ? 0 : facts - named > 330 * s ? 330 * s : 150 * s;
#ifndef M2_MOBILE
    // Beside it, the updates: always there, whatever the version.
    const char *update_text = update_label_.empty() ? TX("Mises à jour") : update_label_.c_str();
    const bool update_shown = !local_seat && !loading;
    ImGui::PushFont(body_, 34 * s);
    const float update_text_w = ImGui::CalcTextSize(update_text).x;
    ImGui::PopFont();
    float update_w = 0; // 0: no room in the band, so over the scene
    if (update_shown) {
        const float all = update_text_w + 124 * s, least = update_text_w * 28 / 34 + 124 * s;
        const auto room = [&] { return facts - language_w - 24 * s - named; };
        if (room() < least) language_w = 150 * s;
        if (room() >= least) update_w = std::min(all, room());
    }
#endif
    const float language_x = facts - language_w;
    if (!local_seat) facts = language_x - 28 * s;
#ifndef M2_MOBILE
    const float update_x = language_x - 24 * s - update_w;
    if (update_w > 0) facts = update_x - 28 * s;
#endif
    if (logo_ && facts - named > 420 * s) {
        const float d = 104 * s;
        const ImVec2 a = px(facts - d, 34 * s), z{a.x + d, a.y + d};
        // on the billboard (0.96 s there): each logo held about 3.5 s
        constexpr double period = 9.6;
        const int frame = int(std::fmod(ImGui::GetTime(), period) / period * logo_frames_) % logo_frames_;
        const int rows = (logo_frames_ + logo_columns_ - 1) / logo_columns_;
        const float cw = 1.f / logo_columns_, chh = 1.f / rows, inset = 0.035f;
        const float u = (frame % logo_columns_) * cw, v = (frame / logo_columns_) * chh;
        draw->AddImageRounded(logo_, a, z, {u + inset * cw, v + inset * chh}, {u + (1 - inset) * cw, v + (1 - inset) * chh},
                              tint(kWhite), d * 0.5f);
        facts -= d + 24 * s;
    }
    if (facts - named > 200 * s) {
        std::string first = (local_seat ? local_players : players_) == 3 ? TX("TROIS JOUEURS") : (local_seat || players_ == 2) ? TX("DEUX JOUEURS   /   DEUX ÉCRANS") : "";
#ifdef M2_GAME_VERSION
        if (first.empty()) first = "VERSION " M2_SHOWN_VERSION; // la version du jeu (07/12)
#endif
        const auto ratio = ImGui::GetIO().DisplayFramebufferScale;
        std::string mode = hdr10_status_text(hdr_, hdr_requested_, hdr_reason_);
        if (vibrance::active()) mode += "   /   RTX Dynamic Vibrance " + std::to_string(vibrance::intensity) + " %";
        const std::string second = TXF("%s   /   %d × %d", mode.c_str(), int(w * ratio.x), int(h * ratio.y));
        const std::string *lines[] = {&first, &second};
        for (int i = 0; i < 2; ++i) {
            ImGui::PushFont(body_, 26 * s);
            const float wide = std::min(ImGui::CalcTextSize(lines[i]->c_str()).x, facts - named);
            ImGui::PopFont();
            label(draw, body_, 26 * s, view->Pos.x + facts - wide, view->Pos.y + (68 + 36 * i) * s, tint(kGreyText), lines[i]->c_str(), wide + 1);
        }
    }

    const unsigned shown = layout();
    const auto &track = courses::all[shown];
    const Screen screen = loading ? Screen::Loading : has_race ? Screen::Paused : Screen::Ready;
    const bool focus_primary = screen != screen_;
    // Direct launches and mouse selections leave keyboard navigation hidden.
    // Enter and A need a visible nav cursor to activate Resume or Play after a race.
    if (focus_primary && (screen == Screen::Paused ||
                          (screen == Screen::Ready && screen_ == Screen::Loading)))
        ImGui::SetNavCursorVisible(true);
    screen_ = screen;
    Action action = Stay;
    const float half = (panel_width - 24 * s) / 2, second = left + half + 24 * s;
    const float play_y = 658 * s, play_h = 122 * s;
    if (loading || local_seat) { // the course, who plays, and one or two buttons
        const char *who = local_seat == 1 ? TX("Joueur 1") : local_seat == 2 ? TX("Joueur 2") : local_seat ? TX("Joueur 3") : TX("Course solo");
        caption(who, left, 250 * s, panel_width);
        draw->AddRectFilled(px(left, 296 * s), px(left + panel_width, 414 * s), tint(kWhite), 20 * s);
        draw->AddRect(px(left, 296 * s), px(left + panel_width, 414 * s), tint(kYellow), 20 * s, 0, 3 * s);
        label(draw, display_, 50 * s, view->Pos.x + left + panel_width / 2, view->Pos.y + 355 * s, tint(kInk), track.title, panel_width - 60 * s, true);
        if (loading) {
            const char *line = !loading_line_.empty() ? loading_line_.c_str()
                             : !local_seat ? TX("Préparation de la course...")
                             : local_players == 3 ? TX("Préparation de la course à trois…") : TX("Préparation de la course à deux…");
            label(draw, body_, 32 * s, view->Pos.x + left, view->Pos.y + 500 * s, tint(kWhite), line, panel_width);
            const float cell = 14 * s, t = float(std::fmod(ImGui::GetTime() * 1.4, 1.0)); // the flag's squares going by
            const ImVec2 a = px(left, 560 * s), b = px(left + panel_width, 560 * s + 2 * cell);
            draw->AddRectFilled(a, b, tint(kWhite));
            draw->PushClipRect(a, b, true);
            for (float x = a.x - 2 * cell + 2 * cell * t; x < b.x; x += 2 * cell) {
                draw->AddRectFilled({x, a.y}, {x + cell, a.y + cell}, tint(kInk));
                draw->AddRectFilled({x + cell, a.y + cell}, {x + 2 * cell, b.y}, tint(kInk));
            }
            draw->PopClipRect();
        }
        const char *quit = local_players == 3 || (loading && !loading_line_.empty()) ? TX("Quitter") : TX("Quitter la course à deux");
        if (focus_primary) ImGui::SetKeyboardFocusHere();
        if (loading) {
            if (button(local_seat ? quit : TX("Retour"), left, play_y, panel_width, 96 * s, kWhitePaint, 44)) action = local_seat ? Quit : Cancel;
            ImGui::SetItemDefaultFocus();
        } else {
            if (button(TX("Reprendre"), left, play_y, panel_width, play_h, kRedPaint, 60, true)) action = Resume;
            if (button(quit, left, play_y + 164 * s, panel_width, 80 * s, kWhitePaint, 38)) action = Quit;
        }
    } else {
        // Top to bottom: how to race, the course right above Play and
        // Multiplayer side by side, the other screens, and the music (25/12).
        const bool local = players_ > 1;
        const float choice_h = 82 * s;
        // The race and its laps, then the race against the clock. Every local
        // player gets the same laps.
        caption(has_race ? TX("Mode de la prochaine course") : TX("Course"), left, 190 * s, half);
        const int length = std::clamp(game_length_, 0, 2);
        const char *formulas[] = {TXL("Normale"), "Grand Prix", TXL("Endurance")};
        const bool attack = !local && mode_ == rt::RaceMode::TimeAttack;
        const int race = attack ? 3 : length;
        const std::string race_name = attack ? std::string(TX("Time Attack")) : TXF("%s · %d tours", formulas[length], track.laps[length]);
        const int next_race = pick("##race", race_name.c_str(), race, local ? 3 : 4, left, 228 * s, half, choice_h, false);
        if (next_race != race) {
            mode_ = next_race == 3 ? rt::RaceMode::TimeAttack : rt::RaceMode::Normal;
            if (next_race != 3 && next_race != length) game_length_ = next_race, length_changed_ = true;
        }
#ifndef M2_MOBILE
        caption(TX("Joueurs"), second, 190 * s, half);
        const char *seats[] = {TX("1 joueur (solo)"), TX("2 joueurs en local"), TX("3 joueurs en local (expérimental)")};
        ImGui::BeginDisabled(has_race);
        const int seated = 1 + pick("##local-players", seats[players_ - 1], players_ - 1, 3, second, 228 * s, half, choice_h, false);
        aim(Scene::Players);
        if (seated != players_) players_ = seated, want(Scene::Players, 8);
        ImGui::EndDisabled();
#endif
        ImGui::BeginDisabled(local);
        const bool manual = !local && transmission_ == rt::RaceTransmission::Manual;
        caption(has_race ? TX("Boîte de la prochaine course") : TX("Boîte de vitesses"), left, 330 * s, half);
        const int gearbox = pick("##gearbox", manual ? TX("Manuelle") : TX("Automatique"), manual, 2, left, 368 * s, half, choice_h, false);
        aim(Scene::Cars);
        if (gearbox != int(manual))
            transmission_ = manual ? rt::RaceTransmission::Automatic : rt::RaceTransmission::Manual, want(Scene::Cars, 8);
#ifndef M2_MOBILE
        ImGui::BeginDisabled(courses::extra(shown));
        const bool dark = !local && night && !courses::extra(shown);
        caption(TX("Ambiance de la course"), second, 330 * s, half);
        if (pick("##daynight", dark ? TX("Nuit") : TX("Jour"), dark, 2, second, 368 * s, half, choice_h, false) != int(dark))
        {
            action = night ? Day : Night;
            // the races behind turn with it; else the circuit in relief does
            want(live_ && night_live_ ? Scene::None : Scene::Course, 6);
        }
        ImGui::EndDisabled();
#endif
        ImGui::EndDisabled();
        if (focus_primary) ImGui::SetKeyboardFocusHere();
        const std::string play = std::string(TX("Jouer")) + "###play"; // one identity in every language
        if (button(has_race ? TX("Reprendre") : play.c_str(), left, play_y, half, play_h, kRedPaint, 66, true))
            action = has_race ? Resume : local ? DualScreen : Play;
        ImGui::SetItemDefaultFocus();
        ImGui::BeginDisabled(local);
        caption(TX("Circuit"), left, 476 * s, panel_width);
        unsigned choices = courses::count;
#if defined(M2_DISC_SCRIPT) && defined(M2_EXTRA_COURSES)
        // A private/portable install can have the catalogue but no local disc data.
        // The maps are loaded at startup. Keep that same set until restart.
        static const bool complete = course_import::present();
        if (!complete) choices = 3;
#endif
        const int course = pick("##solo-course", track.title, int(shown), int(choices), left, 514 * s, panel_width, 118 * s, true, true);
        aim(Scene::Course);
        if (course != int(shown)) selected_ = unsigned(course), want(Scene::Course, 6);
        ImGui::EndDisabled();
        if (has_race) {
            if (button(TX("Nouvelle course"), second, play_y, half, play_h, kYellowPaint, 50)) action = Play;
        } else if (button(TX("Multijoueur"), second, play_y, half, play_h, kYellowPaint, 54)) action = Multiplayer;
        bool garage_button=false;
#ifdef _WIN32
        garage_button=config!=nullptr && !local;
#endif
        const float third = garage_button ? (panel_width-48*s)/4 : (panel_width-40*s)/3;
        const float row=third+(garage_button?16:20)*s, screens_y=812*s;
#ifdef _WIN32
        if(garage_button && button(TX("Voitures"),left+2*row,screens_y,third,80*s,kYellowPaint,35))
            open_garage(config->garage_car);
#endif
        if (button(TX("Réglages"), left, screens_y, third, 80 * s, kWhitePaint, 36)) action = Settings;
        if (button(TX("Volants"), left + row, screens_y, third, 80 * s, kWhitePaint, 36)) action = Wheels;
        if (button(TX("Quitter"), left + (garage_button?3:2) * row, screens_y, third, 80 * s, kWhitePaint, 36)) action = Quit;
#ifdef _WIN32
        // Optional, so last: the circuit's music, the player's list or a track of the studio.
        if (config) {
            ImGui::BeginDisabled(local);
            caption(TX("Musique de course"), left, 926 * s, panel_width);
            bool &playlist = config->player.enabled;
            const int tracks = int(original_tracks.size()), song = playlist ? 1 : original_track ? 1 + original_track : 0;
            const char *name = playlist ? (song_count_ == 0 ? TX("Liste vide - voir Son") : TX("Ma liste de lecture"))
                             : original_track ? original_tracks[original_track - 1].title : TX("Musique du circuit");
            const int next = pick("##race-music", name, song, 2 + tracks, left, 964 * s, panel_width - 96 * s, choice_h, true);
            if (next != song) {
                playlist = next == 1;
                if (next != 1) original_track = next ? next - 1 : 0; // the list keeps the track, for when it is empty
                action = MusicChanged;
            }
            // the player's own files
            const float fx = left + panel_width - 78 * s;
            at(fx, 966 * s);
            const bool open = ImGui::InvisibleButton("##music-folder", {78 * s, 72 * s}, ImGuiButtonFlags_EnableNav);
            const ImVec2 a = px(fx, 966 * s), b = px(fx + 78 * s, 1038 * s);
            const float down = key(draw, a, b, kWhitePaint, 18 * s, 7 * s, 3 * s, ImGui::IsItemHovered(), ImGui::IsItemActive());
            draw->AddRectFilled({a.x + 19 * s, a.y + 20 * s + down}, {a.x + 38 * s, a.y + 34 * s + down}, tint(kInk), 3 * s);
            draw->AddRectFilled({a.x + 19 * s, a.y + 26 * s + down}, {a.x + 59 * s, a.y + 53 * s + down}, tint(kInk), 4 * s);
            if (focused()) focus_ring(draw, a, b, 18 * s, s);
            if (open || ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
                const auto &directory = config->player.folder(config->music_directory);
                const auto path = FolderPlayer::folder_path(directory);
                if (!open) ImGui::SetTooltip("%s\n%s", TX("Ouvrir le dossier"), path.c_str());
                else if (!open_music_folder(path, directory.empty()))
                    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Daytona Reborn",
                        TX("Dossier inaccessible. Choisis un dossier dans Réglages > Son."), nullptr);
            }
            if (playlist) { // the player's keys, over the scene
                const float strip = std::clamp(w - edge - 60 * s, 200 * s, 600 * s); // a minimised window has no width
                draw->AddRectFilled(px(edge + 30 * s, 184 * s), px(edge + 38 * s + strip, 194 * s + strip * 49 / 363), tint(kWell), 14 * s);
                if (music_strip(*config, body_, px(edge + 34 * s, 188 * s), strip / 363.f)) action = MusicChanged;
            }
            ImGui::EndDisabled();
        }
#else
        (void)original_track, (void)config;
#endif
    }

    // ---- Over the scene: what happened, a new version, the quick switches
    float note_y = 190 * s;
    const float scene = edge + 32 * s, scene_w = w - scene - 24 * s;
    if (!local_seat && !loading && preview) { // the controller in use, at the scene's top
        at(scene, note_y);
        ImGui::Dummy({0, 0});
        if (preview()) action = Wheels;
        if (ImGui::GetItemID() == ImGui::GetID("##controller-preview")) note_y += 132 * s;
    }
    if (message && *message) {
        ImGui::PushFont(body_, 28 * s);
        const float room = std::min(scene_w, 900 * s) - 56 * s;
        const ImVec2 t = ImGui::CalcTextSize(message, nullptr, false, room);
        draw->AddRectFilled(px(scene, note_y), px(scene + t.x + 56 * s, note_y + t.y + 40 * s), tint(kWhite), 20 * s);
        draw->AddRect(px(scene, note_y), px(scene + t.x + 56 * s, note_y + t.y + 40 * s), tint(kRed), 20 * s, 0, 5 * s);
        draw->AddText(nullptr, 0, px(scene + 28 * s, note_y + 20 * s), tint(kInk), message, nullptr, room);
        ImGui::PopFont();
        note_y += t.y + 64 * s;
    }
    if (!loading && (quick_.shadows || quick_.smooth)) {
        // The effects players change most, without opening the settings.
        struct Chip { const char *label; bool *value; bool usable; };
        const Chip chips[] = {
            {TX("Ombres"), quick_.shadows, quick_.ready},
            {TX("Lumière du ciel"), quick_.sky, quick_.ready && quick_.shadows && *quick_.shadows},
            {TX("Lissage 120 i/s"), quick_.smooth, quick_.ready},
        };
        int count = 0;
        for (const Chip &c : chips) count += c.value != nullptr;
        // Side by side, or one above the other in a narrow scene.
        const bool stacked = scene_w < 820 * s;
        const float bw = std::min(scene_w, stacked ? 520 * s : 860 * s), cell = bw / count;
        const float bh = stacked ? (90 + 84 * count) * s : 214 * s, x0 = w - 28 * s - bw, y0 = h - 24 * s - bh;
        draw->AddRectFilled(px(x0, y0), px(x0 + bw, y0 + bh), tint(IM_COL32(6, 48, 127, 255)), 26 * s);
        draw->AddRect(px(x0, y0), px(x0 + bw, y0 + bh), tint(kWellEdge), 26 * s, 0, 4 * s);
        label(draw, body_, 26 * s, view->Pos.x + x0 + 28 * s, view->Pos.y + y0 + 38 * s, tint(kWhite), TX("Pris en compte au prochain lancement du jeu"), bw - 56 * s);
        int i = 0;
        for (const Chip &c : chips) {
            if (!c.value) continue;
            const float x = stacked ? x0 + 28 * s : x0 + cell * i, y = y0 + (stacked ? 74 + 84 * i : 72) * s;
            const float sx = stacked ? x : x + (cell - kSwitchW * s) / 2;
            at(sx, y);
            ImGui::PushID(c.label);
            ImGui::BeginDisabled(!c.usable);
            if (ImGui::InvisibleButton("quick", {kSwitchW * s, kSwitchH * s}, ImGuiButtonFlags_EnableNav)) {
                *c.value = !*c.value;
                quick_changed_ = true;
            }
            const bool on = c.usable && *c.value;
            slide_switch(draw, px(sx, y), body_, on, travel(ImGui::GetItemID(), on), s, false);
            if (focused()) focus_ring(draw, {px(sx, y).x - 4 * s, px(sx, y).y - 4 * s}, {px(sx, y).x + (kSwitchW + 4) * s, px(sx, y).y + (kSwitchH + 4) * s}, 35 * s, s);
            if (stacked) label(draw, body_, 28 * s, view->Pos.x + sx + (kSwitchW + 22) * s, view->Pos.y + y + 31 * s, tint(kWhite), c.label, bw - (kSwitchW + 78) * s);
            else label(draw, body_, 28 * s, view->Pos.x + x + cell / 2, view->Pos.y + y + 100 * s, tint(kWhite), c.label, cell - 20 * s, true);
            ImGui::EndDisabled();
            ImGui::PopID();
            ++i;
        }
        // Immediate colour controls are separate from the next-launch switches.
        if (show_grade) {
            const float top = y0 - grade_space;
            const float pane_h = grade_space - 14 * s;
            const float margin = 21 * s;
            const float preset_w = stacked ? (bw - 3 * margin) * .40f : 158 * s;
            const float adjust_w = stacked ? bw - preset_w - 3 * margin : 208 * s;
            const float preset_x = x0 + bw - 2 * margin - adjust_w - preset_w;
            const float button_y = top + (stacked ? 62 : 17) * s;
            const float label_w = stacked ? bw - margin * 2 : preset_x - x0 - 2 * margin;
            const float left_x = view->Pos.x + x0 + margin;
            const int level = *quick_.native_level;
            const bool active = level > 0 && quick_.applied_level == level;
            const std::string status = quick_.applied_level < 0 ? TX("Indisponible") :
                !level ? TX("Désactivé") : active ? std::to_string(level) + " %" :
                std::string(TX("Pause")) + " · " + std::to_string(level) + " %";
            draw->AddRectFilled(px(x0, top), px(x0 + bw, top + pane_h), tint(kWell), 26 * s);
            draw->AddRect(px(x0, top), px(x0 + bw, top + pane_h), tint(kWellEdge), 26 * s, 0, 4 * s);
            label(draw, display_, 31 * s, left_x, view->Pos.y + top + (stacked ? 32 : 36) * s, tint(kWhite),
                  TX("Éclat color natif"), stacked ? label_w * .60f : label_w);
            label(draw, body_, 28 * s, left_x + (stacked ? label_w * .63f : 0),
                  view->Pos.y + top + (stacked ? 32 : 75) * s, tint(active ? kYellow : kPale),
                  status.c_str(), stacked ? label_w * .37f : label_w);
            ImGui::PushID("native-quick");
            ImGui::BeginDisabled(quick_.applied_level < 0);
            if (button("60 %", preset_x, button_y, preset_w, 72 * s,
                       active && level == 60 ? kGreenPaint : kYellowPaint, 34)) {
                *quick_.native_level = 60;
                quick_changed_ = true;
            }
            ImGui::EndDisabled();
            if (button(TX("Ajuster"), preset_x + preset_w + margin, button_y, adjust_w, 72 * s, kWhitePaint, 31))
                action = AdjustGrade;
            ImGui::PopID();
        }
    }
#ifndef M2_MOBILE
    if (update_shown) {
        const bool band = update_w > 0;
        const float wide = band ? update_w : std::min(scene_w, update_text_w + 124 * s);
        const float x = band ? update_x : scene, y = band ? 42 * s : note_y;
        const ImVec2 a = px(x, y), b = px(x + wide, y + 84 * s);
        ImGui::BeginDisabled(update_busy_);
        at(x, y);
        if (ImGui::InvisibleButton("##update", {wide, 84 * s}, ImGuiButtonFlags_EnableNav)) action = Update;
        const float down = key(draw, a, b, kGreenPaint, 84 * 0.28f * s, 8 * s, 4 * s, ImGui::IsItemHovered(), ImGui::IsItemActive());
        const float ix = a.x + 50 * s, iy = (a.y + b.y) / 2 + down; // an arrow coming down into its tray
        const ImU32 white = tint(kWhite);
        draw->AddRectFilled({ix - 5 * s, iy - 21 * s}, {ix + 5 * s, iy - 2 * s}, white);
        draw->AddTriangleFilled({ix - 15 * s, iy - 4 * s}, {ix + 15 * s, iy - 4 * s}, {ix, iy + 11 * s}, white);
        draw->AddRectFilled({ix - 20 * s, iy + 15 * s}, {ix + 20 * s, iy + 21 * s}, white);
        label(draw, body_, 34 * s, a.x + 88 * s, iy, white, update_text, wide - 116 * s);
        if (focused()) focus_ring(draw, a, b, 84 * 0.28f * s, s);
        ImGui::EndDisabled();
    }
#endif
    const char *language = nullptr;
    if (!local_seat) {
        ImGui::BeginDisabled(loading);
        language = language_menu(draw, px(language_x, 42 * s), px(language_x + language_w, 126 * s), body_, s);
        ImGui::EndDisabled();
    }
    ImGui::End();
    ImGui::PopStyleVar(3);
    if (language) { // once everything is drawn: the texts of this frame are gone after it
        i18n::set(language);
        language_changed_ = true;
    }
    return action;
}

const char *hdr10_status_text(bool active, bool requested, const std::string &reason) {
    if (active) return "HDR10";
    if (!requested) return "SDR";
    if (reason.find("Direct3D 12") != std::string::npos)
        return TX("SDR (HDR10 : Direct3D 12 requis, redémarrer le jeu)");
    if (reason.find("not in HDR") != std::string::npos)
        return TX("SDR (HDR désactivé dans Windows pour cet écran)");
    if (reason.find("refused") != std::string::npos)
        return TX("SDR (HDR10 refusé par l'écran ou le pilote)");
    return TX("SDR (HDR10 indisponible)");
}

} // namespace app
