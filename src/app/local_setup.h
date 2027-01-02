#pragma once
#include "app/local_assignment.h"
#include "app/config.h"
#include "app/i18n.h"
#include "imgui.h"
#include <cmath>
#include <utility>
namespace app::local {
inline ImU32 color(int p) {
    return p==0 ? IM_COL32(16,98,205,255) : p==1 ? IM_COL32(196,43,39,255) : IM_COL32(112,63,180,255);
}
inline void number(ImDrawList *d, ImFont *font, float size, ImVec2 at,int player) {
    const auto text=std::to_string(player+1);
    const auto bb=font->CalcTextSizeA(size,FLT_MAX,0,text.c_str());
    d->AddRectFilled({at.x-size*.59f,at.y-size*.57f},{at.x+size*.59f,at.y+size*.57f},color(player),size*.15f);
    d->AddText(font,size,{at.x-bb.x*.5f,at.y-bb.y*.5f},IM_COL32_WHITE,text.c_str());
}
inline void identify(int seat,const Route& route,ImFont *title,ImFont *body) {
    const auto *v=ImGui::GetMainViewport();
    float s=std::min(v->Size.x/1240.f,v->Size.y/980.f);
    float x=v->Pos.x+v->Size.x*.5f,y=v->Pos.y+v->Size.y*.90f;
    auto *d=ImGui::GetForegroundDrawList();
    const char *caption = !route.connected ? TX("Commande déconnectée") :
        route.keyboard ? TX("Clavier") : route.name.c_str();
    d->AddRectFilled({x-339*s,y-58*s},{x+339*s,y+58*s},IM_COL32(7,19,43,235),14*s);
    number(d,title,84*s,{x-279*s,y},seat-1);
    const auto label=TXF("Fenêtre %d",seat);
    d->AddText(body,28*s,{x-211*s,y-40*s},IM_COL32(255,216,67,255),label.c_str());
    const auto size=body->CalcTextSizeA(33*s,FLT_MAX,0,caption);
    const float fs=33*s*std::min(1.f,521*s/std::max(1.f,size.x));
    d->AddText(body,fs,{x-211*s,y+3*s},IM_COL32_WHITE,caption);
}

struct Setup {
    Plan plan;
    std::string accessory_key;
    int owner() const {return accessory_seat(plan, devices, accessory_key);}
    bool has_accessory(const Controls& controls) const {
        for (const auto& dev:devices) {
            if (!can_own_accessories(&dev) || dev.wheel || plan.uses(dev.id)) continue;
            if (auto *j=SDL_GetJoystickFromID(dev.instance))
                if (Route::bound_accessory(joystick_guid(j),controls)) return true;
        }
        return false;
    }
    bool active=false, cancel=false, fresh=false, dirty=false;
    int displays=0;
    std::vector<Device> devices;
    SDL_JoystickID last=0;
    Uint64 until=0;
    bool key_hit=false;
    // Keep the driving bindings and the menu separate while identifying.
    // A launch is always explicit, even when the first button pressed is A.
    void update(const Devices& source) {
        dirty=false;
        devices=inventory(source);
        devices.insert(devices.begin(),{"K",TX("Clavier")});
        SDL_free(SDL_GetDisplays(&displays));
    }
    void open(int n,const Devices& source,const Config& c) {
        update(source);
        plan=Plan::read(n==2 ? c.local_duo : c.local_trio,n);
        accessory_key=n==2 ? c.local_duo_accessory : c.local_trio_accessory;
        if(!plan.count) {
            plan.count=n;
            plan.shared=displays<n;
            std::vector<std::string> pads;
            for(auto &d:devices) if(d.pad && !d.ambiguous) pads.push_back(d.id);
            if(int(pads.size())<n){
                plan.input[0]="K";
                for(auto &d:devices) if(d.wheel && !d.ambiguous && mapped(source,c.controls,d)) {
                    plan.input[0]=d.id;break;
                }
            }
            size_t h=0;
            for(int i=0;i<n && h<pads.size();++i) if(plan.input[i].empty()) plan.input[i]=pads[h++];
        }
        if(displays<n) plan.shared=true;
        fresh=active=true;
        cancel=false;
        until=0;
    }
    void event(const SDL_Event& e) {
        if(!active) return;
        if(e.type==SDL_EVENT_DISPLAY_ADDED || e.type==SDL_EVENT_DISPLAY_REMOVED ||
           e.type==SDL_EVENT_JOYSTICK_ADDED || e.type==SDL_EVENT_JOYSTICK_REMOVED ||
           e.type==SDL_EVENT_GAMEPAD_ADDED || e.type==SDL_EVENT_GAMEPAD_REMOVED) dirty=true;
        if(e.type==SDL_EVENT_KEY_DOWN && e.key.scancode==SDL_SCANCODE_ESCAPE) cancel=true;
        if(e.type==SDL_EVENT_JOYSTICK_BUTTON_DOWN || e.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN ||
           (e.type==SDL_EVENT_KEY_DOWN && !e.key.repeat)) {
            key_hit=e.type==SDL_EVENT_KEY_DOWN;
            last=key_hit ? 0 : e.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN? e.gbutton.which : e.jbutton.which;
            until=SDL_GetTicks()+1700;
        }
    }
    bool lit(const Device& d) const {
        return SDL_GetTicks()<until && (key_hit ? d.keyboard() : d.instance==last);
    }
    bool draw(const Devices& source, Config& cfg, ImFont *title, ImFont *body) {
        if(dirty) update(source);
        if(displays<plan.count) plan.shared=true;
        auto *v=ImGui::GetMainViewport();
        float s=std::min(v->Size.x/1320.f,v->Size.y/900.f);
        ImVec2 start={v->Pos.x+(v->Size.x-1200*s)*.5f,v->Pos.y+(v->Size.y-798*s)*.5f};
        auto pos=[&](float x,float y){return ImVec2{start.x+x*s,start.y+y*s};};
        auto go=[&](float x,float y){ImGui::SetCursorScreenPos(pos(x,y));};
        ImGui::SetNextWindowPos(v->Pos);ImGui::SetNextWindowSize(v->Size);
        if(fresh) ImGui::SetNextWindowFocus();
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding,8*s);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{13*s,12*s});
        ImGui::PushStyleColor(ImGuiCol_WindowBg,IM_COL32(6,16,36,255));
        ImGui::PushStyleColor(ImGuiCol_Text,IM_COL32_WHITE);
        ImGui::PushStyleColor(ImGuiCol_FrameBg,IM_COL32(34,58,93,255));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered,IM_COL32(41,87,148,255));
        ImGui::PushStyleColor(ImGuiCol_Button,IM_COL32(39,73,123,255));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,IM_COL32(49,102,171,255));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,IM_COL32(27,83,169,255));
        ImGui::Begin("##local_setup",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoSavedSettings);
        auto *d=ImGui::GetWindowDrawList();
        const ImU32 gold=IM_COL32(255,219,55,255), grey=IM_COL32(188,211,240,255);
        auto text=[&](float x,float y,float size,ImU32 c,const char *str,float maxw=1120,ImFont *font=nullptr){
            if(!font) font=body;
            float fs=size*s;
            const float w=font->CalcTextSizeA(fs,FLT_MAX,0,str).x;
            if(w>maxw*s) fs*=maxw*s/w;
            d->AddText(font,fs,pos(x,y),c,str);
        };
        text(0,0,28,gold,"DAYTONA  /  LOCAL");
        text(0,43,61,IM_COL32_WHITE,TX("Joueurs et commandes"),768,title);
        ImGui::PushFont(body,29*s);
        go(780,47); ImGui::SetNextItemWidth(420*s);
        const char *shared=TX("Écran partagé"), *multi=TX("Un écran par joueur");
        if(ImGui::BeginCombo("##layout",plan.shared?shared:multi)){
            if(ImGui::Selectable(shared,plan.shared)) plan.shared=true;
            ImGui::BeginDisabled(displays<plan.count);
            if(ImGui::Selectable(multi,!plan.shared)) plan.shared=false;
            ImGui::EndDisabled();ImGui::EndCombo();
        }
        const int selected=owner();
        const bool show_accessory=selected && has_accessory(cfg.controls);
        text(0,133,28,grey,TX("Appuyez sur un bouton pour repérer votre commande."),show_accessory?600:1140);
        if (show_accessory) {
            text(630,133,26,gold,TX("Pédales et levier USB"),320);
            go(965,118);ImGui::SetNextItemWidth(235*s);
            if (ImGui::BeginCombo("##accessory",TXF("Joueur %d",selected).c_str())) {
                for (int i=0;i<plan.count;++i) {
                    if (!can_own_accessories(lookup(devices,plan.input[i]))) continue;
                    if (ImGui::Selectable(TXF("Joueur %d",i+1).c_str(),selected==i+1))
                        accessory_key=plan.input[i];
                }
                ImGui::EndCombo();
            }
        }

        bool ok=displays>0;
        std::string warning;
        const char *places[]={TX("Gauche"),plan.count==2?TX("Droite"):TX("Centre"),TX("Droite")};
        auto where=[&](int i)->std::string{return plan.shared?std::string(places[i]):TXF("Écran %d",i+1);};
        for(int i=0;i<plan.count;++i) {
            ImGui::PushID(i);
            const auto *chosen=lookup(devices,plan.input[i]);
            const bool highlighted=chosen && lit(*chosen);
            const bool configured=chosen && mapped(source,cfg.controls,*chosen);
            const float y=(plan.count==2?230:193)+i*(plan.count==2?165.f:132.f);
            d->AddRectFilled(pos(0,y),pos(1200,y+118),highlighted?IM_COL32(14,92,81,255):IM_COL32(17,35,63,255),14*s);
            if(highlighted) d->AddRect(pos(0,y),pos(1200,y+118),gold,14*s,0,3*s);
            number(d,title,70*s,pos(61,y+59),i);
            text(127,y+20,26,grey,TXF("Joueur %d",i+1).c_str(),192);
            text(127,y+56,31,IM_COL32_WHITE,TXF("Fenêtre %d",i+1).c_str(),196);
            go(330,y+32);ImGui::SetNextItemWidth(236*s);
            if(ImGui::BeginCombo("##place",where(plan.slot[i]).c_str())){
                for(int j=0;j<plan.count;++j) if(ImGui::Selectable(where(j).c_str(),j==plan.slot[i])) plan.assign(plan.slot,i,j);
                ImGui::EndCombo();
            }
            const char *label=chosen?chosen->name.c_str():plan.input[i].empty()?TX("Choisir une commande"):TX("Commande déconnectée");
            go(584,y+32);ImGui::SetNextItemWidth(587*s);
            if(ImGui::BeginCombo("##input",label)) {
                for(const auto &dev:devices) {
                    ImGui::PushID(int(dev.instance));
                    ImGui::BeginDisabled(dev.ambiguous);
                    std::string name=dev.name+(dev.ambiguous?" (?)":lit(dev)?"  *":"");
                    if(ImGui::Selectable(name.c_str(),dev.id==plan.input[i])) plan.assign(plan.input,i,dev.id);
                    ImGui::EndDisabled();
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
            if(!configured){
                ok=false;
                if(warning.empty()) warning=chosen?TX("Configurez la direction dans Volants avant de jouer."):TX("Choisissez une commande distincte pour chaque joueur.");
            }
            ImGui::PopID();
        }
        if(warning.empty()) for(auto &dev:devices) if(lit(dev)&&!plan.uses(dev.id))
            warning=std::string(TX("Non attribué"))+"   ·   "+dev.name;
        if(warning.empty() && std::any_of(devices.begin(),devices.end(),[](auto &d){return d.ambiguous;}))
            warning=TX("Deux commandes impossibles à distinguer. Vérifiez les ports USB.");
        text(0,612,30,warning.empty()?grey:gold,warning.empty()?TX("Ctrl + F4 affiche les numéros dans toutes les fenêtres."):warning.c_str(),1180);
        go(0,685);
        if(ImGui::Button(TX("Retour"),{350*s,82*s})) cancel=true;
        go(650,685);ImGui::BeginDisabled(!ok);
        ImGui::PushStyleColor(ImGuiCol_Button,IM_COL32(198,37,37,255));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,IM_COL32(238,50,40,255));
        // A button used to identify a pad should never start the race.
        bool launch=ImGui::Button(TX("Lancer la course"),{550*s,82*s});
        ImGui::PopStyleColor(2);ImGui::EndDisabled();
        ImGui::PopFont();ImGui::End();ImGui::PopStyleColor(7);ImGui::PopStyleVar(2);
        fresh=false;
        if(cancel) {active=false;return false;}
        if(launch && ok && Plan::read(plan.encode(),plan.count).count==plan.count) {
            (plan.count==2?cfg.local_duo:cfg.local_trio)=plan.encode();
            if (show_accessory && owner())
                (plan.count==2?cfg.local_duo_accessory:cfg.local_trio_accessory)=plan.input[owner()-1];
            active=false;return true;
        }
        return false;
    }
};
} // namespace app::local
