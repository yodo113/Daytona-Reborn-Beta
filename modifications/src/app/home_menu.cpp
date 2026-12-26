#include "app/dvc.h"
#include "app/home_menu.h"
#include "app/i18n.h"
#include "app/music_cue.h"

#include "imgui.h"
#include <SDL3/SDL_stdinc.h>
#ifdef _WIN32
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_messagebox.h>
#include <SDL3/SDL_process.h>
#include "app/config.h"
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
    const ImU32 mint=color({.52f,.98f,.81f,1}), white=color({.94f,.98f,1,1});
    const ImU32 dim=color({.55f,.69f,.74f,1}), ink=color({.03f,.11f,.14f,1});
    const ImU32 icon=panel.enabled ? mint : dim;
    f.fill(0,0,363,49,color({.04f,.11f,.16f,.96f}),5);
    ImGui::SetCursorScreenPos(f.p(127,0));
    ImGui::PushStyleColor(ImGuiCol_Button,ImVec4(.09f,.21f,.28f,1));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,ImVec4(.14f,.34f,.40f,1));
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
        if (active) f.fill(cx-15,2,30,24,mint,4);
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

void HomeMenu::init() {
    auto *atlas = ImGui::GetIO().Fonts;
    auto *fallback = atlas->AddFontDefaultVector();
    i18n::add_fonts(); // CJK, Arabic and Cyrillic glyphs merged into it (the launcher's font)
    display_ = body_ = fallback;
#ifdef _WIN32
    if (const char *windows = std::getenv("WINDIR")) { // the CRT ignores case: Explorer passes "windir"
        const std::string folder = std::string(windows) + "/Fonts/";
        const std::string headline = folder + "bahnschrift.ttf", body = folder + "segoeuib.ttf";
        if (std::ifstream(headline, std::ios::binary))
            if (auto *font = atlas->AddFontFromFileTTF(headline.c_str())) {
                display_ = font;
                i18n::add_fonts(); // translated headings also use the display font
            }
        if (std::ifstream(body, std::ios::binary))
            if (auto *font = atlas->AddFontFromFileTTF(body.c_str())) {
                body_ = font;
                i18n::add_fonts(); // and into the menu's text
            }
    }
#endif
}

HomeMenu::Action HomeMenu::draw(bool has_race, bool loading, bool night, const char *message, float opacity, const std::function<bool()> &preview, int local_seat, int &original_track, int local_players, Config *config) {
    const auto *view = ImGui::GetMainViewport();
    const float w = view->Size.x, h = view->Size.y;
#ifndef _WIN32
    (void)night;
    (void)original_track;
    (void)config;
#endif
    // Large text first (players without their glasses, 25/12): the panel is
    // 600 units wide and nothing in it is smaller than 19 units, 28 px at 1440p.
    constexpr float panel = 600.f, content = 890.f;
    const float scale = std::max(0.13f, std::min(h / 958.f, w / 980.f));
    const float left = std::max(w * 0.052f, 31.f * scale);
    const float top = std::max(16.f * scale, (h - (51.f + content) * scale) * 0.5f);
    const float panel_width = panel * scale;
    const auto px = [&](float x, float y) { return ImVec2(view->Pos.x + x, view->Pos.y + y); };
    ImGui::SetNextWindowPos(view->Pos);
    ImGui::SetNextWindowSize(view->Size);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, opacity);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.f * scale);
    ImGui::Begin("Daytona accueil", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar);
    auto *draw = ImGui::GetWindowDrawList();
    const auto color = [](ImVec4 value) { return ImGui::GetColorU32(value); };
    const ImU32 ice = color({0.63f,0.83f,0.93f,1}), cream = color({0.96f,0.98f,1,1});
    const ImU32 mint = color({0.48f,0.98f,0.79f,1}), subdued = color({0.68f,0.77f,0.82f,1});
    auto text = [&](ImFont *font, float size, float x, float y, ImU32 tint, const char *label) {
        ImGui::PushFont(font, size * scale);
        draw->AddText(px(x,y), tint, label);
        ImGui::PopFont();
    };
    auto at = [&](float x, float y) { ImGui::SetCursorScreenPos(px(x,y)); };
    // The size, at most `size`, at which the label holds in `room` (pixels):
    // a long translation gets smaller instead of being cut.
    auto fitted = [&](ImFont *font, float size, const char *label, float room) {
        ImGui::PushFont(font, size * scale);
        const float wide = ImGui::CalcTextSize(label, nullptr, true).x;
        ImGui::PopFont();
        return wide > room ? size * room / wide : size;
    };
    auto line = [&](ImFont *font, float size, float x, float y, ImU32 tint, const char *label, float room) {
        const float fit = fitted(font, size, label, room);
        text(font, fit, x, y + (size - fit) * 0.5f * scale, tint, label);
    };
    auto button = [&](const char *label, float x, float y, float width, float height, bool primary, float font_size = 0.f) {
        at(x,y);
        ImGui::PushFont(body_, fitted(body_, font_size > 0 ? font_size : primary ? 34.f : 24.f, label, width - 16 * scale) * scale);
        ImGui::PushStyleColor(ImGuiCol_Button, primary ? ImVec4(0.57f,0.98f,0.80f,1) : ImVec4(0.12f,0.25f,0.34f,0.95f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, primary ? ImVec4(0.78f,1,0.90f,1) : ImVec4(0.14f,0.34f,0.40f,0.95f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.34f,0.70f,0.64f,1));
        ImGui::PushStyleColor(ImGuiCol_Text, primary ? ImVec4(0.025f,0.12f,0.14f,1) : ImVec4(0.91f,0.97f,1,1));
        ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(1,0.79f,0.39f,1));
        const bool clicked = ImGui::Button(label, {width,height});
        ImGui::PopStyleColor(5);
        ImGui::PopFont();
        return clicked;
    };
    // A list in the same large type: open like BeginCombo, end_list() if it
    // is, then always end_combo().
    // Only the closed box's text shrinks to its room; the open list keeps its size.
    auto combo = [&](const char *id, const char *shown_text, float x, float y, float width, float height, float size) {
        at(x, y);
        const float fit = fitted(body_, size, shown_text, width - height - 24*scale);
        ImGui::PushFont(body_, fit * scale);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12*scale, (height - fit*scale) * 0.5f));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(std::round(8*scale), std::round(10*scale)));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(std::round(12*scale), std::round(10*scale)));
        ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(1,0.79f,0.39f,1));
        ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.04f,0.10f,0.15f,1)); // nothing shows through the open list
        ImGui::SetNextItemWidth(width);
        const bool open = ImGui::BeginCombo(id, shown_text, ImGuiComboFlags_HeightLargest);
        if (open) ImGui::PushFont(body_, std::round(size * scale)); // whole pixels: a fraction would show a scrollbar
        return open;
    };
    auto end_list = [] {
        ImGui::PopFont();
        ImGui::EndCombo();
    };
    auto end_combo = [] {
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(3);
        ImGui::PopFont();
    };
    const float third = (panel_width - 24*scale) / 3;
    (void)combo, (void)end_list, (void)end_combo; // no list without the extra courses outside Windows
    {   // the panel's own shade: the text stays readable over a bright picture
        const float edge = left + panel_width + 24 * scale, fade = 130 * scale;
        const ImU32 shade = color({0.02f,0.05f,0.08f,0.62f}), clear = color({0.02f,0.05f,0.08f,0});
        draw->AddRectFilled(px(0,0), px(edge,h), shade);
        draw->AddRectFilledMultiColor(px(edge,0), px(edge+fade,h), shade, clear, clear, shade);
        draw->AddRectFilledMultiColor(px(0,h-150*scale), px(w,h), clear, clear, shade, shade);
    }
    draw->AddRectFilled(px(left,top+10*scale), px(left+31*scale,top+13*scale), mint);
    line(body_, 23.5f, left+43*scale, top, ice, TX("M O D E L   2    /    É D I T I O N   P C"), panel_width-43*scale);
    text(display_, 72, left-3*scale, top+18*scale, cream, "DAYTONA");
    line(body_, 23.5f, left+322*scale, top+57*scale, mint, "A R C A D E   N A T I V E", panel_width-322*scale);
    line(body_, 24, left, top+100*scale, cream, local_seat ? (local_seat == 1 ? TX("Joueur 1") : local_seat == 2 ? TX("Joueur 2") : TX("Joueur 3")) : loading ? (loading_line_.empty() ? TX("Préparation de la course...") : loading_line_.c_str()) : players_ > 1 ? TX("Multijoueur local") : TX("Course solo"), panel_width);
    const unsigned shown = layout();
    const auto &track = courses::all[shown];
    if (loading || local_seat) line(display_, 42, left, top+128*scale, ice, track.title, panel_width); // else the course list shows it
    const int length = std::clamp(game_length_, 0, 2);
    const char *formulas[] = {TXL("Normale"), "Grand Prix", TXL("Endurance")};
    const std::string race_length = TXF("%s · %d tours", formulas[length], track.laps[length]);

    const Screen screen = loading ? Screen::Loading : has_race ? Screen::Paused : Screen::Ready;
    const bool focus_primary = screen != screen_;
    // Direct launches and mouse selections leave keyboard navigation hidden.
    // Enter and A need a visible nav cursor to activate Resume or Play after a race.
    if (focus_primary && (screen == Screen::Paused ||
                          (screen == Screen::Ready && screen_ == Screen::Loading)))
        ImGui::SetNavCursorVisible(true);
    screen_ = screen;
    Action action = Stay;
    const float row = top + 521.f * scale;
    if (loading && local_seat && !loading_line_.empty()) {
        line(body_, 26, left, row-46*scale, cream, loading_line_.c_str(), panel_width);
        if (focus_primary) ImGui::SetKeyboardFocusHere();
        if (button(TX("Quitter"),left,row,panel_width,68*scale,true)) action = Quit;
        ImGui::SetItemDefaultFocus();
    } else if (loading) {
        const float phase = float(ImGui::GetTime() * 0.72 - int(ImGui::GetTime() * 0.72));
        draw->AddRectFilled(px(left,row), px(left+panel_width,row+4*scale), color({0.19f,0.32f,0.34f,1}));
        const float progress = phase * (panel_width - 68 * scale);
        draw->AddRectFilled(px(left+progress,row), px(left+progress+68*scale,row+4*scale), mint);
        if (focus_primary) ImGui::SetKeyboardFocusHere();
        if (local_seat) line(body_,26,left,row-46*scale,cream,(local_players == 3 ? TX("Préparation de la course à trois…") : TX("Préparation de la course à deux…")),panel_width);
        if (button(local_seat ? (local_players == 3 ? TX("Quitter") : TX("Quitter la course à deux")) : TX("Retour"),left,row+24*scale,panel_width,68*scale,false,28.f))
            action = local_seat ? Quit : Cancel;
        ImGui::SetItemDefaultFocus();
    } else if (local_seat) {
        if (button(TX("Reprendre"),left,row,panel_width,68*scale,true)) action = Resume;
        if (button((local_players == 3 ? TX("Quitter") : TX("Quitter la course à deux")),left,row+78*scale,panel_width,58*scale,false,28.f)) action = Quit;
    } else {
        // Top to bottom: how to race, the course right above Play and
        // Multiplayer side by side, the other screens, and the music (25/12).
        const float mode_y = top + 131*scale, switch_y = mode_y + 85*scale, course_y = switch_y + 101*scale;
        const float play_y = course_y + 84*scale, seats_y = play_y + 116*scale;
        const float screens_y = seats_y + 64*scale, tune = screens_y + 82*scale;
        (void)seats_y, (void)tune; // local players and music: Windows only
        const float half = (panel_width - 14*scale) * 0.5f, second = left + half + 14*scale;
        line(body_, 23.5f, left, mode_y - 3*scale, subdued,
             has_race ? TX("Mode de la prochaine course") : TX("Mode de jeu (cliquer à nouveau : durée)"), panel_width);
        // The race button shows its length; pressed again, the next length.
        // Enabled in local multiplayer too: every player gets the same laps.
        const std::string race_label = race_length + "##race-length";
        if (button(race_label.c_str(),left,mode_y+27*scale,half,50*scale,
                   players_ > 1 || mode_==rt::RaceMode::Normal,24.f)) {
            if (players_ > 1 || mode_ == rt::RaceMode::Normal) {
                game_length_ = (length + 1) % 3;
                length_changed_ = true;
            }
            mode_ = rt::RaceMode::Normal;
        }
        ImGui::BeginDisabled(players_ > 1);
        if (button(TX("Time Attack"),second,mode_y+27*scale,half,50*scale,
                   players_ == 1 && mode_==rt::RaceMode::TimeAttack,24.f))
            mode_ = rt::RaceMode::TimeAttack;
        // One switch for the gearbox, one for day or night: each shows the
        // active choice in large type, a press changes it (the arrows say so).
        auto toggle = [&](const char *id, const char *label, const char *state, float x, float y, float width) {
            at(x, y);
            const float height = 80 * scale;
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.12f,0.25f,0.34f,0.95f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.14f,0.34f,0.40f,0.95f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.34f,0.70f,0.64f,1));
            ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(1,0.79f,0.39f,1));
            const bool clicked = ImGui::Button(id, {width, height});
            ImGui::PopStyleColor(4);
            const ImVec2 a = px(x, y);
            line(body_, 23.5f, x + 14*scale, y + 5*scale, subdued, label, width - 28*scale);
            // the state in large type, smaller only if it would reach the arrows
            line(display_, 36, x + 14*scale, y + 34*scale, cream, state, width - 74*scale);
            // two arrows, one each way: the switch
            const float cx = a.x + width - 26*scale, cy = a.y + 54*scale, r = 9*scale;
            draw->AddLine({cx - r, cy - 5*scale}, {cx + r, cy - 5*scale}, mint, 2.5f*scale);
            draw->AddTriangleFilled({cx + r + 5*scale, cy - 5*scale}, {cx + r - 2*scale, cy - 11*scale}, {cx + r - 2*scale, cy + 1*scale}, mint);
            draw->AddLine({cx - r, cy + 6*scale}, {cx + r, cy + 6*scale}, mint, 2.5f*scale);
            draw->AddTriangleFilled({cx - r - 5*scale, cy + 6*scale}, {cx - r + 2*scale, cy}, {cx - r + 2*scale, cy + 12*scale}, mint);
            return clicked;
        };
        const bool manual = players_ == 1 && transmission_ == rt::RaceTransmission::Manual;
#ifdef _WIN32
        const float gearbox = half;
#else
        const float gearbox = panel_width;
#endif
        if (toggle("##gearbox", has_race ? TX("Boîte de la prochaine course") : TX("Boîte de vitesses"),
                   manual ? TX("Manuelle") : TX("Automatique"), left, switch_y, gearbox))
            transmission_ = manual ? rt::RaceTransmission::Automatic : rt::RaceTransmission::Manual;
#ifdef _WIN32
        ImGui::BeginDisabled(courses::extra(shown));
        if (toggle("##daynight", TX("Ambiance de la course"), (players_ == 1 && night && !courses::extra(shown)) ? TX("Nuit") : TX("Jour"), second, switch_y, half))
            action = night ? Day : Night;
        ImGui::EndDisabled();
#endif
        ImGui::EndDisabled();
        if (focus_primary) ImGui::SetKeyboardFocusHere();
        const std::string play = std::string(TX("Jouer")) + "###play"; // one identity in every language
        if (button(has_race ? TX("Reprendre") : play.c_str(),left,play_y,half,98*scale,true,38.f))
            action = has_race ? Resume : players_ > 1 ? DualScreen : Play;
        ImGui::SetItemDefaultFocus();
        ImGui::BeginDisabled(players_ > 1);
        if (courses::count > 3 && players_ == 1) {
            const auto label = [](unsigned i) {
                return "0" + std::to_string(i + 1) + "   " + courses::all[i].title;
            };
            if (combo("##solo-course", label(shown).c_str(), left, course_y, panel_width, 72*scale, 36.f)) {
                for (unsigned i = 0; i < courses::count; ++i) {
                    if (i == 3) ImGui::SeparatorText("Dreamcast");
                    if (ImGui::Selectable(label(i).c_str(), shown == i)) selected_ = i;
                    if (shown == i) ImGui::SetItemDefaultFocus();
                }
                end_list();
            }
            end_combo();
        } else {
            if (button("01",left+0*(third+12*scale),course_y,third,72*scale,shown==0,32.f)) selected_ = 0;
            if (button("02",left+1*(third+12*scale),course_y,third,72*scale,shown==1,32.f)) selected_ = 1;
            if (button("03",left+2*(third+12*scale),course_y,third,72*scale,shown==2,32.f)) selected_ = 2;
        }
        ImGui::EndDisabled();
        if (has_race) {
            if (button(TX("Nouvelle course"),second,play_y,half,98*scale,false,38.f)) action = Play;
        } else if (button(TX("Multijoueur"),second,play_y,half,98*scale,true,38.f)) action = Multiplayer;
        if (button(TX("Réglages"),left+0*(third+12*scale),screens_y,third,54*scale,false)) action = Settings;
        if (button(TX("Volants"),left+1*(third+12*scale),screens_y,third,54*scale,false)) action = Wheels;
        if (button(TX("Quitter"),left+2*(third+12*scale),screens_y,third,54*scale,false)) action = Quit;
#ifdef _WIN32
        if (!has_race) {
            const char *choices[] = {TX("1 joueur (solo)"), TX("2 joueurs en local"), TX("3 joueurs en local (expérimental)")};
            if (combo("##local-players", choices[players_ - 1], left, seats_y, panel_width, 52*scale, 26.f)) {
                for (int i = 0; i < 3; ++i) {
                    if (ImGui::Selectable(choices[i], players_ == i + 1)) players_ = i + 1;
                    if (players_ == i + 1) ImGui::SetItemDefaultFocus();
                }
                end_list();
            }
            end_combo();
        }
        // optional, so last: the music
        ImGui::BeginDisabled(players_ > 1);
        line(body_,23.5f,left,tune-3*scale,subdued,TX("Musique de course"),panel_width);
        const char *automatic = TX("Musique du circuit");
        bool *playlist = config ? &config->player.enabled : nullptr;
        const bool folder = playlist && *playlist;
        const char *custom = TX("Ma liste de lecture");
        const char *empty = TX("Liste vide - voir Son");
        const char *selected = original_track ? original_tracks[original_track-1].title : automatic;
        if (folder) selected = song_count_ == 0 ? empty : custom;
        const float music_width = config ? panel_width - 58*scale : panel_width;
        if (combo("##race-music", selected, left, tune+27*scale, music_width, 42*scale, 24.f)) {
            if (ImGui::Selectable(automatic,!folder && original_track==0)) {
                if (playlist) *playlist=false;
                original_track=0;
                action=MusicChanged;
            }
            if (playlist && ImGui::Selectable(custom,folder)) {
                *playlist=true;
                action=MusicChanged;
            }
            if (playlist) ImGui::SetItemTooltip("%s",TX("Choisir le dossier dans Réglages > Son"));
            ImGui::SeparatorText(TX("Créations Retro Upgrade Atelier"));
            for (unsigned i=0;i<original_tracks.size();++i) {
                if (ImGui::Selectable(original_tracks[i].title,!folder && original_track==int(i)+1)) {
                    if (playlist) *playlist=false;
                    original_track=int(i)+1;
                    action=MusicChanged;
                }
            }
            end_list();
        }
        end_combo();
        if (config) {
            const bool open = button("##music-folder",left+552*scale,tune+27*scale,48*scale,42*scale,false);
            const music_display::Face folder_icon{draw,px(left+552*scale,tune+31*scale),scale*1.28f};
            folder_icon.fill(8,5,9,5,mint,1.5f);
            folder_icon.fill(8,7,22,13,mint,1.5f);
            folder_icon.fill(10,9,18,2,color({.08f,.22f,.26f,1}));
            if (open || ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
                const auto &directory = config->player.folder(config->music_directory);
                const auto path = FolderPlayer::folder_path(directory);
                if (!open) ImGui::SetTooltip("%s\n%s",TX("Ouvrir le dossier"),path.c_str());
                else if (!open_music_folder(path,directory.empty()))
                    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Daytona Reborn",
                        TX("Dossier inaccessible. Choisis un dossier dans Réglages > Son."),nullptr);
            }
            if (music_strip(*config,body_,px(left,tune+77*scale),panel_width/363.f)) action=MusicChanged;
        }
        ImGui::EndDisabled();
#elif defined(RUA_MAC018)
        if (config && button(TX("Ma musique (MP3)"),left,seats_y,panel_width,48*scale,false)) action=PersonalMusic;
#endif
    }
    if (message && *message) {
        at(left, local_seat || loading ? row + (loading ? 104.f : 312.f)*scale : top + 838*scale);
        ImGui::PushFont(body_, 23.5f*scale);
        ImGui::PushTextWrapPos(left + panel_width);
        ImGui::TextColored({1,0.74f,0.45f,1}, "%s", message);
        ImGui::PopTextWrapPos();
        ImGui::PopFont();
    }
    const float bottom = h - 51 * scale;
    float chips_top = bottom - 14 * scale; // the logo goes above the quick switches
    if (!loading && (quick_.shadows || quick_.smooth)) {
        // Quick switches, at the bottom right over the scene: the effects
        // players change most, without opening the settings.
        struct Chip { const char *label; bool *value; bool usable; };
        const Chip chips[] = {
            {TX("Ombres"), quick_.shadows, quick_.ready},
            {TX("Lumière du ciel"), quick_.sky, quick_.ready && quick_.shadows && *quick_.shadows},
            {TX("Lissage 120 i/s"), quick_.smooth, quick_.ready},
        };
        // On one line, or one above the other when the window is too narrow.
        const float room = w - 2 * left - panel_width - 30 * scale;
        const float pad = 16 * scale, gap = 10 * scale, ch = 50 * scale, mark_w = 24 * scale;
        float size = 23.f, total = 0, widest = 0;
        int count = 0;
        const auto width_of = [&](const char *label) { return ImGui::CalcTextSize(label).x + 2 * pad + mark_w; };
        ImGui::PushFont(body_, size * scale);
        for (const Chip &c : chips)
            if (c.value) total += width_of(c.label) + gap, widest = std::max(widest, width_of(c.label)), ++count;
        ImGui::PopFont();
        total -= gap;
        const bool stacked = total > room;
        if (stacked) {
            const float fixed = 2 * pad + mark_w;
            if (widest > room) size *= std::max(0.5f, (room - fixed) / (widest - fixed)), widest = room;
            total = widest;
        }
        const float first = bottom - 14 * scale - (stacked ? count : 1) * (ch + gap) + gap;
        chips_top = first;
        ImGui::PushFont(body_, size * scale);
        float x = w - left - total, y = first;
        for (const Chip &c : chips) {
            if (!c.value) continue;
            const float cw = stacked ? widest : width_of(c.label);
            const bool on = c.usable && *c.value;
            at(x, y);
            ImGui::PushID(c.label);
            ImGui::BeginDisabled(!c.usable);
            ImGui::PushStyleColor(ImGuiCol_Button, on ? ImVec4(0.57f,0.98f,0.80f,0.95f) : ImVec4(0.05f,0.12f,0.17f,0.78f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, on ? ImVec4(0.78f,1,0.90f,1) : ImVec4(0.14f,0.34f,0.40f,0.95f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.34f,0.70f,0.64f,1));
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0,0,0,0)); // drawn below, after the mark
            ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(1,0.79f,0.39f,1));
            if (ImGui::Button(c.label, {cw, ch})) *c.value = !*c.value, quick_changed_ = true;
            ImGui::PopStyleColor(5);
            ImGui::EndDisabled();
            ImGui::PopID();
            const ImU32 ink = on ? color({0.025f,0.12f,0.14f,1}) : c.usable ? cream : color({0.55f,0.62f,0.66f,1});
            const ImVec2 mark = px(x + pad + 8 * scale, y + ch / 2);
            if (on) draw->AddCircleFilled(mark, 7 * scale, ink);
            else draw->AddCircle(mark, 7 * scale, ink, 0, 2 * scale);
            draw->AddText(px(x + pad + mark_w, y + (ch - ImGui::GetFontSize()) / 2), ink, c.label);
            if (stacked) y += ch + gap;
            else x += cw + gap;
        }
        ImGui::PopFont();
        // what they need, or when they apply: right-aligned above them, on a dark band
        const char *note = quick_.ready ? TX("Pris en compte au prochain lancement du jeu") : TX("Demande le rendu Matériel (Réglages > Affichage)");
        const float note_size = fitted(body_, 23.5f, note, room - 24 * scale);
        ImGui::PushFont(body_, note_size * scale);
        const float note_w = ImGui::CalcTextSize(note).x;
        ImGui::PopFont();
        chips_top = first - 42 * scale;
        draw->AddRectFilled(px(w - left - note_w - 24 * scale, chips_top), px(w - left, chips_top + 34 * scale),
                            color({0.03f,0.08f,0.12f,0.80f}), 5 * scale);
        text(body_, note_size, w - left - note_w - 12 * scale, chips_top + (34 - note_size) * 0.5f * scale, cream, note);
    }
    if (logo_ && !local_seat) { // the channel's mark, bottom right above the quick switches
        const float d = 88 * scale;
        const ImVec2 a = px(w - left - d, chips_top - 14 * scale - d);
        const ImVec2 z = {a.x + d, a.y + d};
        // the billboard's cycle (its two logos, green then orange, each
        // giving way to the other through the flame), ten times slower than
        // on the billboard (0.96 s there): each logo held about 3.5 s
        constexpr double period = 9.6;
        const int frame = int(std::fmod(ImGui::GetTime(), period) / period * logo_frames_) % logo_frames_;
        const int rows = (logo_frames_ + logo_columns_ - 1) / logo_columns_;
        const float cw = 1.f / logo_columns_, chh = 1.f / rows, inset = 0.035f;
        const float u = (frame % logo_columns_) * cw, v = (frame / logo_columns_) * chh;
        draw->AddImageRounded(logo_, a, z, {u + inset * cw, v + inset * chh}, {u + (1 - inset) * cw, v + (1 - inset) * chh},
                              IM_COL32_WHITE, d * 0.5f);
        draw->AddCircle({a.x + d / 2, a.y + d / 2}, d / 2, color({0.72f,0.85f,0.91f,0.45f}), 0, 1.5f * scale);
    }
    draw->AddLine(px(left,bottom), px(w-left,bottom), color({0.72f,0.85f,0.91f,0.38f}), scale);
    const char *players_label = (local_seat ? local_players : players_) == 3 ? TX("TROIS JOUEURS") : (local_seat || players_ == 2) ? TX("DEUX JOUEURS   /   DEUX ÉCRANS") : TX("1 joueur (solo)");
    std::string about = players_label;
#ifdef M2_GAME_VERSION
    about += "   /   VERSION " M2_SHOWN_VERSION; // la version du jeu, apres le mode (07/12)
#endif
    const auto ratio = ImGui::GetIO().DisplayFramebufferScale;
    std::string mode=hdr10_status_text(hdr_,hdr_requested_,hdr_reason_);
    if(vibrance::active()) mode+="   /   RTX Dynamic Vibrance "+std::to_string(vibrance::intensity)+" %";
    const std::string display = TXF("%s   /   %d × %d", mode.c_str(),
                                    int(w*ratio.x), int(h*ratio.y));
    // Both ends of the bottom line at the same size, reduced together if they would meet.
    const float footer_size = fitted(body_, 23.5f, (about + "      " + display).c_str(), w - 2 * left);
    ImGui::PushFont(body_, footer_size * scale);
    const float display_w = ImGui::CalcTextSize(display.c_str()).x;
    ImGui::PopFont();
    text(body_, footer_size, left, bottom+12*scale, cream, about.c_str());
    text(body_, footer_size, w-left-display_w, bottom+12*scale, cream, display.c_str());
    if (!local_seat && !loading && preview && preview()) action = Wheels;
    ImGui::End();
    ImGui::PopStyleVar(3);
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
