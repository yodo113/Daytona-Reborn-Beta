#include "app/wheel_screen.h"
#include "app/i18n.h"
#include "app/i18n_mark.h"
#include "app/wheel_catalog.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace app {

namespace {

enum InputKind { InButton = 1, InHat, InAxis };

// The connected device with this instance id, or null.
SDL_Joystick *joystick(const Devices &d, SDL_JoystickID id) {
    for (SDL_Joystick *j : d.joys)
        if (SDL_GetJoystickID(j) == id) return j;
    return nullptr;
}

// Whether a binding names this device (exactly, or the same model: see Devices::matching).
bool on_device(const JoyInput &in, SDL_Joystick *j) {
    return in.kind != JoyInput::None && j && same_model(in.guid, joystick_guid(j));
}

bool is_axis_action(int a) { return a == SteerLeft || a == SteerRight || a == Accelerate || a == Brake; }

int input_slot(const Binding &b, SDL_Joystick *j, int kind, int index, int mask) {
    for (size_t i = 0; i <= b.extra.size(); ++i) {
        const JoyInput &in = b.input(i);
        if (in.index != index || !on_device(in, j)) continue;
        if ((kind == InButton && in.kind == JoyInput::Button) ||
            (kind == InHat && in.kind == JoyInput::Hat && in.mask == mask) ||
            (kind == InAxis && in.kind == JoyInput::Axis)) return int(i);
    }
    return -1;
}

// The actions this device's input gives (one entry each).
std::vector<int> actions_for(const Controls &c, SDL_Joystick *j, int kind, int index, int mask, bool from_home) {
    std::vector<int> out;
    for (int a = 0; a < kNumActions; a++) {
        if (from_home && cabinet_only(a)) continue;
        if (input_slot(c.bind[a], j, kind, index, mask) >= 0) out.push_back(a);
    }
    return out;
}

// Two actions on one input conflict, except an axis split in two halves
// (steering left and right, combined pedals: accelerator one way, brake the other).
bool conflicting(const Controls &c, const std::vector<int> &acts) {
    if (acts.size() < 2) return false;
    for (size_t i = 0; i < acts.size(); i++)
        for (size_t k = i + 1; k < acts.size(); k++) {
            const JoyInput &x = c.bind[acts[i]].joy, &y = c.bind[acts[k]].joy;
            if (x.kind != JoyInput::Axis) return true;
            if ((x.full > x.rest) == (y.full > y.rest)) return true; // the same half twice
        }
    return false;
}

std::string action_list(const std::vector<int> &acts) {
    std::string s;
    for (int a : acts) s += (s.empty() ? "" : ", ") + std::string(action_name(Action(a)));
    return s.empty() ? std::string(TX("aucune fonction")) : s;
}

void gauge(const char *label, float v, bool centred, float k) {
    char text[32];
    std::snprintf(text, sizeof text, centred ? "%+.2f" : "%.0f %%", centred ? v : v * 100.f);
    ImGui::ProgressBar(centred ? 0.5f + 0.5f * std::clamp(v, -1.f, 1.f) : std::clamp(v, 0.f, 1.f), ImVec2(220 * k, 0), text);
    ImGui::SameLine();
    ImGui::TextUnformatted(label);
}

} // namespace


void WheelScreen::preview_event(const SDL_Event &event) {
    switch (event.type) {
    case SDL_EVENT_JOYSTICK_ADDED: preview_id_ = event.jdevice.which; break;
    case SDL_EVENT_JOYSTICK_BUTTON_DOWN: preview_id_ = event.jbutton.which; break;
    case SDL_EVENT_JOYSTICK_HAT_MOTION:
        if (event.jhat.value) preview_id_ = event.jhat.which;
        break;
    case SDL_EVENT_JOYSTICK_AXIS_MOTION:
        if (std::abs(int(event.jaxis.value)) > 8192) preview_id_ = event.jaxis.which;
        break;
    }
}

bool WheelScreen::draw_preview(const Config &cfg, const Devices &devices) {
    SDL_Joystick *j = joystick(devices, preview_id_);
    if (!j && !devices.joys.empty()) j = devices.joys.front();
    if (!j) return false;

    const auto id = SDL_GetJoystickID(j);
    SDL_Gamepad *pad = SDL_GetGamepadFromID(id);
    const auto *name = SDL_GetJoystickName(j);
    bool exact = false;
    const auto &model = wheels::identify(SDL_GetJoystickVendor(j), SDL_GetJoystickProduct(j), name, pad != nullptr, exact);
    const bool wheel = model.role == wheels::Role::Base || SDL_GetJoystickType(j) == SDL_JOYSTICK_TYPE_WHEEL;
    const auto type = pad ? SDL_GetRealGamepadType(pad) : SDL_GAMEPAD_TYPE_UNKNOWN;
    const bool ps = type == SDL_GAMEPAD_TYPE_PS3 || type == SDL_GAMEPAD_TYPE_PS4 || type == SDL_GAMEPAD_TYPE_PS5;
    const bool xbox = type == SDL_GAMEPAD_TYPE_XBOX360 || type == SDL_GAMEPAD_TYPE_XBOXONE;

    const auto view = ImGui::GetMainViewport();
    // Over the scene at the right of the home, under the band (home_menu.cpp:
    // `unit` is 1 at 1920x1080, the scene starts at 954).
    const float unit = std::min(view->Size.y / 1080.f, view->Size.x / 1300.f);
    const float s = std::min(1.2f * unit, (view->Size.x - 978 * unit) / 440.f);
    const ImVec2 origin(view->Pos.x + view->Size.x - 24*unit - 440*s, view->Pos.y + 184*unit);
    auto pos = [&](float x, float y) { return ImVec2(origin.x+x*s, origin.y+y*s); };
    ImGui::SetCursorScreenPos(origin);
    const bool clicked = ImGui::InvisibleButton("##controller-preview", {440*s,90*s}, ImGuiButtonFlags_EnableNav);
    if (clicked) selected_ = id;
    auto *d = ImGui::GetWindowDrawList();
    const auto mint = IM_COL32(255,210,30,255), white = IM_COL32(255,255,255,255);
    d->AddRectFilled(origin,pos(440,90),IM_COL32(6,48,127,255),14*s);
    d->AddRect(origin,pos(440,90),ImGui::IsItemHovered() || ImGui::IsItemFocused() ? mint : IM_COL32(122,178,255,255),14*s,0,2.5f*s);
    int pressed = -1;
    for (int i=0; i<SDL_GetNumJoystickButtons(j); ++i) {
        if (SDL_GetJoystickButton(j,i)) { pressed=i; break; }
    }
    if (wheel) {
        int axis = 0;
        for (Action a : {SteerLeft, SteerRight}) {
            const JoyInput &binding = cfg.controls.bind[a].joy;
            if (binding.kind == JoyInput::Axis && on_device(binding,j)) axis = binding.index;
        }
        const float angle = axis < SDL_GetNumJoystickAxes(j) ? SDL_GetJoystickAxis(j,axis) * (2.4f/32768.f) : 0.f;
        d->AddCircle(pos(40,41),25*s,white,32,3*s);
        for (float spoke : {0.f, 2.1f, -2.1f}) {
            const float a = angle + spoke;
            d->AddLine(pos(40,41),pos(40+25*std::sin(a),41-25*std::cos(a)),spoke==0.f ? mint : white,3*s);
        }
        d->AddCircleFilled(pos(40,41),6*s,pressed>=0 ? mint : white);
    } else if (pad) {
        // The left stick sits high on Xbox and alongside the right stick on PlayStation.
        d->AddRectFilled(pos(9,23),pos(73,54),IM_COL32(40,96,196,255),12*s);
        d->AddLine(pos(19,42),pos(13,59),white,5*s);
        d->AddLine(pos(62,42),pos(69,59),white,5*s);
        auto stick = [&](float x,float y, SDL_GamepadAxis ax, SDL_GamepadAxis ay) {
            d->AddCircle(pos(x,y),6*s,white);
            d->AddCircleFilled(pos(x+4*SDL_GetGamepadAxis(pad,ax)/32768.f,y+4*SDL_GetGamepadAxis(pad,ay)/32768.f),3*s,mint);
        };
        stick(ps?32:24,ps?48:34,SDL_GAMEPAD_AXIS_LEFTX,SDL_GAMEPAD_AXIS_LEFTY);
        stick(46,48,SDL_GAMEPAD_AXIS_RIGHTX,SDL_GAMEPAD_AXIS_RIGHTY);
        for (int b=0; b<4; ++b) {
            constexpr float x[]={59,65,53,59}, y[]={41,35,35,29};
            d->AddCircleFilled(pos(x[b],y[b]),2.6f*s,SDL_GetGamepadButton(pad,SDL_GamepadButton(b)) ? mint : white);
        }
    } else {
        for (int i=0;i<4;++i)
            d->AddCircleFilled(pos(29+19*(i%2),32+18*(i/2)),6*s,i==pressed ? mint : white);
    }
    const char *family = wheel ? TX("Volant") : ps ? "PlayStation" : xbox ? "Xbox" : pad ? TX("Manette") : TX("Périphérique");
    std::string status = family;
    if (pressed>=0) status += "  /  " + TXF("Bouton %d",pressed+1);
    d->PushClipRect(pos(83,0),pos(430,90),true);
    const char *shown = name ? name : family;
    const float wide = ImGui::GetFont()->CalcTextSizeA(24*s,FLT_MAX,0,shown).x;
    const float size = std::clamp(24*s*342*s/std::max(wide,1.f),17*s,24*s);
    d->AddText(ImGui::GetFont(),size,pos(84,14+(24-size/s)/2),white,shown);
    d->AddText(ImGui::GetFont(),22*s,pos(84,50),mint,status.c_str());
    d->PopClipRect();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s",name ? name : family);
    return clicked;
}

void WheelScreen::close() {
    haptic_.stop();
    capture_.cancel();
    last_effect_ = -1;
    answer_.clear();
}

bool WheelScreen::handle_event(const SDL_Event &e, Config &cfg, const Devices &) {
    if (e.type == SDL_EVENT_JOYSTICK_REMOVED) {
        haptic_.device_removed(e.jdevice.which); // unplugged: the test stops
        if (e.jdevice.which == caps_for_) caps_for_ = 0;
    }
    bool changed = false;
    const bool used = capture_.handle_event(e, cfg.controls, changed);
    if (changed) cfg.save();
    return used;
}

WheelScreen::Result WheelScreen::draw(Config &cfg, const Devices &devices, bool embedded, bool from_home) {
    Controls &c = cfg.controls;
    haptic_.update();
    Result result = Stay;
    // Embedded in the settings' Wheels page: their window, their large text;
    // the sizes follow it (k is 1 at the 13 px text of the screen alone).
    const float k = embedded ? std::max(1.f, ImGui::GetFontSize() / 15.f) : 1.f;
    if (!embedded) {
        const auto *view = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(view->Pos);
        ImGui::SetNextWindowSize(view->Size);
        ImGui::Begin(TX("Volants"), nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
        if (ImGui::Button(TX("Retour"), ImVec2(140, 36))) result = Back;
        ImGui::SameLine();
    }
    ImGui::TextWrapped("%s", TX("Volants, pédaliers et leviers : identifier, tester et affecter. Les affectations sont celles de la course."));

    // The devices: SDL's list (a gamepad is also a joystick).
    if (!joystick(devices, selected_)) selected_ = devices.joys.empty() ? 0 : SDL_GetJoystickID(devices.joys.front());
    ImGui::BeginChild("devices", ImVec2(embedded ? std::min(420 * k, ImGui::GetContentRegionAvail().x * 0.36f) : 330.f, embedded ? ImGui::GetContentRegionAvail().y : 0), ImGuiChildFlags_Borders);
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(TX("Périphériques connectés"));
    ImGui::Separator();
    if (devices.joys.empty()) ImGui::TextWrapped("%s", TX("Aucun. Branchez le volant, attendez quelques secondes ; sous Windows, vérifiez qu'il apparaît dans « Configurer les contrôleurs de jeu USB » (joy.cpl)."));
    for (SDL_Joystick *j : devices.joys) {
        const SDL_JoystickID id = SDL_GetJoystickID(j);
        const std::string guid = joystick_guid(j);
        bool exact = false;
        const wheels::Model &auto_model = wheels::identify(SDL_GetJoystickVendor(j), SDL_GetJoystickProduct(j),
                                                           SDL_GetJoystickName(j), SDL_IsGamepad(id), exact);
        const wheels::Model *pick = wheels::model_by_id(wheels::chosen(cfg.wheel_model, guid));
        const wheels::Model &m = pick ? *pick : auto_model;
        const std::string title = (*m.brand ? std::string(m.brand) + " " : std::string()) + i18n::tx(m.name);
        ImGui::PushID(int(id));
        if (ImGui::Selectable(title.c_str(), selected_ == id)) selected_ = id;
        const char *name = SDL_GetJoystickName(j);
        ImGui::TextDisabled("%s - %s", wheels::role_name(m.role), name ? name : "?");
        ImGui::PopID();
    }
    ImGui::PopTextWrapPos();
    ImGui::EndChild();
    ImGui::SameLine();

    ImGui::BeginChild("detail", ImVec2(0, embedded ? ImGui::GetContentRegionAvail().y : 0));
    ImGui::PushTextWrapPos(0);
    // The diagram and the bars keep to the column when large text leaves it narrow.
    const float column = ImGui::GetContentRegionAvail().x;
    const float z = embedded ? std::min(k, column / 575.f) : k;
    // The next button on the same line when it fits there.
    auto beside = [&](const char *label) {
        const ImGuiStyle &style = ImGui::GetStyle();
        const float need = style.ItemSpacing.x + ImGui::CalcTextSize(label, nullptr, true).x + 2 * style.FramePadding.x;
        if (ImGui::GetItemRectMax().x + need <= ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x) ImGui::SameLine();
    };
    SDL_Joystick *j = joystick(devices, selected_);
    if (!j) {
        ImGui::TextUnformatted(TX("Choisissez un périphérique à gauche."));
        ImGui::PopTextWrapPos();
        ImGui::EndChild();
        if (!embedded) ImGui::End();
        return result;
    }
    const std::string guid = joystick_guid(j);
    bool exact = false;
    const Uint16 vid = SDL_GetJoystickVendor(j), pid = SDL_GetJoystickProduct(j);
    const wheels::Model &auto_model = wheels::identify(vid, pid, SDL_GetJoystickName(j), SDL_IsGamepad(selected_), exact);
    const std::string chosen = wheels::chosen(cfg.wheel_model, guid);
    const wheels::Model *pick = wheels::model_by_id(chosen);
    const wheels::Model &model = pick ? *pick : auto_model;
    const int nb = SDL_GetNumJoystickButtons(j), na = SDL_GetNumJoystickAxes(j), nh = SDL_GetNumJoystickHats(j);

    // Identity and the model chosen by hand.
    ImGui::Text("%s", TXF("USB %04x:%04x, %d boutons, %d axes, %d croix%s", vid, pid, nb, na, nh,
                          SDL_IsGamepad(selected_) ? TXL(", aussi vu comme manette") : "").c_str());
    if (!exact && !pick)
        ImGui::TextWrapped("%s", TXF("Modèle non reconnu%s : profil générique. Choisissez le modèle ci-dessous s'il figure dans la liste.",
                                     *wheels::brand_of_vendor(vid) ? (std::string(" (") + wheels::brand_of_vendor(vid) + ")").c_str() : "").c_str());
    if (vid == 0x044f && !exact && !pick) {
        if (pid == 0xb696) ImGui::TextDisabled("%s", "044F:B696   T248 / T598 ?");
        if (pid == 0xb66d) ImGui::TextDisabled("%s", "044F:B66D   T300 RS / T598 ?");
        if (pid == 0xb691) ImGui::TextDisabled("%s", "044F:B691   TS-XW / T598 ?");
        if (pid == 0xb6a1 || pid == 0xb6a5) ImGui::TextDisabled("%s", "Thrustmaster T598 ?");
    }
    if (model.role == wheels::Role::Base)
        ImGui::TextDisabled("%s", TX("La jante envoie ses boutons par la base : SDL ne dit pas quelle jante est montée."));
    ImGui::SetNextItemWidth(std::min(380 * k, column - ImGui::CalcTextSize(TX("Modèle")).x - 24 * z));
    const std::string current = chosen.empty() ? std::string(TX("Automatique : ")) + (*auto_model.brand ? std::string(auto_model.brand) + " " : "") + i18n::tx(auto_model.name)
                                               : (*model.brand ? std::string(model.brand) + " " : "") + i18n::tx(model.name);
    if (ImGui::BeginCombo(TX("Modèle"), current.c_str())) {
        if (ImGui::Selectable(TX("Automatique"), chosen.empty())) cfg.wheel_model = wheels::choose(cfg.wheel_model, guid, ""), cfg.save();
        int count = 0;
        const wheels::Model *all = wheels::models(count);
        for (int i = 0; i < count; i++) {
            const std::string label = (*all[i].brand ? std::string(all[i].brand) + " " : "") + i18n::tx(all[i].name) + "##" + all[i].id;
            if (ImGui::Selectable(label.c_str(), &all[i] == pick)) cfg.wheel_model = wheels::choose(cfg.wheel_model, guid, all[i].id), cfg.save();
        }
        ImGui::EndCombo();
    }

    // The diagram. Each button, hat direction and axis lights up when used;
    // a click shows what it gives and changes it.
    const float W = 560 * z, H = 330 * z;
    const ImVec2 o = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("diagram", ImVec2(W, H));
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImU32 line = IM_COL32(122, 178, 255, 255), dim = IM_COL32(3, 26, 77, 255), lit = IM_COL32(255, 210, 30, 255);
    const ImU32 bound = IM_COL32(255, 160, 20, 255), clash = IM_COL32(255, 80, 80, 255), text = IM_COL32(255, 255, 255, 255);
    dl->AddRect(o, ImVec2(o.x + W, o.y + H), dim, 6.f * z);
    int drawn_buttons = 0;
    ImGui::PushFont(nullptr, 13.f * z); // the numbers in the circles
    auto slot = [&](ImVec2 p, float r, int kind, int index, int mask, bool on, const char *label) {
        r *= z;
        const std::vector<int> acts = actions_for(c, j, kind, index, mask, from_home);
        dl->AddCircleFilled(p, r, on ? lit : dim);
        dl->AddCircle(p, r, conflicting(c, acts) ? clash : acts.empty() ? line : bound, 0, acts.empty() ? 1.f : 2.5f * z);
        const ImVec2 ts = ImGui::CalcTextSize(label);
        dl->AddText(ImVec2(p.x - ts.x / 2, p.y - ts.y / 2), on ? IM_COL32(12, 14, 20, 255) : text, label);
        if (ImGui::IsMouseHoveringRect(ImVec2(p.x - r, p.y - r), ImVec2(p.x + r, p.y + r))) {
            ImGui::SetTooltip("%s", (std::string(label) + " : " + action_list(acts) + (conflicting(c, acts) ? std::string(TX(" (conflit)")) : "")).c_str());
            if (ImGui::IsMouseClicked(0)) {
                popup_kind_ = kind, popup_index_ = index, popup_mask_ = mask;
                ImGui::OpenPopup("assign");
            }
        }
    };
    auto button_slot = [&](ImVec2 p, float r, int b) {
        char label[8];
        std::snprintf(label, sizeof label, "%d", b + 1);
        slot(p, r, InButton, b, 0, SDL_GetJoystickButton(j, b), label);
        drawn_buttons = std::max(drawn_buttons, b + 1);
    };
    auto hat_slots = [&](ImVec2 p, int h) {
        const Uint8 v = SDL_GetJoystickHat(j, h);
        const int dirs[4] = {SDL_HAT_UP, SDL_HAT_RIGHT, SDL_HAT_DOWN, SDL_HAT_LEFT};
        const ImVec2 at[4] = {{0, -18 * z}, {18 * z, 0}, {0, 18 * z}, {-18 * z, 0}};
        const char *names[4] = {"^", ">", "v", "<"};
        for (int k = 0; k < 4; k++) slot(ImVec2(p.x + at[k].x, p.y + at[k].y), 8, InHat, h, dirs[k], (v & dirs[k]) != 0, names[k]);
    };
    auto axis_bar = [&](ImVec2 p, float w, float h, int a, bool vertical) {
        w *= z, h *= z;
        const float v = (SDL_GetJoystickAxis(j, a) + 32768.f) / 65535.f;
        const std::vector<int> acts = actions_for(c, j, InAxis, a, 0, from_home);
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), dim, 3.f);
        if (vertical) dl->AddRectFilled(ImVec2(p.x, p.y + h * (1 - v)), ImVec2(p.x + w, p.y + h), lit, 3.f);
        else dl->AddRectFilled(p, ImVec2(p.x + w * v, p.y + h), lit, 3.f);
        dl->AddRect(p, ImVec2(p.x + w, p.y + h), conflicting(c, acts) ? clash : acts.empty() ? line : bound, 3.f, 0, acts.empty() ? 1.f : 2.5f * z);
        char label[16];
        std::snprintf(label, sizeof label, TX("Axe %d"), a + 1);
        dl->AddText(ImVec2(p.x, p.y + h + 2 * z), text, label);
        if (ImGui::IsMouseHoveringRect(p, ImVec2(p.x + w, p.y + h))) {
            ImGui::SetTooltip("%s", (std::string(label) + " : " + action_list(acts)).c_str());
            if (ImGui::IsMouseClicked(0)) {
                popup_kind_ = InAxis, popup_index_ = a, popup_mask_ = 0;
                ImGui::OpenPopup("assign");
            }
        }
    };
    const ImVec2 centre(o.x + W * 0.36f, o.y + H * 0.5f);
    switch (model.role) {
    case wheels::Role::Base: {
        // The rim turns with the steering axis bound on it (else axis 1).
        int steer_axis = 0;
        for (int a : {SteerRight, SteerLeft})
            if (c.bind[a].joy.kind == JoyInput::Axis && on_device(c.bind[a].joy, j)) steer_axis = c.bind[a].joy.index;
        const float turn = na > steer_axis ? SDL_GetJoystickAxis(j, steer_axis) / 32768.f : 0.f;
        const float R = 135 * z, angle = turn * 2.4f; // drawn turn, not the real lock
        dl->AddCircle(centre, R, line, 64, 9.f * z);
        dl->AddCircleFilled(centre, 34 * z, dim);
        for (float spoke : {-1.5708f, 0.5236f, 2.618f}) {
            const float s = spoke + angle;
            dl->AddLine(ImVec2(centre.x + 34 * z * std::cos(s), centre.y + 34 * z * std::sin(s)),
                        ImVec2(centre.x + (R - 5 * z) * std::cos(s), centre.y + (R - 5 * z) * std::sin(s)), line, 6.f * z);
        }
        dl->AddCircleFilled(ImVec2(centre.x + R * std::sin(angle), centre.y - R * std::cos(angle)), 7 * z, bound); // top mark
        // Buttons in two arcs on the face, then the hats under the hub.
        const int face = std::min(nb, 24);
        for (int b = 0; b < face; b++) {
            const int side = b % 2, row = b / 2;
            const float a = (side ? -0.95f : 0.95f + 3.1416f) + (side ? 1 : -1) * row * 0.17f;
            button_slot(ImVec2(centre.x + 85 * z * std::cos(a), centre.y + 85 * z * std::sin(a)), 11, b);
        }
        for (int h = 0; h < std::min(nh, 2); h++) hat_slots(ImVec2(centre.x + (-25 + h * 50) * z, centre.y + 58 * z), h);
        for (int a = 0; a < std::min(na, 6); a++) axis_bar(ImVec2(o.x + W * 0.74f, o.y + (20 + a * 50) * z), 130, 16, a, false);
        break;
    }
    case wheels::Role::Pedals:
    case wheels::Role::Handbrake:
        for (int a = 0; a < std::min(na, 4); a++) axis_bar(ImVec2(o.x + (40 + a * 110) * z, o.y + 40 * z), 60, 220, a, true);
        for (int b = 0; b < std::min(nb, 12); b++) button_slot(ImVec2(o.x + W - (60 + (b % 2) * 32) * z, o.y + (40 + (b / 2) * 32) * z), 12, b);
        break;
    case wheels::Role::Shifter: {
        // H grid: the buttons in their usual order (1, 2 on the first gate...),
        // reverse last; a sequential lever uses the first two (up, down).
        const ImVec2 g(o.x + 60 * z, o.y + 50 * z);
        if (nb >= 6) {
            for (int gate = 0; gate < 4; gate++) dl->AddLine(ImVec2(g.x + gate * 90 * z, g.y), ImVec2(g.x + gate * 90 * z, g.y + 200 * z), line, 4.f * z);
            dl->AddLine(ImVec2(g.x, g.y + 100 * z), ImVec2(g.x + 270 * z, g.y + 100 * z), line, 4.f * z);
            for (int b = 0; b < std::min(nb, 8); b++) button_slot(ImVec2(g.x + (b / 2) * 90 * z, g.y + (b % 2) * 200 * z), 16, b);
        } else {
            dl->AddLine(ImVec2(g.x + 60 * z, g.y), ImVec2(g.x + 60 * z, g.y + 200 * z), line, 4.f * z);
            for (int b = 0; b < nb; b++) button_slot(ImVec2(g.x + (60 + (b / 2) * 60) * z, g.y + (b % 2) * 200 * z), 16, b);
        }
        for (int a = 0; a < std::min(na, 3); a++) axis_bar(ImVec2(o.x + W * 0.70f, o.y + (30 + a * 60) * z), 140, 16, a, false);
        break;
    }
    default: // buttons in a grid, hats, axes
        for (int b = 0; b < std::min(nb, 32); b++) button_slot(ImVec2(o.x + (30 + (b % 8) * 38) * z, o.y + (30 + (b / 8) * 38) * z), 14, b);
        for (int h = 0; h < std::min(nh, 2); h++) hat_slots(ImVec2(o.x + (60 + h * 80) * z, o.y + 220 * z), h);
        for (int a = 0; a < std::min(na, 6); a++) axis_bar(ImVec2(o.x + W * 0.62f, o.y + (20 + a * 50) * z), 180, 16, a, false);
        break;
    }
    ImGui::PopFont();

    // The clicked input: what it gives, and a new function for it.
    if (ImGui::BeginPopup("assign")) {
        const std::vector<int> acts = actions_for(c, j, popup_kind_, popup_index_, popup_mask_, from_home);
        ImGui::Text("%s", TXF("Actuellement : %s", action_list(acts).c_str()).c_str());
        ImGui::Separator();
        for (int a = 0; a < kNumActions; a++) {
            if (from_home && cabinet_only(a)) continue;
            if ((popup_kind_ == InAxis) != is_axis_action(a)) continue;
            if (!ImGui::Selectable(action_name(Action(a)), std::find(acts.begin(), acts.end(), a) != acts.end())) continue;
            if (popup_kind_ == InButton && std::find(acts.begin(), acts.end(), a) != acts.end()) continue;
            if (popup_kind_ == InButton) c.bind[a].replace_joy(JoyInput::button(selected_, popup_index_));
            else if (popup_kind_ == InHat) c.bind[a].replace_joy(JoyInput::hat(selected_, popup_index_, popup_mask_));
            else capture_.start(a, BindingCapture::Joy, devices, selected_); // an axis is calibrated by moving it
            cfg.save();
        }
        // Plain entries replace the mapping. Only "+" appends a button.
        if (popup_kind_ == InButton) {
            bool heading = false;
            for (int a = Gear1; a <= GearDown; ++a) {
                Binding &b = c.bind[a];
                if (b.joy.kind != JoyInput::Button || b.extra.size() >= 3 ||
                    std::find(acts.begin(), acts.end(), a) != acts.end()) continue;
                if (!heading) ImGui::Separator();
                heading = true;
                const std::string label = std::string("+ ") + action_name(Action(a)) +
                                          "  (" + std::to_string(b.extra.size() + 2) + "/4)";
                if (ImGui::Selectable(label.c_str()) && b.add_button(JoyInput::button(selected_, popup_index_)))
                    cfg.save();
            }
        }
        ImGui::Separator();
        if (ImGui::Selectable(TX("Aucune fonction"))) {
            for (int a : acts) {
                Binding &b = c.bind[a];
                const int assigned = input_slot(b, j, popup_kind_, popup_index_, popup_mask_);
                if (assigned >= 0) b.remove_input(size_t(assigned));
            }
            cfg.save();
        }
        ImGui::EndPopup();
    }
    if (capture_.active())
        ImGui::TextColored(ImVec4(1, 0.8f, 0.4f, 1), "%s", capture_.tracking() ? TX("Aussi loin que voulu, puis relâchez... (Échap : annuler)")
                                                                               : TX("Bougez l'axe à fond puis relâchez (Échap : annuler)"));

    // Inputs not on the diagram, as they are pressed.
    std::string extra;
    for (int b = drawn_buttons; b < nb; b++) {
        const std::vector<int> acts = actions_for(c, j, InButton, b, 0, from_home);
        if (SDL_GetJoystickButton(j, b) || !acts.empty())
            extra += TXF("Bouton %d%s : %s%s\n", b + 1, SDL_GetJoystickButton(j, b) ? TXL(" (appuyé)") : "",
                         action_list(acts).c_str(), conflicting(c, acts) ? TXL(" (conflit)") : "");
    }
    if (nb > drawn_buttons)
        ImGui::TextWrapped("%s", TXF("Hors dessin : boutons %d à %d. Appuyez pour les voir ici.", drawn_buttons + 1, nb).c_str());
    if (!extra.empty()) ImGui::TextUnformatted(extra.c_str());

    // Conflicts anywhere: one input giving two functions.
    for (int a = 0; a < kNumActions; a++)
        for (int b = a + 1; b < kNumActions; b++) {
            if (from_home && (cabinet_only(a) || cabinet_only(b))) continue;
            for (size_t xi = 0; xi <= c.bind[a].extra.size(); ++xi)
                for (size_t yi = 0; yi <= c.bind[b].extra.size(); ++yi) {
                    const JoyInput &x = c.bind[a].input(xi), &y = c.bind[b].input(yi);
                    if (x.kind == JoyInput::None || x.kind != y.kind || x.index != y.index || !same_model(x.guid, y.guid)) continue;
                    if (x.kind == JoyInput::Hat && x.mask != y.mask) continue;
                    if (x.kind == JoyInput::Axis && (x.full > x.rest) != (y.full > y.rest)) continue;
                    ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "%s",
                                       TXF("Conflit : %s et %s sur la même commande (%s).", action_name(Action(a)),
                                           action_name(Action(b)), x.describe(devices).c_str()).c_str());
                }
        }

    // The race's own values: same bindings, same computation.
    ImGui::Spacing();
    const bool *keys = SDL_GetKeyboardState(nullptr);
    const float steer = c.value(SteerRight, keys, devices) - c.value(SteerLeft, keys, devices);
    gauge(TX("Braquage"), c.steer_invert ? -steer : steer, true, k);
    // Compare this wheel's raw signal with the combined steering command.
    // Skip unmapped axes and never assume that axis zero is the wheel.
    int shown_axis = -1;
    for (Action a : {SteerLeft, SteerRight}) {
        const JoyInput &axis = c.bind[a].joy;
        if (axis.kind != JoyInput::Axis || axis.index < 0 || axis.index >= na ||
            axis.index == shown_axis || devices.find(axis.guid) != j) continue;
        shown_axis = axis.index;
        ImGui::Text("SDL #%d  %+d    %s   ADC %d   [32 ... 128 ... 224]",
                    axis.index + 1, int(SDL_GetJoystickAxis(j, axis.index)),
                    TX("Direction"), int(Controls::steering_adc(c.steer_invert ? -steer : steer)));
    }
    for (Action a : {Accelerate, Brake}) {
        const float pedal = c.value(a, keys, devices);
        gauge(a == Accelerate ? TX("Accélérateur") : TX("Frein"), pedal, false, k);
        const JoyInput &axis = c.bind[a].joy;
        if (axis.kind == JoyInput::Axis && axis.index >= 0 && axis.index < na && devices.find(axis.guid) == j)
            ImGui::Text("SDL #%d  %+d    %.1f %%", axis.index + 1,
                        int(SDL_GetJoystickAxis(j, axis.index)), 100.f * pedal);
    }
    {
        const int gear = c.direct_gear(keys, devices);
        bool h = false;
        for (int g = Gear1; g <= Gear4; ++g) h |= c.bind[g].joy.kind != JoyInput::None;
        const bool seq = c.bind[GearUp].joy.kind != JoyInput::None || c.bind[GearDown].joy.kind != JoyInput::None;
        ImGui::Text("%s", TXF("Levier : %s   Grille en H : %s   Séquentiel : %s%s",
                              h ? TXL("affecté") : TXL("non affecté"), gear < 0 ? "!" : gear ? std::to_string(gear).c_str() : "N",
                              c.value(GearUp, keys, devices) > 0.5f ? "+" : c.value(GearDown, keys, devices) > 0.5f ? "-" : "o",
                              seq ? "" : TXL(" (non affecté)")).c_str());
    }

    // Force feedback and vibrations, started by the player.
    ImGui::Spacing();
    ImGui::Separator();
    if (caps_for_ != selected_) {
        haptic_.stop();
        caps_ = haptic_.probe(j);
        caps_for_ = selected_;
        last_effect_ = -1;
        answer_.clear();
    }
    ImGui::TextUnformatted(TX("Retour de force et vibrations"));
    if (!caps_.why.empty()) ImGui::TextWrapped("%s", caps_.why.c_str());
    ImGui::TextWrapped("%s", TX("Avant un essai : mains hors du volant, rien autour. L'essai s'arrête seul à la fin."));
    ImGui::SetNextItemWidth(220 * k);
    ImGui::SliderInt(TX("Intensité de l'essai"), &strength_, 5, 100, "%d%%");
    if (strength_ > 50) ImGui::TextColored(ImVec4(1, 0.6f, 0.3f, 1), "%s", TX("Forte intensité : une base directe peut tourner vivement."));
    auto test = [&](HapticTest::Effect e, int direction, int ms, const char *label) {
        ImGui::BeginDisabled(!caps_.effect[e]);
        if (ImGui::Button(label)) {
            const bool sent = haptic_.play(j, e, strength_ / 100.f, direction, cfg.ffb_invert, ms);
            last_effect_ = e, last_direction_ = direction;
            answer_ = sent ? std::string(TX("Effet envoyé au périphérique.")) : TXF("Effet refusé : %s", haptic_.error().c_str());
            if (cfg.input_log || cfg.ffb_log)
                std::fprintf(stderr, "daytona: wheel test: %s %+d on %s: %s\n", HapticTest::effect_name(e), direction,
                             SDL_GetJoystickName(j), sent ? "sent" : haptic_.error().c_str());
        }
        ImGui::EndDisabled();
        if (!caps_.effect[e]) ImGui::SetItemTooltip("%s", TX("Non exposé par ce périphérique ou son pilote."));
    };
    test(HapticTest::Pulse, 1, 300, TX("Tester le retour de force (impulsion vers la droite)"));
    beside(TX("Vers la gauche"));
    test(HapticTest::Pulse, -1, 300, TX("Vers la gauche"));
    test(HapticTest::Constant, 1, 1500, TX("Force constante (1,5 s)"));
    beside(TX("Ressort (2 s)"));
    test(HapticTest::Spring, 1, 2000, TX("Ressort (2 s)"));
    beside(TX("Friction (2 s)"));
    test(HapticTest::Friction, 1, 2000, TX("Friction (2 s)"));
    beside(TX("Vibrations (0,5 s)"));
    test(HapticTest::Rumble, 1, 500, TX("Vibrations (0,5 s)"));
    if (ImGui::Button(TX("ARRÊT"), ImVec2(160 * k, 34 * k))) haptic_.stop();
    ImGui::SameLine();
    ImGui::TextUnformatted(haptic_.running() ? TX("Essai en cours...") : TX("Aucun essai en cours."));
    {
        std::string missing;
        for (int e = 0; e < HapticTest::kEffects; e++)
            if (!caps_.effect[e]) missing += (missing.empty() ? "" : ", ") + std::string(HapticTest::effect_name(HapticTest::Effect(e)));
        if (!missing.empty()) ImGui::TextDisabled("%s", TXF("Indisponible ici : %s.", missing.c_str()).c_str());
        if (caps_.haptic && !caps_.name.empty()) ImGui::TextDisabled("%s", TXF("Pilote du retour de force : %s", caps_.name.c_str()).c_str());
        if (model.role == wheels::Role::Pedals)
            ImGui::TextWrapped("%s", TX("Vibreurs de pédales et pédales actives : pilotés par le logiciel de leur fabricant, pas par "
                                        "SDL ; non pris en charge pour l'instant. Les pédales restent utilisables pour conduire."));
    }
    if (last_effect_ >= 0) {
        ImGui::TextUnformatted(answer_.c_str());
        if (last_effect_ == HapticTest::Pulse || last_effect_ == HapticTest::Constant) {
            ImGui::TextUnformatted(last_direction_ > 0 ? TX("L'avez-vous senti tirer vers la droite ?") : TX("L'avez-vous senti tirer vers la gauche ?"));
            if (ImGui::Button(TX("Oui, dans ce sens"))) answer_ = TX("Sens correct : rien à changer."), last_effect_ = -1;
            beside(TX("Non, dans l'autre sens"));
            if (ImGui::Button(TX("Non, dans l'autre sens"))) {
                cfg.ffb_invert = !cfg.ffb_invert;
                cfg.save();
                answer_ = TX("« Inverser la force » a été changé ; refaites l'essai pour vérifier.");
                last_effect_ = -1;
            }
            beside(TX("Rien senti"));
            if (ImGui::Button(TX("Rien senti")))
                answer_ = TX("Rien senti : augmentez un peu l'intensité, vérifiez le logiciel du fabricant (force globale, "
                             "mode PC) et que le jeu est autorisé à piloter le volant."), last_effect_ = -1;
        } else {
            if (ImGui::Button(TX("Senti"))) answer_ = TX("Effet senti."), last_effect_ = -1;
            beside(TX("Rien senti##other"));
            if (ImGui::Button(TX("Rien senti##other"))) answer_ = TX("Rien senti : cet effet n'est peut-être pas rendu par ce pilote."), last_effect_ = -1;
        }
    } else if (!answer_.empty()) {
        ImGui::TextUnformatted(answer_.c_str());
    }
    ImGui::Text("%s", TXF("En course : retour de force %d %%%s.", int(cfg.ffb_strength * 100 + 0.5f),
                          cfg.ffb_invert ? TXL(", force inversée") : "").c_str());

    ImGui::Spacing();
    ImGui::Separator();
    if (ImGui::Checkbox(TX("Journal des commandes (diagnostic)"), &cfg.input_log)) cfg.save();
    ImGui::SetItemTooltip("%s", TX("Écrit dans daytona.log chaque appui et relâchement, les affectations relues et les "
                                   "actions reçues en course. Utile pour un signalement."));
    ImGui::PopTextWrapPos();
    ImGui::EndChild();
    if (!embedded) ImGui::End();
    return result;
}

} // namespace app
