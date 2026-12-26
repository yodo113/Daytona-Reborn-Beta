#include "app/dvc.h"
#include "app/choix.h"
#include "app/launcher.h"
#include "app/hud_editor.h"
#include "app/music_labels.h"
#include "app/hdr_shadow.h"
#include "app/i18n.h"
#include "app/rom_file.h"
#ifdef SDL_PLATFORM_IOS
#include "rom_picker.h"
#endif
#include "runtime/game_loop.h"
#include "runtime/pc_solo.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>

namespace app {

namespace {

std::string mode_key(const SDL_DisplayMode &m) {
    char s[64];
    if (m.pixel_density == 1.0f) std::snprintf(s, sizeof s, "%dx%d@%.3f", m.w, m.h, double(m.refresh_rate));
    else std::snprintf(s, sizeof s, "%dx%d@%.3f*%.2f", m.w, m.h, double(m.refresh_rate), double(m.pixel_density));
    return s;
}

std::string mode_label(const SDL_DisplayMode &m) {
    char s[64];
    std::snprintf(s, sizeof s, "%d x %d, %.2f Hz%s", m.w, m.h, double(m.refresh_rate), m.pixel_density == 1.0f ? "" : " (HiDPI)");
    return s;
}

} // namespace

void apply_fullscreen_mode(SDL_Window *window, const std::string &key) {
    int w = 0, h = 0;
    float hz = 0, density = 1;
    SDL_DisplayMode mode;
    if (!key.empty() && std::sscanf(key.c_str(), "%dx%d@%f*%f", &w, &h, &hz, &density) >= 3 &&
        SDL_GetClosestFullscreenDisplayMode(SDL_GetDisplayForWindow(window), w, h, hz, density > 1, &mode))
        SDL_SetWindowFullscreenMode(window, &mode);
    else
        SDL_SetWindowFullscreenMode(window, nullptr); // borderless, at the desktop's mode
}

Launcher::Launcher(Config &cfg, SDL_Window *window) : cfg_(cfg), window_(window) {
    std::snprintf(link_next_buf_, sizeof link_next_buf_, "%s", cfg_.link_next.c_str());
    std::snprintf(relay_buf_, sizeof relay_buf_, "%s", cfg_.relay_url.c_str());
#ifdef SDL_PLATFORM_ANDROID
    // Older mobile builds saved the picker result (content://...) directly.
    // Do not reopen such a URI during startup: Android's temporary document
    // grant may be stale, and the picker/JNI path is not part of launcher
    // construction. Ask the user to browse again and import it then.
    if (RomFile::is_content_uri(cfg_.rom_path)) {
        cfg_.rom_path.clear();
        path_buf_[0] = '\0';
        cfg_.save();
        rom_message_ = TX("Choisissez de nouveau le jeu de ROM avec Parcourir.");
        return;
    }
#endif
    std::snprintf(path_buf_, sizeof path_buf_, "%s", cfg_.rom_path.c_str());
    check_rom();
}

void Launcher::check_rom() {
    checks_.clear();
    rom_ok_ = false;
    if (cfg_.rom_path.empty()) {
        rom_message_ = TXF("Choisissez le jeu de ROM %s (.zip ou .7z).", M2_ROMSET);
        return;
    }
    try {
        // Android's picker grants access to a content URI, not a raw /sdcard
        // path. Stage it through SDL's Android reader before the plain-file
        // archive code verifies it. Invalid imports never replace a good copy.
        RomFile selected(cfg_.rom_path);
        checks_ = rt::check_rom_set(selected.path());
        int good = 0;
        for (const auto &c : checks_) good += c.ok;
        const bool verified = !checks_.empty() && good == int(checks_.size());
        if (verified) {
            std::string path = selected.commit();
            // Keep ordinary paths absolute, including the saved Android copy.
            std::error_code ec;
            const auto abs = std::filesystem::absolute(path, ec);
            if (!ec && std::filesystem::exists(abs, ec)) path = abs.lexically_normal().string();
            if (cfg_.rom_path != path) {
                cfg_.rom_path = path;
                std::snprintf(path_buf_, sizeof path_buf_, "%s", path.c_str());
                cfg_.save();
            }
        }
        // Do not enable Start if committing the imported archive failed.
        rom_ok_ = verified;
        if (rom_ok_) rom_message_ = TXF("Les %d fichiers sont vérifiés.", good);
        else rom_message_ = TXF("%d fichiers sur %d absents ou incorrects : ce n'est pas le jeu %s.",
                               int(checks_.size()) - good, int(checks_.size()), M2_ROMSET);
    } catch (const std::exception &e) {
        rom_message_ = e.what();
    }
}

void SDLCALL Launcher::dialog_done(void *self, const char *const *files, int) {
    auto *l = static_cast<Launcher *>(self);
    std::lock_guard<std::mutex> g(l->dialog_mutex_);
    l->dialog_pending_ = false;
    if (files && files[0]) {
        l->dialog_result_ = files[0];
        l->error_.clear();
    } else if (!files) l->error_ = std::string(TX("Choix de la ROM : ")) + SDL_GetError();
}

void Launcher::browse() {
    static SDL_DialogFileFilter filters[2]; // kept until the dialog answers; in the current language
    filters[0] = {TX("Jeu de ROM (zip, 7z)"), "zip;7z"};
    filters[1] = {TX("Tous les fichiers"), "*"};
    dialog_pending_ = true;
#ifdef SDL_PLATFORM_IOS
    ios_browse_rom(window_, dialog_done, this);
#else
    SDL_ShowOpenFileDialog(dialog_done, this, window_, filters, 2, cfg_.rom_path.empty() ? nullptr : cfg_.rom_path.c_str(), false);
#endif
}


namespace {

// The settings' colours, the home's (app/home_menu.cpp): ice, cream and mint
// on a deep blue-green night.
const ImVec4 kIce{0.63f, 0.83f, 0.93f, 1}, kCream{0.96f, 0.98f, 1, 1}, kMint{0.48f, 0.98f, 0.79f, 1};
// Under a slider's white text (5:1), still plain on the dark track.
const ImVec4 kGrab{0.08f, 0.48f, 0.42f, 1};
const ImVec4 kSubdued{0.74f, 0.82f, 0.87f, 1}, kAmber{1, 0.79f, 0.39f, 1};
const ImVec4 kPanel{0.055f, 0.12f, 0.17f, 0.94f}, kField{0.09f, 0.19f, 0.26f, 1}, kFieldHover{0.14f, 0.30f, 0.38f, 1};
constexpr const char *courses[] = {"Beginner", "Advanced", "Expert"};
constexpr int laps[3][3] = {{8, 4, 2}, {20, 10, 5}, {80, 40, 20}};

const char *page_name(Launcher::Page p) {
    switch (p) {
    case Launcher::PageGame: return TX("Jeu");
    case Launcher::PageDisplay: return TX("Image et HUD");
    case Launcher::PageEnhancements: return TX("Améliorations");
    case Launcher::PageControls: return TX("Commandes");
    case Launcher::PageWheels: return TX("Volants");
    case Launcher::PageSound: return TX("Son");
    case Launcher::PageNight: return TX("Nuit");
    case Launcher::PageNetwork: return TX("Multijoueur");
    default: return "";
    }
}

bool page_shown(int p) {
#ifdef M2_MOBILE
    return p != Launcher::PageWheels;
#else
    (void)p;
    return true;
#endif
}


} // namespace

void Launcher::open(Page page) {
    invitation_lobby_ = false;
    if (!page_shown(page)) page = PageGame;
    if (page_ != page) {
#ifndef M2_MOBILE
        if (page_ == PageWheels) wheels_.close();
#endif
        capture_.cancel();
        music_key_ = -1;
        key_conflict_ = false;
        page_ = page;
        page_changed_ = true;
    }
}

void Launcher::open_invitation_lobby() {
    open(PageNetwork);
    invitation_lobby_ = true;
}

void Launcher::leave() {
    invitation_lobby_ = false;
    music_key_ = -1;
    capture_.cancel();
#ifndef M2_MOBILE
    wheels_.close();
#endif
}

void Launcher::change_page(int step) {
    int p = page_;
    do p = (p + step + kNumPages) % kNumPages;
    while (!page_shown(p));
    open(Page(p));
}

// A press of the button bound to gear down (-1) or gear up (+1) on a wheel or
// joystick: its paddles. Not a gamepad's, which has its own shoulders.
bool Launcher::wheel_paddle(const SDL_Event &e, int &step) const {
    if (e.type != SDL_EVENT_JOYSTICK_BUTTON_DOWN || SDL_IsGamepad(e.jbutton.which)) return false;
    SDL_Joystick *j = SDL_GetJoystickFromID(e.jbutton.which);
    if (!j) return false;
    const std::string guid = joystick_guid(j);
    for (int a : {int(GearDown), int(GearUp)}) {
        const JoyInput &b = cfg_.controls.bind[a].joy;
        if (b.kind == JoyInput::Button && b.index == e.jbutton.button && same_model(b.guid, guid)) {
            step = a == GearUp ? 1 : -1;
            return true;
        }
    }
    return false;
}

bool Launcher::handle_event(const SDL_Event &e) {
    if (invitation_lobby_) return false;
    bool changed = false;
#ifndef M2_MOBILE
    if (page_ == PageSound && music_key_ >= 0 && e.type == SDL_EVENT_KEY_DOWN) {
        if (e.key.repeat) return true;
        const auto key = e.key.scancode;
        key_conflict_ = key != SDL_SCANCODE_ESCAPE && cfg_.player.conflict(music_key_, key, cfg_.controls);
        if (!key_conflict_ && key != SDL_SCANCODE_ESCAPE) {
            cfg_.player.keys[music_key_] = key;
            cfg_.save();
        }
        music_key_ = -1;
        return true;
    }
    if (page_ == PageWheels && devices_ && wheels_.handle_event(e, cfg_, *devices_)) return true;
#endif
    const bool used = capture_.handle_event(e, cfg_.controls, changed);
    if (changed) cfg_.save();
    if (used) return true;
    if (capture_.active()) return false;
    int step = 0;
    if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        if (e.gbutton.button == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) step = -1;
        if (e.gbutton.button == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) step = 1;
    } else if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION &&
               (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) {
        const int side = e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
        if (!trigger_held_[side] && e.gaxis.value > 20000) trigger_held_[side] = true, step = side ? 1 : -1;
        else if (trigger_held_[side] && e.gaxis.value < 8000) trigger_held_[side] = false;
        if (!step) return true; // the triggers are the tabs' here, not the sliders'
    } else if (e.type == SDL_EVENT_KEY_DOWN && !ImGui::GetIO().WantTextInput) {
        if (e.key.scancode == SDL_SCANCODE_PAGEUP || e.key.scancode == SDL_SCANCODE_Q) step = -1;
        if (e.key.scancode == SDL_SCANCODE_PAGEDOWN || e.key.scancode == SDL_SCANCODE_E) step = 1;
    } else if (page_ != PageWheels) { // the Wheels page tests the wheel's buttons: its paddles stay there
        wheel_paddle(e, step);
    }
    if (!step) return false;
    change_page(step);
    return true;
}

bool Launcher::keeps_back(const SDL_Event &e) const {
    if (music_key_ >= 0 || capture_.active() || capture_.holding()) return true;
#ifndef M2_MOBILE
    (void)e;
    // The Wheels page: Escape cancels its capture, else leaves; East is a
    // button under test (a wheel seen as a gamepad).
    if (page_ == PageWheels) return wheels_.capturing() || e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
#else
    (void)e;
#endif
    return false;
}

void Launcher::heading(const char *title) {
    ImGui::Spacing();
    ImGui::PushFont(display_, ImGui::GetFontSize() * 1.25f);
    ImGui::PushStyleColor(ImGuiCol_Text, kMint);
    ImGui::TextUnformatted(title);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + 48 * scale_, p.y + 3 * scale_), ImGui::GetColorU32(kMint));
    ImGui::Dummy(ImVec2(0, 8 * scale_));
}

Launcher::Result Launcher::draw(bool game_running, const Devices &devices, bool from_home) {
#ifndef M2_MOBILE
    devices_ = &devices;
#endif
    {
        std::lock_guard<std::mutex> g(dialog_mutex_);
        if (!dialog_result_.empty()) {
            cfg_.rom_path = dialog_result_;
            dialog_result_.clear();
            std::snprintf(path_buf_, sizeof path_buf_, "%s", cfg_.rom_path.c_str());
            cfg_.save();
            check_rom();
        }
    }
    {
        std::lock_guard guard(picker_->lock);
        if (!picker_->problem.empty()) music_problem_=std::exchange(picker_->problem,{});
        if (!picker_->result.empty() || picker_->files) {
            if (!picker_->result.empty()) cfg_.player.directory = std::move(picker_->result);
            cfg_.player.files = std::move(picker_->files);
            music_problem_.clear();
            refresh_music_ = true;
            picker_->result.clear();
            cfg_.player.enabled = true;
            cfg_.save();
        }
    }
    if (!page_shown(page_)) page_ = PageGame;

    Result result = Stay;
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImVec2 pos = vp->WorkPos, size = vp->WorkSize;
#ifdef SDL_PLATFORM_IOS
    SDL_Rect safe{};
    if (SDL_GetWindowSafeArea(window_, &safe) && safe.w > 0 && safe.h > 0)
        pos = ImVec2(vp->Pos.x + safe.x, vp->Pos.y + safe.y), size = ImVec2(float(safe.w), float(safe.h));
#endif
    // Everything follows the window: at 1080p the text is 32 px (26 until
    // 25/12: still too small for players without their glasses).
    const float s = scale_ = std::clamp(std::min(size.y / 900.f, size.x / 1300.f), 0.7f, 4.f);
    const float body = 26.5f * s, u = body / 15.f;
    const float margin = std::max(24.f * s, size.x * 0.035f);
    const auto at = [&](float x, float y) { return ImVec2(pos.x + x, pos.y + y); };
    const ImU32 ice = ImGui::GetColorU32(kIce), cream = ImGui::GetColorU32(kCream), mint = ImGui::GetColorU32(kMint);
    const ImU32 dark = ImGui::GetColorU32(ImVec4(0.025f, 0.11f, 0.13f, 1));

    ImGui::SetNextWindowPos(pos);
    ImGui::SetNextWindowSize(size);
    ImGui::SetNextWindowBgAlpha(0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::Begin("Daytona USA", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                 ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleVar(2);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    {   // the night behind: opaque over nothing, the paused race faintly through
        const float a = game_running ? 0.86f : 1.f;
        dl->AddRectFilledMultiColor(pos, at(size.x, size.y), ImGui::GetColorU32(ImVec4(0.035f, 0.10f, 0.14f, a)),
                                    ImGui::GetColorU32(ImVec4(0.02f, 0.06f, 0.09f, a)), ImGui::GetColorU32(ImVec4(0.01f, 0.03f, 0.05f, a)),
                                    ImGui::GetColorU32(ImVec4(0.02f, 0.07f, 0.09f, a)));
        // a slanted light across the top right, the settings' own mark
        const float x0 = size.x * 0.62f;
        dl->AddQuadFilled(at(x0, 0), at(x0 + 90 * s, 0), at(x0 - 60 * s, 150 * s), at(x0 - 150 * s, 150 * s),
                          ImGui::GetColorU32(ImVec4(0.48f, 0.98f, 0.79f, 0.05f)));
        dl->AddQuadFilled(at(x0 + 130 * s, 0), at(x0 + 160 * s, 0), at(x0 + 10 * s, 150 * s), at(x0 - 20 * s, 150 * s),
                          ImGui::GetColorU32(ImVec4(0.63f, 0.83f, 0.93f, 0.07f)));
    }

    if (invitation_lobby_) {
        draw_invitation_lobby(s);
        ImGui::End();
        return Stay;
    }

    // The title, and the language at the right.
    const float top = std::max(18.f * s, size.y * 0.03f);
    dl->AddRectFilled(at(margin, top + 10 * s), at(margin + 31 * s, top + 13 * s), mint);
    ImGui::PushFont(body_, 22 * s);
    dl->AddText(at(margin + 43 * s, top), ice, TX("D A Y T O N A   U S A    /    M O D E L   2"));
#ifdef M2_GAME_VERSION
    {   // la version, apres le titre (07/12)
        const float w = ImGui::CalcTextSize(TX("D A Y T O N A   U S A    /    M O D E L   2")).x;
        dl->AddText(at(margin + 43 * s + w, top), ImGui::GetColorU32(ImVec4(0.55f, 0.68f, 0.74f, 1)),
                    "    /    V E R S I O N   " M2_SHOWN_VERSION);
    }
#endif
    ImGui::PopFont();
    ImGui::PushFont(display_, 52 * s);
    dl->AddText(at(margin - 2 * s, top + 29 * s), cream, TX("RÉGLAGES")); // room for the accents under the line above
    ImGui::PopFont();
    {   // the interface language, each in its own script (app/i18n.h)
        const auto &langs = i18n::languages();
        size_t sel = 0;
        for (size_t i = 0; i < langs.size(); ++i)
            if (i18n::current() == langs[i].code) sel = i;
        ImGui::PushFont(body_, 24 * s);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12 * s, 8 * s));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6 * s);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, kField);
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, kFieldHover);
        ImGui::PushStyleColor(ImGuiCol_NavCursor, kAmber);
        const float width = 270 * s;
        ImGui::SetCursorScreenPos(at(size.x - margin - width, top + 32 * s));
        ImGui::SetNextItemWidth(width);
        if (ImGui::BeginCombo("##language", langs[sel].name, ImGuiComboFlags_HeightLarge)) {
            for (size_t i = 0; i < langs.size(); ++i)
                if (i18n::available(langs[i].code) && ImGui::Selectable(langs[i].name, i == sel) && i != sel) {
                    cfg_.language = langs[i].code;
                    cfg_.save();
                    i18n::set(cfg_.language);
                    check_rom(); // its message, in the new language
                }
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("%s", TX("Langue / Language"));
        dl->AddText(at(size.x - margin - width, top), ice, TX("Langue / Language"));
        ImGui::PopStyleColor(3);
        ImGui::PopStyleVar(2);
        ImGui::PopFont();
    }

    // The tabs: L at the left, R at the right, the pages between.
    const float strip_y = top + 100 * s, strip_h = 56 * s;
    {
        float label_size = 28 * s;
        const float badge = 46 * s, gap = 6 * s;
        float pad = 22 * s;
        float total = 0, words = 0;
        auto measure = [&] {
            total = words = 0;
            ImGui::PushFont(body_, label_size);
            for (int p = 0; p < kNumPages; p++)
                if (page_shown(p)) {
                    const float word = ImGui::CalcTextSize(page_name(Page(p))).x;
                    words += word, total += word + 2 * pad + gap;
                }
            ImGui::PopFont();
        };
        measure();
        const float room = size.x - 2 * margin - 2 * (badge + 14 * s);
        if (total > room) { // a long translation, a narrow window: less space around, then smaller
            pad = 12 * s, measure();
            if (total > room) label_size *= std::max(0.4f, (room - total + words) / words), measure();
        }
        float x = margin;
        auto shoulder = [&](const char *letter, int step) {
            ImGui::SetCursorScreenPos(at(x, strip_y));
            ImGui::PushID(letter);
            if (ImGui::InvisibleButton("shoulder", ImVec2(badge, strip_h), ImGuiButtonFlags_None)) change_page(step);
            const bool hot = ImGui::IsItemHovered();
            ImGui::PopID();
            const ImVec2 a = at(x, strip_y + 4 * s), b = at(x + badge, strip_y + strip_h - 4 * s);
            dl->AddRectFilled(a, b, ImGui::GetColorU32(hot ? kFieldHover : kField), 10 * s);
            dl->AddRect(a, b, ice, 10 * s, 0, 2 * s);
            ImGui::PushFont(display_, 26 * s);
            const ImVec2 t = ImGui::CalcTextSize(letter);
            dl->AddText(ImVec2((a.x + b.x - t.x) / 2, (a.y + b.y - t.y) / 2), cream, letter);
            ImGui::PopFont();
            x += badge + 14 * s;
        };
        shoulder("L", -1);
        x += (room - total) / 2;
        ImGui::PushFont(body_, label_size);
        for (int p = 0; p < kNumPages; p++) {
            if (!page_shown(p)) continue;
            const char *name = page_name(Page(p));
            const ImVec2 t = ImGui::CalcTextSize(name);
            const float w = t.x + 2 * pad;
            ImGui::SetCursorScreenPos(at(x, strip_y));
            ImGui::PushID(p);
            if (ImGui::InvisibleButton("tab", ImVec2(w, strip_h))) open(Page(p));
            const bool hot = ImGui::IsItemHovered();
            ImGui::PopID();
            const ImVec2 a = at(x, strip_y), b = at(x + w, strip_y + strip_h);
            if (p == page_) {
                dl->AddRectFilled(a, b, mint, 10 * s);
                dl->AddText(ImVec2(a.x + pad, (a.y + b.y - t.y) / 2), dark, name);
            } else {
                if (hot) dl->AddRectFilled(a, b, ImGui::GetColorU32(kFieldHover), 10 * s);
                dl->AddText(ImVec2(a.x + pad, (a.y + b.y - t.y) / 2), hot ? cream : ice, name);
            }
            x += w + gap;
        }
        ImGui::PopFont();
        x = size.x - margin - badge;
        shoulder("R", 1);
        dl->AddRectFilled(at(margin, strip_y + strip_h + 10 * s), at(size.x - margin, strip_y + strip_h + 11.5f * s),
                          ImGui::GetColorU32(ImVec4(0.63f, 0.83f, 0.93f, 0.25f)));
    }

    // The footer: how to change the tab, how to leave; the game's buttons.
    const float button_h = 58 * s, footer_y = size.y - top - button_h;
    {
        ImGui::PushFont(body_, 25 * s);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8 * s);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(18 * s, 10 * s));
        ImGui::PushStyleColor(ImGuiCol_NavCursor, kAmber);
        auto button = [&](const char *label, bool primary, float &right) {
            const float w = std::max(170 * s, ImGui::CalcTextSize(label).x + 48 * s);
            right -= w;
            ImGui::SetCursorScreenPos(at(right, footer_y));
            right -= 14 * s;
            ImGui::PushStyleColor(ImGuiCol_Button, primary ? ImVec4(0.57f, 0.98f, 0.80f, 1) : ImVec4(0.08f, 0.17f, 0.24f, 0.95f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, primary ? ImVec4(0.78f, 1, 0.90f, 1) : kFieldHover);
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.34f, 0.70f, 0.64f, 1));
            ImGui::PushStyleColor(ImGuiCol_Text, primary ? ImVec4(0.025f, 0.12f, 0.14f, 1) : kCream);
            const bool clicked = ImGui::Button(label, ImVec2(w, button_h));
            ImGui::PopStyleColor(4);
            return clicked;
        };
        float right = size.x - margin;
        if (from_home) {
            if (button(TX("Retour"), true, right)) result = Back;
            dl->AddText(at(right - ImGui::CalcTextSize(TX("Échap / B")).x, footer_y + (button_h - ImGui::GetFontSize()) / 2),
                        ImGui::GetColorU32(kSubdued), TX("Échap / B"));
        } else {
            if (button(TX("Quitter"), false, right)) result = Quit;
            ImGui::BeginDisabled(!rom_ok_);
            if (game_running) {
                if (button(TX("Réinitialiser"), false, right)) result = Reset;
                if (button(TX("Reprendre"), true, right)) result = Resume;
            } else if (button(TX("Démarrer"), true, right)) {
                result = StartGame;
            }
            ImGui::EndDisabled();
        }
        {   // how to change the tab, in the room the buttons leave (smaller, then on two lines)
            const std::string hint = TXF("Onglet : L / R, %s / %s ou les palettes du volant", key_label(SDL_SCANCODE_Q).c_str(),
                                         key_label(SDL_SCANCODE_E).c_str());
            const float room = right - margin - (from_home ? ImGui::CalcTextSize(TX("Échap / B")).x + 40 * s : 20 * s);
            float size_px = ImGui::GetFontSize();
            const float wide = ImGui::CalcTextSize(hint.c_str()).x;
            if (wide > room) size_px = std::max(size_px * room / wide, 20 * s);
            ImGui::PushFont(nullptr, size_px);
            const ImVec2 t = ImGui::CalcTextSize(hint.c_str(), nullptr, false, room);
            dl->AddText(nullptr, 0, at(margin, footer_y + (button_h - t.y) / 2), ice, hint.c_str(), nullptr, room);
            ImGui::PopFont();
        }
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
        ImGui::PopFont();
    }

    // The page, in a panel that scrolls.
    const float page_y = strip_y + strip_h + 26 * s;
    ImGui::SetCursorScreenPos(at(margin, page_y));
    if (page_changed_) ImGui::SetNextWindowScroll(ImVec2(0, 0)), page_changed_ = false;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kPanel);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12 * s);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(30 * s, 22 * s));
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 18 * s);
    ImGui::BeginChild("page", ImVec2(size.x - 2 * margin, footer_y - 18 * s - page_y),
                      ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_NavFlattened);
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();
    ImGui::PushFont(body_, body);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12 * s, 7 * s));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(14 * s, 11 * s));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, ImVec2(12 * s, 8 * s));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6 * s);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, 20 * s);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabRounding, 4 * s);
    ImGui::PushStyleVar(ImGuiStyleVar_IndentSpacing, 26 * s);
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(10 * s, 6 * s));
    ImGui::PushStyleColor(ImGuiCol_Text, kCream);
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, kSubdued); // the explanations: readable, not grey
    ImGui::PushStyleColor(ImGuiCol_FrameBg, kField);
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, kFieldHover);
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.18f, 0.38f, 0.46f, 1));
    ImGui::PushStyleColor(ImGuiCol_CheckMark, kMint);
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, kGrab);
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, ImVec4(0.13f, 0.44f, 0.62f, 1));
    ImGui::PushStyleColor(ImGuiCol_Button, kField);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kFieldHover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.34f, 0.70f, 0.64f, 1));
    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.14f, 0.30f, 0.38f, 1));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, kFieldHover);
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, kGrab);
    ImGui::PushStyleColor(ImGuiCol_Separator, ImVec4(0.63f, 0.83f, 0.93f, 0.22f));
    ImGui::PushStyleColor(ImGuiCol_NavCursor, kAmber);
    ImGui::PushStyleColor(ImGuiCol_TableRowBgAlt, ImVec4(1, 1, 1, 0.03f));
    ImGui::PushTextWrapPos(0);

    switch (page_) {
    case PageGame: page_game(game_running, from_home, u); break;
    case PageDisplay: page_display(u); break;
    case PageEnhancements: page_enhancements(u); break;
    case PageControls: page_controls(devices, from_home, u); break;
#ifndef M2_MOBILE
    case PageWheels: wheels_.draw(cfg_, devices, true, from_home); break;
#endif
    case PageSound: page_sound(u); break;
    case PageNight: page_night(u); break;
    case PageNetwork: page_network(from_home, u); break;
    default: break;
    }
    if (!error_.empty()) {
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 0.45f, 0.45f, 1));
        ImGui::TextWrapped("%s", error_.c_str());
        ImGui::PopStyleColor();
    }

    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor(17);
    ImGui::PopStyleVar(8);
    ImGui::PopFont();
#ifdef M2_MOBILE
    if (ImGui::IsWindowHovered() && !ImGui::IsAnyItemActive() && ImGui::IsMouseDragging(0))
        ImGui::SetScrollY(ImGui::GetScrollY() - ImGui::GetIO().MouseDelta.y);
#endif
    ImGui::EndChild();
    ImGui::End();
    return result;
}

void Launcher::page_game(bool game_running, bool from_home, float u) {
    (void)game_running;
    (void)u;
    heading(TX("Jeu de ROM"));
#ifdef SDL_PLATFORM_ANDROID
            ImGui::TextWrapped(TX("Parcourir donne accès à votre ZIP/7z. Une copie vérifiée est gardée dans l'application."));
#endif
            ImGui::SetNextItemWidth(-(190 * u + 2 * ImGui::GetStyle().ItemSpacing.x));
            if (ImGui::InputText("##rom", path_buf_, sizeof path_buf_, ImGuiInputTextFlags_EnterReturnsTrue)) {
                cfg_.rom_path = path_buf_;
                cfg_.save();
                check_rom();
            }
            ImGui::SameLine();
            if (ImGui::Button(TX("Parcourir..."), ImVec2(100 * u, 0)) && !dialog_pending_) browse();
            ImGui::SameLine();
            if (ImGui::Button(TX("Vérifier"), ImVec2(90 * u, 0))) {
                cfg_.rom_path = path_buf_;
                cfg_.save();
                check_rom();
            }
            ImGui::TextColored(rom_ok_ ? ImVec4(0.4f, 0.9f, 0.4f, 1) : ImVec4(1, 0.6f, 0.3f, 1), "%s", rom_message_.c_str());
            if (!error_.empty()) {
                ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "%s", error_.c_str());
            }
            if (!checks_.empty() && ImGui::TreeNode(TX("Fichiers"))) {
                if (ImGui::BeginTable("files", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
                    for (const auto &c : checks_) {
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn();
                        ImGui::TextUnformatted(c.file.c_str());
                        ImGui::TableNextColumn();
                        if (c.ok) ImGui::TextColored(ImVec4(0.4f, 0.9f, 0.4f, 1), "ok");
                        else ImGui::TextColored(ImVec4(1, 0.5f, 0.3f, 1), "%s", c.problem.c_str());
                    }
                    ImGui::EndTable();
                }
                ImGui::TreePop();
            }
    heading(TX("Panneau de Beginner"));
    {

            using rua::Pattern;
            auto choice = [&](const char* label, Pattern next) {
                if (ImGui::RadioButton(label, rua::pattern == next) && rua::pattern != next)
                    rua::save_choice(std::filesystem::u8path(Config::pref_dir()), next);
            };
            choice(TX("Yeux d'origine"), Pattern::Original);
            ImGui::SameLine();
            choice(TX("Logo RUA animé"), Pattern::Rua);
            ImGui::SameLine();
            choice(TX("Mire de couleurs"), Pattern::Chart);
            ImGui::TextDisabled("%s", TX("Sur le panneau avant Sonic, en rendu matériel Direct3D 12."));
            if (rua::save_failed)
                ImGui::TextUnformatted(TX("Impossible d'enregistrer ce choix."));
    }
    heading(TX("Durée de course"));
    {
            const char *lengths[] = {TX("Normale (8, 4 et 2 tours)"), TX("Grand Prix (20, 10 et 5 tours)"),
                                     TX("Endurance (80, 40 et 20 tours)")};
            const int length = std::clamp(cfg_.game_length, 0, 2);
            for (int i = 0; i < 3; ++i) {
                if (ImGui::RadioButton(lengths[i], length == i) && length != i) {
                    cfg_.game_length = i;
                    rt::PcSolo::game_length = unsigned(i);
                    cfg_.save();
                }
            }
            ImGui::TextWrapped("%s", TX("Tours sur Beginner, Advanced et Expert. En réseau, l’hôte choisit la durée de la course."));
    }
#ifdef _WIN32
    heading(TX("Mises à jour"));
    {
            static SDL_Process *checker = nullptr;
            if (checker && SDL_WaitProcess(checker, false, nullptr)) {
                SDL_DestroyProcess(checker);
                checker = nullptr;
            }
            ImGui::BeginDisabled(checker != nullptr || game_running);
            if (ImGui::Button(TX("Rechercher les mises à jour"))) {
                if (const char *base = SDL_GetBasePath()) {
                    const std::string exe = std::string(base) + "Daytona-CheckUpdate.exe";
                    const char *args[] = {exe.c_str(), i18n::current().c_str(), nullptr};
                    checker = SDL_CreateProcess(args, false);
                }
                if (!checker) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Daytona Reborn",
                    TX("Impossible de lancer la recherche de mises à jour."), nullptr);
            }
            ImGui::EndDisabled();
    }
#endif
    if (from_home) return; // PC races always begin from our own home or an invitation
    heading(TX("Démarrage"));
    if (ImGui::Checkbox(TX("Passer le lanceur"), &cfg_.skip_launcher)) cfg_.save();
    ImGui::SameLine();
    ImGui::TextDisabled(TX("(lance le jeu tout de suite ; Échap ouvre ce lanceur)"));
    ImGui::Checkbox(TX("Maintenir le bouton Test"), &cfg_.hold_test); // not saved: one press, then it clears
#ifdef M2_MOBILE
    ImGui::TextWrapped(TX("Ouvre le menu de test : réglages des pièces, type de partie ; sans touche F2."));
#else
    ImGui::SameLine();
    ImGui::TextDisabled(TX("(ouvre le menu de test : réglages des pièces, type de partie ; sans touche F2)"));
#endif
    ImGui::SetItemTooltip(TX("Cochez, puis Démarrer ou Reprendre : une fois le jeu lancé, le bouton Test est maintenu\n"
                          "3 secondes, ce qui ouvre le menu de test, puis la case se décoche toute seule.\n"
                          "F2, ou tout bouton affecté à Test, fonctionne toujours."));
}

void Launcher::page_display(float u) {
    heading(TX("Image et HUD"));
            {   // the picture's format first, easy to find (viewers' request, Daytona-Reborn issues 1 and 2)
                const char *aspects[] = {TX("Arcade 4:3 (la borne d'origine)"), TX("Automatique"), "16:10", "16:9",
                                         TX("21:9 (ultra-large)"), "32:9", "48:9"};
                static const char *aspect_ids[] = {"4:3", "", "16:10", "16:9", "21:9", "32:9", "48:9"};
                int aspect = 1;
                static_assert(IM_ARRAYSIZE(aspects) == IM_ARRAYSIZE(aspect_ids));
                for (int i = 0; i < IM_ARRAYSIZE(aspect_ids); i++)
                    if (cfg_.aspect == aspect_ids[i]) aspect = i;
                ImGui::SetNextItemWidth(260 * u);
                if (ImGui::Combo(TX("Format de l'image"), &aspect, aspects, IM_ARRAYSIZE(aspects))) {
                    cfg_.aspect = aspect_ids[aspect];
                    cfg_.save();
                }
                ImGui::SetItemTooltip("%s", TX("Arcade 4:3 : le cadrage de la borne, centré, avec des bandes sur les côtés d'un écran large.\n"
                                               "Automatique : la forme de la fenêtre en rendu natif, sinon le 4:3 d'origine.\n"
                                               "16:10, 16:9, 21:9, 32:9, 48:9 : la scène s'élargit sur les côtés, la voiture garde ses proportions."));
            }
            // the HUD editor (Codex's, validated): drag the counters on the race picture
            draw_hud_editor(cfg_, hud_selected_, hud_grab_, hud_preview_);
    heading(TX("Affichage"));
#ifdef RUA_MAC018
            const char *apis[] = {TX("Automatique"), "Metal"};
            static const char *api_ids[] = {"", "metal"};
#else
            const char *apis[] = {TX("Automatique"), "Vulkan", "Direct3D 12", "Metal"};
            static const char *api_ids[] = {"", "vulkan", "direct3d12", "metal"};
#endif
            int api = 0;
            for (int i = 0; i < int(IM_ARRAYSIZE(api_ids)); i++)
                if (cfg_.gpu == api_ids[i]) api = i;
            ImGui::SetNextItemWidth(200 * u);
            if (ImGui::Combo(TX("API graphique (redémarrer le jeu)"), &api, apis, IM_ARRAYSIZE(apis))) {
                cfg_.gpu = api_ids[api];
                cfg_.save();
            }
            const char *renderers[] = {TX("Logiciel (exact)"), TX("Matériel (expérimental)")};
            int rd = cfg_.renderer == "hardware" ? 1 : 0;
            ImGui::SetNextItemWidth(200 * u);
            if (ImGui::Combo(TX("Rendu"), &rd, renderers, 2)) {
                cfg_.renderer = rd ? "hardware" : "software";
                cfg_.save();
            }
            ImGui::TextDisabled(TX("Logiciel : la 3D est calculée par le processeur, comme sur la carte d'arcade. Matériel :\n"
                                "par la carte graphique ; en développement, très proche mais pas encore exact au pixel près."));
            if (ImGui::Checkbox(TX("Plein écran"), &cfg_.fullscreen)) {
                SDL_SetWindowFullscreen(window_, cfg_.fullscreen);
                cfg_.save();
            }
            ImGui::SameLine();
            if (ImGui::Checkbox(TX("Cacher la souris pendant le jeu"), &cfg_.hide_cursor)) cfg_.save();
            ImGui::SetItemTooltip(TX("Pas de pointeur de souris pendant la partie. Il revient quand ce lanceur\n"
                                  "s'ouvre (Échap) et disparaît de nouveau avec Reprendre."));
            {   // exclusive fullscreen: the display's own modes, a custom 57.52 Hz one among them
                int count = 0;
                SDL_DisplayMode **modes = SDL_GetFullscreenDisplayModes(SDL_GetDisplayForWindow(window_), &count);
                std::string preview = TX("Bureau (sans bordure)");
                for (int i = 0; i < count; ++i)
                    if (mode_key(*modes[i]) == cfg_.fullscreen_mode) preview = mode_label(*modes[i]);
                auto choose = [&](const std::string &key) {
                    cfg_.fullscreen_mode = key;
                    apply_fullscreen_mode(window_, key);
                    cfg_.save();
                };
                ImGui::SetNextItemWidth(200 * u);
                if (ImGui::BeginCombo(TX("Mode plein écran"), preview.c_str())) {
                    if (ImGui::Selectable(TX("Bureau (sans bordure)"), cfg_.fullscreen_mode.empty())) choose("");
                    for (int i = 0; i < count; ++i) {
                        const std::string key = mode_key(*modes[i]);
                        ImGui::PushID(i);
                        if (ImGui::Selectable(mode_label(*modes[i]).c_str(), key == cfg_.fullscreen_mode)) choose(key);
                        ImGui::PopID();
                    }
                    ImGui::EndCombo();
                }
                ImGui::SetItemTooltip(TX("Bureau : plein écran à la résolution et à la fréquence du bureau.\n"
                                      "Un mode : plein écran exclusif à cette résolution et cette fréquence, par exemple\n"
                                      "un mode à 57,52 Hz créé dans les réglages du pilote graphique."));
                SDL_free(modes);
            }
            ImGui::TextUnformatted(TX("Cadence d'affichage"));
            ImGui::SameLine();
            ImGui::TextDisabled(TX("(tout décoché : la vitesse de la borne sur tout écran)"));
            if (ImGui::Checkbox(TX("Cadence fluide sur un écran à 57,52 Hz"), &cfg_.pace_smooth)) cfg_.save();
            ImGui::SetItemTooltip(TX("Sur un écran réglé à 57,52 Hz (ou 115,05 Hz), une image du jeu par rafraîchissement (ou deux) :\n"
                                  "aucune image doublée ou sautée. La vitesse reste celle de la borne, à 1 %% près.\n"
                                  "Sans effet aux autres fréquences."));
            if (ImGui::Checkbox(TX("Caler sur l'écran (change la vitesse du jeu)"), &cfg_.pace_sync_display)) cfg_.save();
            ImGui::SetItemTooltip(TX("Fait tourner le jeu à une cadence qui divise exactement celle de l'écran : chaque image\n"
                                  "reste affichée le même temps et le mouvement est parfaitement fluide. Sur un écran à\n"
                                  "60, 120, 180 ou 240 Hz, le jeu tourne à 60 images/s, environ 4 %% plus vite que la borne\n"
                                  "(57,52) ; avec le son de référence, le son est aussi un peu plus rapide. Sans effet\n"
                                  "sur un écran à 144 ou 165 Hz, qui ne peut pas caler une cadence proche de la borne :\n"
                                  "utilisez alors la cadence VRR si l'écran gère G-Sync ou FreeSync.\n"
                                  "Décoché : le jeu tourne toujours à la vitesse de la borne."));
            if (ImGui::Checkbox(TX("Cadence VRR (G-Sync / FreeSync)"), &cfg_.pace_vrr)) cfg_.save();
            ImGui::SetItemTooltip(TX("Pour un écran à fréquence variable : chaque image dure exactement 1/57,52 s, l'écran\n"
                                  "se rafraîchit au rythme du jeu et chaque image reste affichée le même temps.\n"
                                  "Le VRR doit être actif dans l'écran et le pilote graphique ; sur un écran à\n"
                                  "fréquence fixe, le résultat ressemble au réglage par défaut."));
            ImGui::TextDisabled("%s", TXF("Actuellement : %s.", pacing_status_.c_str()).c_str());
            const char *draw_modes[] = {TX("Double tampon"), TX("Simple tampon"), TX("Une image sur trois")};
            ImGui::SetNextItemWidth(200 * u);
            int dm = std::clamp(cfg_.draw_mode, 0, 2);
            if (ImGui::Combo(TX("Mode de dessin"), &dm, draw_modes, 3)) {
                cfg_.draw_mode = dm;
                cfg_.save();
            }
            ImGui::TextDisabled(TX("Double tampon : chaque image est dessinée, comme dans le jeu. Simple tampon : une sur deux ;\n"
                                "une image sur trois : une sur trois. Plus rapide ; le jeu lui-même n'est pas ralenti."));
            const char *supersampling[] = {TX("Natif 2x"), TX("Désactivé"), "2x", "3x", "4x", TX("Natif direct")};
            ImGui::BeginDisabled(cfg_.renderer != "hardware");
            ImGui::SetNextItemWidth(200 * u);
            int ss = std::clamp(cfg_.supersampling, 0, app::Config::kNativeDirect);
            if (ImGui::Combo(TX("Résolution du rendu"), &ss, supersampling, IM_ARRAYSIZE(supersampling))) {
                cfg_.supersampling = ss;
                cfg_.save();
            }
            ImGui::EndDisabled();
            ImGui::TextDisabled(TX("Les modes natifs suivent la fenêtre sous Direct3D 12.\n"
                                "2x à 4x agrandissent la résolution d'origine."));
}

void Launcher::page_enhancements(float u) {
    heading(TX("Améliorations"));
            ImGui::BeginDisabled(cfg_.arcade_43());
            if (ImGui::Checkbox(TX("Compteurs au bord de l'écran (expérimental)"), &cfg_.hud_edges)) { cfg_.hud_layout = {}; cfg_.save(); }
            if (ImGui::Checkbox(TX("Étirer le fond du ciel (expérimental)"), &cfg_.stretch_backdrop)) cfg_.save();
            ImGui::EndDisabled();
            ImGui::TextDisabled(TX("Montre davantage de la scène sur les côtés. Les compteurs restent en 4:3 au centre, ou bien\n"
                                "les temps au tour, la position et les cartes passent sur les bords. En course, le ciel\n"
                                "des côtés est bleu uni, ou bien l'image du ciel du jeu étirée sur tout l'écran."));
            const char *distances[] = {TX("La plus courte"), TX("Plus courte"), TX("Par défaut"), TX("Plus loin"), TX("Le plus loin")};
            ImGui::SetNextItemWidth(200 * u);
            int dd = std::clamp(cfg_.draw_distance, -2, 2);
            if (ImGui::SliderInt(TX("Distance d'affichage"), &dd, -2, 2, distances[dd + 2], ImGuiSliderFlags_AlwaysClamp)) {
                cfg_.draw_distance = dd;
                cfg_.save();
            }
            ImGui::TextDisabled(TX("Le décor autour du circuit. L'écran large ajoute aussi le décor sur les côtés.\n"
                                "Plus court réduit la portée ; plus loin ajoute arbres et bâtiments, pas la route."));
            if (ImGui::Checkbox(TX("Décor en volume"), &cfg_.scenery_3d)) cfg_.save();
            ImGui::TextDisabled(TX("Sapins en volume, tribunes pleines, piliers sous le pont de Dinosaur Canyon.\n"
                                "Pris en compte au prochain lancement du jeu."));
            if (ImGui::Checkbox(TX("Voitures adverses toujours détaillées"), &cfg_.cars_near_model)) cfg_.save();
            ImGui::TextDisabled(TX("Un seul modèle, le plus détaillé, à toutes les distances : plus de voitures\n"
                                "qui changent d'aspect en approchant. Pris en compte au prochain lancement du jeu."));
            ImGui::BeginDisabled(cfg_.renderer != "hardware" || cfg_.draw_mode != 0);
#ifdef M2_RAY_TRACING
            if (ImGui::Checkbox(TX("Ombres du soleil (ray tracing, expérimental)"), &cfg_.sun_shadows)) cfg_.save();
            ImGui::TextDisabled(TX("Ombres projetées par le soleil du jeu (Direct3D 12, carte compatible ray tracing,\n"
                                "résolution native). Pris en compte au prochain lancement du jeu."));
            if (cfg_.sun_shadows) {
                if (ImGui::Checkbox(TX("Lumière du ciel (expérimental)"), &cfg_.sky_light)) cfg_.save();
                ImGui::TextDisabled(TX("Le ciel éclaire de partout : plus sombre sous les voitures, sous le portique,\n"
                                    "au pied des murs. Pris en compte au prochain lancement du jeu."));
                ImGui::SetNextItemWidth(200 * u);
                int tens = cfg_.sun_height / 10;
                const std::string sun_label = tens ? TXF("%d degr\xc3\xa9s", tens * 10) : TX("celle du jeu");
                if (ImGui::SliderInt(TX("Hauteur du soleil"), &tens, 0, 8, sun_label.c_str(), ImGuiSliderFlags_AlwaysClamp)) {
                    cfg_.sun_height = tens * 10;
                    cfg_.save();
                }
                ImGui::TextDisabled(TX("La direction reste celle du soleil du jeu. Plus bas, les ombres s'allongent\n"
                                    "(comme en fin d'apr\xc3\xa8s-midi). Pris en compte au prochain lancement du jeu."));
            }
#endif
            if (ImGui::Checkbox(TX("Lissage 120 images/s (expérimental)"), &cfg_.interpolate)) cfg_.save();
            ImGui::EndDisabled();
            ImGui::TextDisabled(TX("Images intermédiaires entre celles du jeu. Demande le rendu Matériel et le double\n"
                                "tampon.\n"
                                "Pris en compte au prochain lancement du jeu."));
            ImGui::SetNextItemWidth(200 * u);
            int crt = cfg_.display_gamma >= 2.0f ? int(cfg_.display_gamma * 10.0f + 0.5f) : 20;
            const std::string crt_label = crt <= 20 ? TX("PC (sRGB)") : TXF("Borne %d,%d", crt / 10, crt % 10);
            if (ImGui::SliderInt(TX("Couleurs de l'\xc3\xa9" "cran (red\xc3\xa9marrer le jeu)"), &crt, 20, 26, crt_label.c_str(),
                                 ImGuiSliderFlags_AlwaysClamp)) {
                cfg_.display_gamma = crt <= 20 ? 0.0f : float(crt) / 10.0f;
                cfg_.save();
            }
            ImGui::TextDisabled(TX("Borne 2,2 \xc3\xa0 2,6 : les couleurs du jeu comme sur l'\xc3\xa9" "cran \xc3\xa0 tube de la borne,\n"
                                "plus profondes et moins d\xc3\xa9lav\xc3\xa9" "es. Conseill\xc3\xa9 : 2,4 (r\xc3\xa9glage par d\xc3\xa9" "faut).\n"
                                "PC : les m\xc3\xaa" "mes couleurs avec la courbe d'un \xc3\xa9" "cran de PC, plus claires."));
            ImGui::SetNextItemWidth(200 * u);
            int saturation = int(cfg_.display_saturation * 100.0f + 0.5f);
            if (ImGui::SliderInt(TX("Saturation des couleurs (redémarrer le jeu)"), &saturation, 50, 150,
                                 saturation == 100 ? TX("100 %% (origine)") : "%d %%", ImGuiSliderFlags_AlwaysClamp)) {
                cfg_.display_saturation = float(saturation) / 100.0f;
                cfg_.save();
            }
            ImGui::TextDisabled("%s", TXF("Plus de 100 %% : des couleurs plus vives. 100 %% : les couleurs du jeu telles quelles.").c_str());
            ImGui::BeginDisabled(cfg_.renderer != "hardware");
            if (ImGui::Checkbox(TX("Affichage HDR10"), &cfg_.hdr10)) cfg_.save();
            ImGui::EndDisabled();
            if (!hdr_status_.empty()) {
                ImGui::SameLine();
                ImGui::Text(TX("Sortie actuelle : %s"), hdr_status_.c_str());
                if(vibrance::active()) {ImGui::SameLine(); ImGui::Text(" / RTX Dynamic Vibrance %d %%", vibrance::applied_intensity);}
            }
            ImGui::TextDisabled(TX("Pour un écran réglé en HDR dans Windows (rendu Matériel). Le jeu passe en Direct3D 12 si l'API est automatique.\n"
                                "S'applique tout de suite ; le menu du jeu indique en bas à droite si l'image sort en HDR10 ou en SDR."));
            ImGui::BeginDisabled(!vibrance::available);
            if (ImGui::Checkbox("RTX Dynamic Vibrance", &vibrance::enabled)) cfg_.save();
            ImGui::BeginDisabled(!vibrance::enabled);
            ImGui::SetNextItemWidth(200 * u);
            if (ImGui::SliderInt(TX("Intensité des couleurs RTX"), &vibrance::intensity, 0, 100, "%d %%", ImGuiSliderFlags_AlwaysClamp)) cfg_.save();
            ImGui::EndDisabled();
            ImGui::EndDisabled();
            if (!vibrance::available) ImGui::TextDisabled("%s", vibrance::reason);
            ImGui::BeginDisabled(hdr_status_ != "HDR10");
            ImGui::SetNextItemWidth(200 * u);
            if (ImGui::SliderInt(TX("Profondeur des noirs HDR10"), &hdr_shadow::depth, 0, 50,
                                 "%d %%", ImGuiSliderFlags_AlwaysClamp)) cfg_.save();
            ImGui::TextDisabled("%s", TX("En direct. 0 % retrouve les noirs d’origine. Maintenez F8 pour comparer en jeu."));
            ImGui::EndDisabled();
            const int scenery_width = 496 + 2 * rt::GameLoop::wide_margin(cfg_.arcade_43() ? 0.0 : cfg_.aspect_ratio());
            const uint32_t automatic_budget = rt::automatic_scenery_budget(scenery_width, cfg_.draw_distance);
            int budget_mode = cfg_.draw_budget ? 1 : 0;
            const char *budget_modes[] = {TX("Automatique"), TX("Personnalisé")};
            ImGui::SetNextItemWidth(200 * u);
            if (ImGui::Combo(TX("Budget de polygones"), &budget_mode, budget_modes, 2)) {
                cfg_.draw_budget = budget_mode ? automatic_budget : 0;
                cfg_.save();
            }
            if (cfg_.draw_budget) {
                int value = int(cfg_.draw_budget);
                ImGui::SetNextItemWidth(200 * u);
                if (ImGui::InputInt(TX("Allocation personnalisée"), &value, 500, 5000)) {
                    cfg_.draw_budget = uint32_t(std::clamp(value, 1, int(rt::kMaxSceneryBudget)));
                    cfg_.save();
                }
                ImGui::TextDisabled(TX("Remplace l'allocation automatique. De 1 à 1 000 000.\n"
                                    "Trop bas, du décor peut manquer ; trop haut, le jeu peut ralentir."));
            } else {
                ImGui::TextDisabled("%s", TXF("Allocation actuelle : %u. Elle suit l'écran large et la distance d'affichage.\n"
                                          "La résolution et le suréchantillonnage ne la changent pas.", automatic_budget).c_str());
            }
}

void Launcher::page_night(float u) {
    heading(TX("Course de nuit"));
    if (ImGui::Checkbox(TX("Courir de nuit"), &cfg_.night_mode)) cfg_.save();
    ImGui::TextDisabled("%s", TX("Le même interrupteur que « Ambiance » sur l'accueil. Pris en compte à la prochaine course."));
    heading(TX("Ce que la nuit change"));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + std::min(760 * u, ImGui::GetContentRegionAvail().x));
    ImGui::TextWrapped("%s", TX("La nuit a son propre rendu : Matériel Direct3D 12, résolution Natif direct, "
                                "double tampon, lissage 120 images/s et décor en volume."));
    ImGui::TextWrapped("%s", TX("Vos réglages de jour restent enregistrés : ils reviennent dès que vous repassez en Jour."));
    ImGui::PopTextWrapPos();
    if (cfg_.before_night)
        ImGui::TextColored(kMint, "%s", TX("Rendu de nuit en cours ; réglages de jour gardés de côté."));
    heading(TX("Lumière"));
#ifdef M2_RAY_TRACING
    if (ImGui::Checkbox(TX("Ombres"), &cfg_.sun_shadows)) cfg_.save();
    ImGui::SameLine(0, 40 * u);
    if (ImGui::Checkbox(TX("Lumière du ciel"), &cfg_.sky_light)) cfg_.save();
    ImGui::TextDisabled("%s", TX("Les mêmes boutons que sur l'accueil ; ils valent de jour comme de nuit."));
#else
    ImGui::TextDisabled("%s", TX("Ombres et lumière du ciel : version avec tracé de rayons seulement."));
#endif
    heading(TX("Pénombre"));
    ImGui::SetNextItemWidth(260 * u);
    if (ImGui::SliderInt(TX("Pénombre sur Beginner"), &cfg_.night_dim, 0, 100,
                         cfg_.night_dim ? "%d %%" : TX("Origine"), ImGuiSliderFlags_AlwaysClamp)) cfg_.save();
    ImGui::TextDisabled("%s", TX("Assombrit le clair de lune et le cumul des projecteurs au départ. 0 : éclairage d'origine."));
    heading(TX("Halos des feux"));
    ImGui::SetNextItemWidth(260 * u);
    if (ImGui::SliderInt(TX("Halo autour des lumières"), &cfg_.night_glow, 0, 100,
                         cfg_.night_glow ? "%d %%" : TX("Arrêt"), ImGuiSliderFlags_AlwaysClamp)) cfg_.save();
    ImGui::SetNextItemWidth(260 * u);
    if (ImGui::SliderInt(TX("Éclat en étoile"), &cfg_.night_star, 0, 100,
                         cfg_.night_star ? "%d %%" : TX("Arrêt"), ImGuiSliderFlags_AlwaysClamp)) cfg_.save();
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + std::min(760 * u, ImGui::GetContentRegionAvail().x));
    ImGui::TextDisabled("%s", TX("Seuls les feux plus vifs que leurs alentours brillent : lampadaires, projecteurs, "
                                 "feux des voitures. La piste, le ciel et le HUD restent nets. Les deux à 0 : effet coupé, "
                                 "sans aucun coût. Se règle pendant la course."));
    ImGui::PopTextWrapPos();
}

void Launcher::set_join_code(const std::string &code) {
    std::snprintf(join_buf_, sizeof join_buf_, "%s", code.c_str());
}

void Launcher::draw_invitation_lobby(float s) {
    const ImVec2 size = ImGui::GetWindowSize();
    const float width = std::min(920.f * s, size.x - 24.f * s);
    ImGui::SetCursorPos({(size.x - width) * .5f, 20.f * s});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kPanel);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {22.f * s, 16.f * s});
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 10.f * s);
    ImGui::BeginChild("invitation-lobby", {width, size.y - 40.f * s},
                      ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PushFont(body_, 26.5f * s);
    ImGui::PushStyleColor(ImGuiCol_Text, kCream);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {12.f * s, 7.f * s});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {10.f * s, 9.f * s});

    ImGui::TextColored(kIce, "DAYTONA REBORN");
    heading(TX("Salle d’attente"));
    if (party_.lobby) {
        const int course = std::clamp(party_.course, 0, 2);
        const int length = std::clamp(party_.length, 0, 2);
        ImGui::PushFont(display_, 38.f * s);
        ImGui::TextWrapped("%s", TXF("%s · %d tours", courses[course], laps[length][course]).c_str());
        ImGui::PopFont();
        ImGui::TextUnformatted(TXF("Pilotes prêts : %d/%d", party_.ready_count, party_.players).c_str());
        ImGui::PushStyleColor(ImGuiCol_Button, kFieldHover);
        if (ImGui::Button(party_.ready ? TX("Prêt · Annuler") : TX("Je suis prêt"), {0, 56.f * s}))
            party_request_ = PartyRequest::ToggleReady;
        ImGui::SetItemDefaultFocus();
        ImGui::PopStyleColor();
        ImGui::Separator();
        ImGui::TextColored(kIce, "%s", TX("Joueurs dans la salle"));
        ImGui::BulletText("%s", TX("Hôte"));
        ImGui::BulletText("%s", TX("Vous"));
        for (int i = 0; i < party_.players - 2; ++i)
            ImGui::BulletText("%s", TXF("Autre pilote %d", i + 1).c_str());
        ImGui::Separator();
        ImGui::TextUnformatted(TX("Boîte de vitesses"));
        if (ImGui::RadioButton(TX("Automatique"), !party_manual_)) party_manual_ = false;
        ImGui::SameLine();
        if (ImGui::RadioButton(TX("Manuelle"), party_manual_)) party_manual_ = true;
    } else {
        ImGui::TextWrapped("%s", party_.status.c_str());
        if (!error_.empty()) ImGui::TextWrapped("%s", error_.c_str());
    }
    if (ImGui::Button(TX("Quitter la partie"))) party_request_ = PartyRequest::Leave;

    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

void Launcher::page_network(bool from_home, float u) {
    heading(TX("Partie en réseau"));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + std::min(760 * u, ImGui::GetContentRegionAvail().x));
    if (party_.mode == Party::None) {
        if (ImGui::Button(TX("Héberger une partie"))) party_request_ = PartyRequest::Host;
        if (!cfg_.relay_url.empty()) { // one per line: these labels are long in most languages
            if (ImGui::Button(TX("Créer une course et inviter sur Discord"))) party_request_ = PartyRequest::HostAndInvite;
            if (ImGui::Button(TX("Créer une course et inviter sur WhatsApp")))
                party_request_ = PartyRequest::HostAndInviteWhatsApp;
        }
        ImGui::TextDisabled("%s", TX("Partagez le code de la partie avec les autres joueurs."));
        ImGui::Spacing();
        ImGui::SetNextItemWidth(320 * u);
        const bool enter = ImGui::InputTextWithHint("##join", "DR-XXXXX-XXXXX", join_buf_, sizeof join_buf_,
                                                    ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        if ((ImGui::Button(TX("Rejoindre")) || enter) && join_buf_[0]) party_request_ = PartyRequest::Join;
        ImGui::TextDisabled("%s", TX("Collez le code de partie reçu de l'hôte, puis Rejoindre."));
        ImGui::Spacing();
        ImGui::SetNextItemWidth(420 * u);
#ifdef RUA_MAC018
        ImGui::TextDisabled("LAN");
#else
        if (ImGui::InputTextWithHint(TX("Relais Internet"), "https://...workers.dev", relay_buf_, sizeof relay_buf_)) {
            cfg_.relay_url = relay_buf_;
            cfg_.save();
        }
        ImGui::TextDisabled("%s", TX("Pour jouer avec des amis hors de chez vous sans régler la box. Tous les joueurs mettent la même adresse."));
#endif
    } else {
        if (party_.mode == Party::Host && !party_.code.empty()) {
            ImGui::Text("%s", TX("Code de partie :"));
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(1.f, .85f, .3f, 1.f), "%s", party_.code.c_str());
            ImGui::SameLine();
            if (ImGui::Button(TX("Copier"))) SDL_SetClipboardText(party_.code.c_str());
        }
        if (!party_.invite_url.empty()) {
            // on the same line while there is room, else below
            const auto next_button = [](const char *label) {
                const ImGuiStyle &style = ImGui::GetStyle();
                const float width = ImGui::CalcTextSize(label, nullptr, true).x + style.FramePadding.x * 2;
                ImGui::SameLine();
                if (ImGui::GetContentRegionAvail().x < width) ImGui::NewLine();
                return ImGui::Button(label);
            };
            bool first = true;
            if (party_.can_announce) {
                if (ImGui::Button(TX("Inviter sur Discord"))) party_request_ = PartyRequest::InviteDiscord;
                first = false;
            }
            const char *whatsapp = TX("Inviter sur WhatsApp");
            if (first ? ImGui::Button(whatsapp) : next_button(whatsapp)) party_request_ = PartyRequest::InviteWhatsApp;
            if (next_button(TX("Copier le lien d’invitation"))) SDL_SetClipboardText(party_.invite_url.c_str());
            if (!party_.invite_status.empty()) ImGui::TextWrapped("%s", party_.invite_status.c_str());
        }
        if (party_.failed) ImGui::TextColored(ImVec4(1.f, .45f, .4f, 1.f), "%s", party_.status.c_str());
        else ImGui::TextWrapped("%s", party_.status.c_str());
        if (party_.lobby) { // what will be raced: the host's choice, everyone's own gearbox
            const char *lengths[] = {TXL("Normale"), "Grand Prix", TXL("Endurance")};
            const int shown = std::clamp(party_.mode == Party::Host ? party_course_ : party_.course, 0, 2);
            const int length = std::clamp(party_.mode == Party::Host ? party_length_ : party_.length, 0, 2);
            ImGui::Spacing();
            if (party_.mode == Party::Host) {
                ImGui::PushID("course");
                for (int i = 0; i < 3; ++i) {
                    if (i) ImGui::SameLine();
                    if (ImGui::RadioButton(courses[i], shown == i)) party_course_ = i;
                }
                ImGui::PopID();
                ImGui::PushID("length");
                for (int i = 0; i < 3; ++i) {
                    if (i) ImGui::SameLine();
                    const std::string label = TXF("%s · %d tours", lengths[i], laps[i][shown]);
                    if (ImGui::RadioButton(label.c_str(), length == i)) party_length_ = i;
                }
                ImGui::PopID();
            } else
                ImGui::Text("%s", TXF("Course choisie par l'hôte : %s, %d tours", courses[shown], laps[length][shown]).c_str());
            ImGui::TextUnformatted(TXF("Pilotes prêts : %d/%d", party_.ready_count, party_.players).c_str());
            if (ImGui::Checkbox(TX("Je suis prêt"), &party_.ready)) party_request_ = PartyRequest::ToggleReady;
            ImGui::AlignTextToFramePadding();
            ImGui::Text("%s", TX("Boîte de vitesses"));
            ImGui::SameLine();
            if (ImGui::RadioButton(TX("Automatique"), !party_manual_)) party_manual_ = false;
            ImGui::SameLine();
            if (ImGui::RadioButton(TX("Manuelle"), party_manual_)) party_manual_ = true;
            ImGui::Spacing();
        }
        if (party_.mode == Party::Host) {
            ImGui::BeginDisabled(!party_.can_start);
            if (ImGui::Button(TX("Lancer la partie"))) party_request_ = PartyRequest::Start;
            ImGui::EndDisabled();
            ImGui::SameLine();
        }
        if (ImGui::Button(TX("Quitter la partie"))) party_request_ = PartyRequest::Leave;
        if (!party_.internet.empty() && !(party_.internet_failed && party_.relay_ready)) { // the relay does: no router to set
            if (party_.internet_failed) ImGui::TextColored(ImVec4(1.f, .75f, .35f, 1.f), "%s", party_.internet.c_str());
            else ImGui::TextDisabled("%s", party_.internet.c_str());
        }
        if (!party_.relay.empty()) {
            if (party_.relay_failed) ImGui::TextColored(ImVec4(1.f, .75f, .35f, 1.f), "%s", party_.relay.c_str());
            else ImGui::TextDisabled("%s", party_.relay.c_str());
        }
    }
    ImGui::PopTextWrapPos();
#ifdef _WIN32
    heading(TX("Joueurs sur ce PC"));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + std::min(760 * u, ImGui::GetContentRegionAvail().x));
    ImGui::TextWrapped("%s", TX("Sur l'accueil, choisissez 2 ou 3 joueurs puis Jouer. Course de jour sur Beginner. À deux, vous pouvez brancher deux manettes sans volant. Sinon, J1 joue au clavier ou au volant et les autres ont chacun une manette."));
    ImGui::PopTextWrapPos();
#endif
    if (from_home) return; // manual cabinet wiring belongs to --arcade
    heading(TX("Anneau de bornes (ancien mode, réglages à la main)"));
    if (ImGui::Checkbox(TX("Relier à d'autres bornes"), &cfg_.link)) cfg_.save();
    ImGui::BeginDisabled(!cfg_.link);
    ImGui::SetNextItemWidth(200 * u);
    if (ImGui::InputInt(TX("Port de cette borne"), &cfg_.link_port, 0, 0)) {
        cfg_.link_port = std::clamp(cfg_.link_port, 1, 65535);
        cfg_.save();
    }
    ImGui::SetNextItemWidth(200 * u);
    if (ImGui::InputText(TX("Borne suivante (hôte:port)"), link_next_buf_, sizeof link_next_buf_)) {
        cfg_.link_next = link_next_buf_;
        cfg_.save();
    }
    if (ImGui::Checkbox(TX("Synchroniser les images (chaque borne attend la principale)"), &cfg_.link_framesync)) cfg_.save();
    ImGui::EndDisabled();
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + std::min(640 * u, ImGui::GetContentRegionAvail().x));
    ImGui::TextWrapped("%s", TXF("Réseau : %s", link_status_.c_str()).c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::TextDisabled(TX("Les bornes se relient en anneau par le réseau (Wi-Fi ou câble) : chacune écoute sur son\n"
                        "port et se connecte à la suivante ; à deux, chacune a l'autre pour suivante. Tous les\n"
                        "ordinateurs peuvent prendre le même port, par exemple 15112, et Borne suivante =\n"
                        "adresse de l'autre ordinateur:15112. En mode test (F2) > GAME SYSTEM, régler LINK ID\n"
                        "(une MASTER, les autres SLAVE) et un CAR NUMBER différent sur chacune. Le jeu de 1994\n"
                        "(révision A) permet le jeu en réseau."));
}

// The next checkbox on the same line when it fits there, else on its own.
static void same_line_checkbox(const char *label) {
    const ImGuiStyle &style = ImGui::GetStyle();
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    const float need = style.ItemSpacing.x + ImGui::GetFrameHeight() + style.ItemInnerSpacing.x + ImGui::CalcTextSize(label, nullptr, true).x;
    if (ImGui::GetItemRectMax().x + need <= right) ImGui::SameLine();
}

void Launcher::page_controls(const Devices &devices, bool from_home, float u) {
    SDL_Gamepad *pad = devices.pad;
    heading(TX("Commandes"));
            Controls &c = cfg_.controls;
            ImGui::Spacing();
            ImGui::Text("%s", TXF("Manette : %s", pad ? SDL_GetGamepadName(pad) : TXL("aucune connectée")).c_str());
            std::string joys;
            for (SDL_Joystick *j : devices.joys) {
                const char *n = SDL_GetJoystickName(j);
                joys += (joys.empty() ? "" : ", ") + std::string(n ? n : "joystick");
            }
            ImGui::TextWrapped("%s", TXF("Volants et joysticks : %s", joys.empty() ? TXL("aucun connecté") : joys.c_str()).c_str());
            // live meters
            const bool *keys = SDL_GetKeyboardState(nullptr);
            const float steer = c.value(SteerRight, keys, devices) - c.value(SteerLeft, keys, devices);
            char label[32];
            std::snprintf(label, sizeof label, "%+.2f", c.steer_invert ? -steer : steer);
            ImGui::ProgressBar(0.5f + 0.5f * (c.steer_invert ? -steer : steer), ImVec2(200 * u, 0), label);
            ImGui::SameLine();
            ImGui::TextUnformatted(TX("Direction"));
            const float acc = c.value(Accelerate, keys, devices), brk = c.value(Brake, keys, devices);
            ImGui::ProgressBar(acc, ImVec2(200 * u, 0));
            ImGui::SameLine();
            ImGui::TextUnformatted(TX("Accélérateur"));
            ImGui::ProgressBar(brk, ImVec2(200 * u, 0));
            ImGui::SameLine();
            ImGui::TextUnformatted(TX("Frein"));
            ImGui::SetNextItemWidth(200 * u);
            if (ImGui::SliderFloat(TX("Zone morte"), &c.deadzone, 0.0f, 0.4f, "%.2f")) cfg_.save();
            same_line_checkbox(TX("Inverser la direction"));
            if (ImGui::Checkbox(TX("Inverser la direction"), &c.steer_invert)) cfg_.save();
            ImGui::SetNextItemWidth(200 * u);
            if (ImGui::SliderFloat(TX("Zone morte du volant (expérimental)"), &c.joy_deadzone, 0.0f, 0.4f, "%.2f")) cfg_.save();
            ImGui::SetNextItemWidth(200 * u);
            int wheel_sensitivity = int(c.wheel_sensitivity * 100.0f + 0.5f);
            if (ImGui::SliderInt(TX("Sensibilité du volant"), &wheel_sensitivity, 25, 300, "%d%%")) {
                c.wheel_sensitivity = float(wheel_sensitivity) / 100.0f;
                cfg_.save();
            }
            ImGui::TextDisabled("%s", TXF("100 %% : linéaire. Plus bas : plus doux près du centre. Plus haut : plus vif.\n"
                                "Seulement pour l'axe de direction d'un volant ou joystick ; le braquage complet est conservé.").c_str());
            ImGui::SetNextItemWidth(200 * u);
            int pad_sensitivity = int(c.pad_steer_sensitivity * 100.0f + 0.5f);
            if (ImGui::SliderInt(TX("Sensibilité du stick (manette)"), &pad_sensitivity, 25, 100, "%d%%")) {
                c.pad_steer_sensitivity = float(pad_sensitivity) / 100.0f;
                cfg_.save();
            }
            ImGui::SetNextItemWidth(200 * u);
            int pad_speed = int(c.pad_steer_speed * 100.0f + 0.5f);
            if (ImGui::SliderInt(TX("Vitesse de braquage (manette)"), &pad_speed, 2, 100, pad_speed >= 100 ? TX("Immédiate") : "%d%%")) {
                c.pad_steer_speed = float(pad_speed) / 100.0f;
                cfg_.save();
            }
            ImGui::TextDisabled(TX("Stick de la manette seulement. Sensibilité : plus bas, plus doux près du centre (braquage complet gardé).\n"
                                "Vitesse : à quelle vitesse le volant du jeu suit le stick, par image (100 %% : aussitôt)."));
            ImGui::TextDisabled(TX("Gâchettes, sticks, volants et pédales sont analogiques. Pour affecter un axe de volant ou de pédale,\n"
                                "cliquez sur son bouton, puis tournez le volant ou appuyez sur la pédale aussi loin que vous voulez\n"
                                "le braquage ou la course complète, et relâchez : cela fixe sa plage."));
#ifndef _WIN32 // SDL's own Logitech driver is off on Windows already
            if (ImGui::Checkbox(TX("Ancienne prise en charge des volants Logitech (redémarrer le jeu)"), &cfg_.legacy_logitech_wheels)) cfg_.save();
            ImGui::TextDisabled(TX("Volants Logitech par le pilote du système : nécessaire pour un volant listé mais qui ne fait\n"
                                "rien quand on l'affecte (le Driving Force d'origine). Décoché : le pilote de SDL, qui donne\n"
                                "le retour de force aux volants récents sous macOS. Après un changement, redémarrez et\n"
                                "affectez de nouveau les commandes du volant."));
#endif

            ImGui::SetNextItemWidth(200 * u);
            int ffb = int(cfg_.ffb_strength * 100.0f + 0.5f);
            if (ImGui::SliderInt(TX("Retour de force (expérimental)"), &ffb, 0, 100, ffb ? "%d%%" : TX("Coupé"))) {
                cfg_.ffb_strength = float(ffb) / 100.0f;
                cfg_.save();
            }
            same_line_checkbox(TX("Inverser la force"));
            if (ImGui::Checkbox(TX("Inverser la force"), &cfg_.ffb_invert)) cfg_.save();
            same_line_checkbox(TX("Journal du retour de force"));
            if (ImGui::Checkbox(TX("Journal du retour de force"), &cfg_.ffb_log)) cfg_.save();
#ifdef __linux__ // for Linux drivers without a spring effect (the kernel's Logitech driver)
            if (ImGui::Checkbox(TX("Centrage calculé par le jeu"), &cfg_.ffb_centring_override)) cfg_.save();
            ImGui::SetItemTooltip(TX("Pour un volant qui pousse aux chocs mais ne se recentre pas dans les virages : son pilote\n"
                                  "Linux n'a pas d'effet de ressort (la 1re ligne du journal dit \"spring no\").\n"
                                  "Le recentrage du jeu est alors calculé ici d'après la position du volant et\n"
                                  "envoyé comme une force constante. Laissez décoché si le volant se recentre déjà."));
#endif
            ImGui::TextDisabled(TX("Le moteur du volant de la borne (recentrage, résistance, volant qui tire), sur l'appareil\n"
                                "affecté à la direction ; une manette vibre quand la voiture est poussée. Actuellement : %s.\n"
                                "Volants et retour de force ne sont pas encore testés sur du vrai matériel : avis bienvenus.\n"
                                "Le journal va dans daytona.log, à côté de launcher.ini sous Windows, sinon dans le terminal."), ffb_device_);

            if (ImGui::BeginTable("binds", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
                ImGui::TableSetupColumn(TX("Commande"), ImGuiTableColumnFlags_WidthFixed, 130 * u);
                ImGui::TableSetupColumn(TX("Clavier"), ImGuiTableColumnFlags_WidthFixed, 130 * u);
                ImGui::TableSetupColumn(TX("Manette"), ImGuiTableColumnFlags_WidthFixed, 250 * u);
                ImGui::TableSetupColumn(TX("Volant / joystick (expérimental)"));
                ImGui::TableHeadersRow();
                for (int a = 0; a < kNumActions; a++) {
                    if (from_home && cabinet_only(a)) continue;
                    ImGui::PushID(a);
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(action_name(Action(a)));
                    ImGui::TableNextColumn();
                    const bool cap_key = capture_.capturing(a, BindingCapture::Key);
                    const char *kn = c.bind[a].key == SDL_SCANCODE_UNKNOWN ? "-" : SDL_GetScancodeName(c.bind[a].key);
                    if (ImGui::Button(cap_key ? TX("Appuyez sur une touche...") : kn, ImVec2(120 * u, 0))) capture_.start(a, BindingCapture::Key, devices);
                    ImGui::TableNextColumn();
                    const bool cap_pad = capture_.capturing(a, BindingCapture::Pad);
                    const std::string pn = cap_pad ? TX("Appuyez ou bougez...") : c.bind[a].pad.describe();
                    if (ImGui::Button(pn.c_str(), ImVec2(190 * u, 0))) capture_.start(a, BindingCapture::Pad, devices);
                    ImGui::SameLine();
                    if (ImGui::SmallButton(TX("effacer"))) {
                        c.bind[a].pad = PadInput{};
                        cfg_.save();
                    }
                    ImGui::TableNextColumn();
                    const bool cap_joy = capture_.capturing(a, BindingCapture::Joy);
                    const std::string jn = !cap_joy ? c.bind[a].joy.describe(devices)
                                           : capture_.tracking() ? TX("Aussi loin que voulu, puis relâchez...")
                                                           : TX("Appuyez, ou bougez à fond et relâchez...");
                    if (ImGui::Button(jn.c_str(), ImVec2(300 * u, 0))) capture_.start(a, BindingCapture::Joy, devices);
                    ImGui::SameLine();
                    if (ImGui::SmallButton(TX("effacer##joy"))) {
                        c.bind[a].joy = JoyInput{};
                        cfg_.save();
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            ImGui::TextDisabled(TX("Échap annule une affectation ; Retour arrière efface une touche."));
            if (ImGui::Button(TX("Remettre les réglages par défaut"))) {
                c.set_defaults(from_home);
                cfg_.save();
            }
}

void Launcher::page_sound(float u) {
    heading(TX("Volume"));
    auto percent = [&](const char *label, float &value) { // a 0..1 setting as 0-100%
        ImGui::SetNextItemWidth(320 * u);
        int v = int(value * 100.0f + 0.5f);
        if (ImGui::SliderInt(label, &v, 0, 100, "%d%%")) {
            value = float(v) / 100.0f;
            cfg_.save();
        }
    };
    percent(TX("Volume"), cfg_.volume);
    same_line_checkbox(TX("Muet"));
    if (ImGui::Checkbox(TX("Muet"), &cfg_.mute)) cfg_.save();
    percent(TX("Musique"), cfg_.music_volume);
    percent(TX("Effets"), cfg_.effects_volume);
    ImGui::TextDisabled(TX("L'équilibre entre la musique et tout le reste (moteur, dérapages, chocs).\n"
                        "100 %% et 100 %% : le mélange de la carte son de la borne."));
#ifndef M2_MOBILE
    if (std::strcmp(rt::rom_set_name(), "daytona") == 0) {
        if (ImGui::Checkbox(TX("Annonces de course"), &cfg_.race_announcements)) cfg_.save();
        ImGui::TextWrapped("%s", TX("Départ, points de contrôle et dernier tour. Les autres voix restent audibles."));
    }
    heading(TX("Lecteur en course"));
    auto &player = cfg_.player;
    const auto &music_folder = player.folder(cfg_.music_directory);
    if (ImGui::Checkbox(TX("Ma liste de lecture"), &player.enabled)) cfg_.save();
    same_line_checkbox(TX("Afficher dans le HUD"));
    if (ImGui::Checkbox(TX("Afficher dans le HUD"), &player.visible)) cfg_.save();
    const char *mode_text = player.mode == MusicMode::Shuffle ? TX("Aléatoire") :
                            player.mode == MusicMode::One ? TX("Un morceau en boucle") : TX("Boucle complète");
    const float em=ImGui::GetFontSize(), mode_width=std::max(em*14.f,ImGui::CalcTextSize(mode_text).x+4*em);
    if (ImGui::GetItemRectMax().x+em+mode_width<=ImGui::GetCursorScreenPos().x+ImGui::GetContentRegionAvail().x)
        ImGui::SameLine(0,em);
    const auto mode_button=std::string(mode_text)+"###playlist-mode";
    const bool change_mode=ImGui::Button(mode_button.c_str(),ImVec2(mode_width,0));
    const music_display::Face mode_face{ImGui::GetWindowDrawList(),ImGui::GetItemRectMin(),1.f};
    mode_face.play_mode(.55f*em,(ImGui::GetItemRectSize().y-em)*.5f,1.2f*em,
                        ImGui::GetColorU32(ImGuiCol_Text),player.mode);
    if (change_mode) {
        player.mode=next_mode(player.mode);
        cfg_.save();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s",TX("Boucle complète, un morceau en boucle ou lecture aléatoire."));
    const bool pick_files=ImGui::Button(TX("Choisir mes fichiers audio..."));
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s",TX("Remplace la sélection. MP3, WAV, FLAC. Les fichiers restent à leur emplacement."));
    const bool pick_folder=ImGui::Button(TX("Choisir un dossier..."));
    if (pick_files || pick_folder) {
        bool open;
        {
            std::lock_guard guard(picker_->lock);
            open = !picker_->pending;
            picker_->pending = true;
        }
        if (open) {
            // The dialog can outlive this launcher. Hand off only the result.
            struct Ticket { std::shared_ptr<FolderPicker> picker; bool files; };
            auto *ticket=new Ticket{picker_,pick_files};
            const auto done=+[](void *ctx, const char *const *paths, int) {
                std::unique_ptr<Ticket> ticket(static_cast<Ticket *>(ctx));
                auto &picker=*ticket->picker;
                std::lock_guard guard(picker.lock);
                picker.pending=false;
                if (!paths) { picker.problem="dialog"; return; }
                if (!*paths || !**paths) return; // cancel (some Zenity versions return one empty string): current playlist remains untouched
                if (!ticket->files) { picker.result=*paths; return; }
                MusicFileList selected;
                for (auto p=paths; *p; ++p) {
                    if(!add_music_file(selected,*p)) { picker.problem="selection"; return; }
                }
                picker.files=std::make_shared<const MusicFileList>(std::move(selected));
            };
            const char *initial=music_folder.empty()?nullptr:music_folder.c_str();
            static const SDL_DialogFileFilter filter{"MP3 / WAV / FLAC", "mp3;MP3;wav;WAV;flac;FLAC"};
            if(pick_files) SDL_ShowOpenFileDialog(done,ticket,window_,&filter,1,initial,true);
            else SDL_ShowOpenFolderDialog(done,ticket,window_,initial,false);
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(TX("Actualiser"))) refresh_music_ = true;
    if (!player.directory.empty() || player.files) {
        ImGui::SameLine();
        if (ImGui::Button(TX("Dossier par défaut"))) {
            player.directory.clear();
            player.files.reset();
            music_problem_.clear();
            cfg_.save();
        }
    }
    const auto &path = player.folder(cfg_.music_directory);
    const char *shown = path.empty() ? "musiques-locales" : path.c_str();
    if(player.files) {
        const auto label=std::string(TX("Fichiers"))+" ("+std::to_string(player.files->size())+")###music-selected";
        if(ImGui::TreeNode(label.c_str())) {
            for(const auto &file:*player.files) ImGui::TextWrapped("%s",file.c_str());
            ImGui::TreePop();
        }
    } else {
        if (ImGui::CalcTextSize(shown).x < ImGui::GetContentRegionAvail().x-510*u) ImGui::SameLine();
        ImGui::TextWrapped("%s",shown);
    }
    if (!music_problem_.empty()) {
        ImGui::TextWrapped("%s",TX("Sélection impossible. Tu peux saisir le chemin complet d’un fichier local :"));
        ImGui::SetNextItemWidth(-1);
        if(ImGui::InputTextWithHint("##music-file-path","/…/musique.mp3",music_file_input_,
                                   sizeof music_file_input_,ImGuiInputTextFlags_EnterReturnsTrue)) {
            MusicFileList file;
            std::error_code ec;
            if(add_music_file(file,music_file_input_) && std::filesystem::is_regular_file(
                    std::filesystem::symlink_status(music_file_path(music_file_input_),ec))) {
                player.files=std::make_shared<const MusicFileList>(std::move(file));
                player.enabled=true;
                refresh_music_=true;
                music_problem_.clear();
                music_file_input_[0]=0;
                cfg_.save();
            }
        }
    }
    if (player.enabled) {
        if (song_count_ < 0) ImGui::TextDisabled("%s", TX("Lecture du dossier..."));
        else if (song_count_ == 0) ImGui::TextColored(kAmber,"%s",TX("Aucun morceau lisible. Musique habituelle conservée."));
        else ImGui::TextColored(kMint,"%s",TXF("Morceaux disponibles : %d",song_count_).c_str());
    }
    const char *names[] = {TX("Précédent"), TX("Lecture / Pause"),
                           TX("Suivant"), TX("Vol -"), TX("Vol +"),TX("Mode de lecture"),
                           TX("Muet")};
    static_assert(IM_ARRAYSIZE(names)==MusicPanel::Count);
    if (ImGui::BeginTable("##songkeys", MusicPanel::Count, ImGuiTableFlags_SizingStretchSame)) {
        for (int i=0; i<MusicPanel::Count; ++i) {
            ImGui::TableNextColumn();
            ImGui::PushID(i);
            ImGui::TextWrapped("%s", names[i]);
            const auto key=music_key_label(player.keys[i]);
            const float button_width = ImGui::GetContentRegionAvail().x;
            if (ImGui::Button(music_key_==i ? "..." : key.c_str(), ImVec2(-1,0))) {
                music_key_=i;
                key_conflict_=false;
            }
            if (music_key_ != i && ImGui::CalcTextSize(key.c_str()).x + 2 * ImGui::GetStyle().FramePadding.x > button_width)
                ImGui::SetItemTooltip("%s",key.c_str());
            if (player.keys[i]!=SDL_SCANCODE_UNKNOWN && player.conflict(i,player.keys[i],cfg_.controls))
                ImGui::TextColored(kAmber,"%s",TX("Déjà utilisée"));
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (key_conflict_) ImGui::TextColored(kAmber,"%s",TX("Touche réservée ou déjà attribuée."));
    if (music_key_>=0) ImGui::TextDisabled("%s",TX("Appuyez sur une touche. Échap pour annuler."));
    ImGui::TextWrapped("%s", TX("WAV, MP3 et FLAC. Position et taille dans Image et HUD."));
    if (ImGui::Button(TX("Rétablir les touches"))) {
        player.keys = MusicPanel{}.keys;
        player.default_mute_key();
        music_key_ = -1;
        key_conflict_ = false;
        cfg_.save();
    }
    heading(TX("Bande-son du circuit"));
    {   // the music selector: one card per version, with what is found on this PC
        std::string root = cfg_.music_directory;
        if (root.empty()) {
            const char *base = SDL_GetBasePath();
            root = std::string(base ? base : "") + "musiques-locales";
        }
        if (root.back() != '/' && root.back() != '\\') root += '/';
        struct Card { MusicVersion version; const char *name, *about; };
        const Card cards[] = {
            {MusicVersion::Arcade, TX("Arcade"), TX("La musique de la borne, jouée par sa carte son. Toujours disponible.")},
            {MusicVersion::SaturnWindows, TX("Saturn / Windows (CD)"), TX("Les pistes du CD, en fichiers WAV que vous avez extraits de votre disque.")},
            {MusicVersion::Dreamcast, TX("Dreamcast"), TX("Les pistes de la version Dreamcast, en fichiers WAV extraits de votre disque.")},
        };
        const float card_w = std::max(260 * u, (ImGui::GetContentRegionAvail().x - 2 * ImGui::GetStyle().ItemSpacing.x) / 3);
        const float card_h = ImGui::GetFontSize() * 6.2f;
        const bool row = ImGui::GetContentRegionAvail().x >= 3 * card_w; // else one under the other
        for (int k = 0; k < 3; k++) {
            const Card &c = cards[k];
            const bool chosen = cfg_.music_version == c.version;
            const bool decoded = chosen && c.version != MusicVersion::Arcade && circuit_track_count_ >= 0;
            int found = 3;
            if (decoded) found = circuit_track_count_;
            else if (c.version != MusicVersion::Arcade) {
                found = 0;
                for (int slot = 0; slot < 3; slot++)
                    for (const char *name : music_paths(c.version, slot)) {
                        if (!name) break;
                        std::error_code ec;
                        if (std::filesystem::is_regular_file(std::filesystem::u8path(root + name), ec)) { ++found; break; }
                    }
            }
            if (k && row) ImGui::SameLine();
            ImGui::PushID(k);
            const ImVec2 a = ImGui::GetCursorScreenPos();
            if (ImGui::InvisibleButton("card", ImVec2(row ? card_w : ImGui::GetContentRegionAvail().x, card_h)) && !chosen) {
                cfg_.music_version = c.version;
                cfg_.save();
            }
            const bool hot = ImGui::IsItemHovered() || ImGui::IsItemFocused();
            const ImVec2 b = ImGui::GetItemRectMax();
            ImDrawList *dl = ImGui::GetWindowDrawList();
            const float r = 10 * scale_, pad = 16 * scale_;
            dl->AddRectFilled(a, b, ImGui::GetColorU32(chosen ? ImVec4(0.10f, 0.30f, 0.30f, 1) : hot ? kFieldHover : kField), r);
            dl->AddRect(a, b, ImGui::GetColorU32(chosen ? kMint : ImVec4(0.63f, 0.83f, 0.93f, 0.35f)), r, 0, (chosen ? 3 : 1.5f) * scale_);
            ImGui::PushFont(display_, ImGui::GetFontSize() * 1.15f);
            dl->AddText(ImVec2(a.x + pad, a.y + pad), ImGui::GetColorU32(chosen ? kMint : kCream), c.name);
            const float title_h = ImGui::GetFontSize();
            ImGui::PopFont();
            ImGui::PushFont(nullptr, ImGui::GetFontSize() * 0.82f);
            dl->AddText(nullptr, 0, ImVec2(a.x + pad, a.y + pad + title_h + 6 * scale_), ImGui::GetColorU32(kSubdued),
                        c.about, nullptr, b.x - a.x - 2 * pad);
            const std::string state = c.version == MusicVersion::Arcade ? std::string(TX("Dans la ROM"))
                                    : found == 3 ? std::string(TX("3 pistes sur 3 trouvées"))
                                    : decoded ? TXF("Morceaux disponibles : %d", found)
                                    : found ? TXF("%d pistes sur 3 trouvées", found) : std::string(TX("Fichiers absents"));
            dl->AddText(ImVec2(a.x + pad, b.y - pad - ImGui::GetFontSize()),
                        ImGui::GetColorU32(found == 3 ? kMint : found ? kAmber : ImVec4(1, 0.55f, 0.45f, 1)),
                        (chosen ? state + "   /   " + TX("Choisie") : state).c_str());
            ImGui::PopFont();
            ImGui::PopID();
        }
        char dir[1024];
        std::snprintf(dir, sizeof dir, "%s", cfg_.music_directory.c_str());
        ImGui::SetNextItemWidth(-1);
        ImGui::TextUnformatted(TX("Dossier des musiques (vide : musiques-locales, à côté du jeu)"));
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputText("##music_directory", dir, sizeof dir, ImGuiInputTextFlags_EnterReturnsTrue)) {
            cfg_.music_directory = dir;
            cfg_.save();
        }
        ImGui::PushTextWrapPos();
        ImGui::TextDisabled("%s", TX("Les fichiers restent sur ce PC : le jeu ne les copie ni ne les envoie. S'il manque une piste, la musique de la borne la remplace."));
        ImGui::PopTextWrapPos();
    }
#endif
    heading(TX("Moteur du son"));
    if (ImGui::Checkbox(TX("Son natif (expérimental, réinitialiser)"), &cfg_.native_audio)) cfg_.save();
    ImGui::TextDisabled(TX("Séquenceur et mixeur natifs ; le son de référence reste disponible pour comparer."));
}

} // namespace app
