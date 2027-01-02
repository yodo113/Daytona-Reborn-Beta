#pragma once
#include "app/controls.h"
#include <algorithm>
#include <array>
#include <string_view>

namespace app::local {
// SDL instance IDs are process-local. Use the backend's device path (including
// the XInput slot), falling back to a serial or player index for pathless pads.
// Never store USB paths or serials in the profile or the command line.
inline std::string device_key(std::string id, const char *path, const char *serial, int player) {
    if (path && *path) id += std::string("/") + path;
    else if (serial && *serial) id += std::string("#") + serial;
    else if (player >= 0) id += ":" + std::to_string(player);
    uint64_t hash = 14695981039346656037ULL;
    for (unsigned char ch : id) hash = (hash ^ ch) * 1099511628211ULL;
    char buf[24];
    std::snprintf(buf, sizeof buf, "%016llx", (unsigned long long)hash);
    return buf;
}

inline std::string key(SDL_Joystick *j) {
    return device_key(joystick_guid(j), SDL_GetJoystickPath(j), SDL_GetJoystickSerial(j),
                      SDL_GetJoystickPlayerIndex(j));
}

struct Plan {
    int count = 0;
    bool shared = true;
    std::array<int,3> slot{0,1,2};
    std::array<std::string,3> input;
    bool uses(std::string_view k) const {
        for (int i=0;i<count;++i) if (input[i]==k) return true;
        return false;
    }
    template<class T> void assign(std::array<T,3>& a,int i,T v) {
        if (i<0 || i>=count) return;
        for(int j=0;j<count;++j) if (a[j]==v) {std::swap(a[i],a[j]);return;}
        a[i]=v;
    }
    std::string encode() const {
        std::string s = shared ? "S" : "M";
        for(int i=0;i<count;++i) s+="."+std::to_string(slot[i])+input[i];
        return s;
    }
    static Plan read(std::string_view s,int n) {
        Plan p;
        if ((n!=2 && n!=3) || s.empty() || (s.front()!='S' && s.front()!='M')) return {};
        p.shared=s.front()=='S';
        s.remove_prefix(1);
        for(int i=0;i<n;++i) {
            if (s.size()<3 || s[0]!='.' || s[1]<'0' || s[1]>='0'+n) return {};
            int k=s[1]-'0';
            for(int j=0;j<i;++j) if(p.slot[j]==k) return {};
            p.slot[i]=k;
            s.remove_prefix(2);
            const auto id=s.substr(0,s.find('.'));
            if (id!="K" && (id.size()!=16 || id.find_first_not_of("0123456789abcdef")!=id.npos)) return {};
            if (p.uses(id)) return {};
            p.input[i]=id; ++p.count;
            s.remove_prefix(id.size());
        }
        return s.empty() ? p : Plan{};
    }
};

struct Device {
    std::string id,name;
    SDL_JoystickID instance{};
    bool pad=false, wheel=false, ambiguous=false;
    bool keyboard() const {return id=="K";}
};
inline std::vector<Device> inventory(const Devices &d) {
    std::vector<Device> list;
    for (auto *j:d.joys) {
        if (!SDL_JoystickConnected(j)) continue;
        const auto instance=SDL_GetJoystickID(j);
        const auto type=SDL_GetJoystickType(j);
        const bool wheel=type==SDL_JOYSTICK_TYPE_WHEEL;
        const bool pad=!wheel && SDL_IsGamepad(instance);
        const char *name=SDL_GetJoystickName(j);
        list.push_back({key(j),name && *name?name:"USB",instance,pad,wheel});
    }
    for (auto &a:list) for (auto &b:list) if (&a!=&b && a.id==b.id) a.ambiguous=true;
    // Short IDs distinguish even two devices of the same make and model.
    for(auto &dvc:list) {
        size_t digits=4;
        auto collision=[&](const auto &other) {
            return other.id!=dvc.id && other.id.substr(16-digits)==dvc.id.substr(16-digits);
        };
        while(digits<16 && std::any_of(list.begin(),list.end(),collision)) ++digits;
        dvc.name="#"+dvc.id.substr(16-digits)+"  "+dvc.name;
    }
    return list;
}
inline const Device *lookup(const std::vector<Device>& list,const std::string& key) {
    for(auto &d:list) if(d.id==key && !d.ambiguous) return &d;
    return nullptr;
}
inline bool mapped(const Devices& source, const Controls& c, const Device& item) {
    if(item.keyboard()) return true;
    if(item.pad) return std::any_of(source.pads.begin(),source.pads.end(),[&](auto *p){
        return SDL_GetGamepadID(p)==item.instance;
    });
    SDL_Joystick *j = SDL_GetJoystickFromID(item.instance);
    if(!j) return false;
    const auto guid=joystick_guid(j);
    for(auto a:{SteerLeft,SteerRight}) {
        const auto &b=c.bind[a].joy;
        if(b.kind==JoyInput::None || !same_model(b.guid,guid))return false;
    }
    return true;
}

// Rebuild only after hotplug. Keep borrowed pointers out of the owning Devices list.
struct Route {
    Plan plan;
    bool dirty=true, keyboard=false, connected=false;
    std::string name;
    Devices own;
    bool active() const {return plan.count!=0;}
    // DirectInput may acquire exclusive access at SDL_OpenJoystick, even
    // before the application asks for haptics. Filter both SDL add events.
    bool accepts(int seat, SDL_JoystickID instance, const Controls& c) const {
        if (!active()) return true;
        if (seat<1 || seat>plan.count || plan.input[seat-1]=="K") return false;
        char guid[64]{};
        SDL_GUIDToString(SDL_GetJoystickGUIDForID(instance),guid,sizeof guid);
        const char *path=SDL_GetJoystickPathForID(instance);
        const auto id=device_key(guid,path,nullptr,SDL_GetJoystickPlayerIndexForID(instance));
        if (id==plan.input[seat-1]) return true;
        if (plan.uses(id)) return false;
        // A serial is available only after opening some pathless devices.
        // Route::refresh will still check the complete identity before use.
        if (!path || !*path) return true;
        if (SDL_IsGamepad(instance) || SDL_GetJoystickTypeForID(instance)==SDL_JOYSTICK_TYPE_WHEEL)
            return false;
        // Only the station driving the configured wheel may acquire bound
        // auxiliary pedals and shifters, never a gamepad-only station.
        const auto &steer=c.bind[SteerLeft].joy;
        if(steer.kind==JoyInput::None || same_model(steer.guid,guid))return false;
        auto bound=[&](const JoyInput& b){return b.kind!=JoyInput::None && same_model(b.guid,guid);};
        bool auxiliary=false;
        for(int i=Accelerate;i<=GearDown;++i) {
            const auto &b=c.bind[i];
            if(bound(b.joy)||std::any_of(b.extra.begin(),b.extra.end(),bound)){auxiliary=true;break;}
        }
        if(!auxiliary) return false;
        int count=0, owner=plan.count;
        auto *ids=SDL_GetJoysticks(&count);
        for(int i=0;i<count;++i) {
            char g[64]{};
            SDL_GUIDToString(SDL_GetJoystickGUIDForID(ids[i]),g,sizeof g);
            if(!same_model(steer.guid,g)) continue;
            auto k=device_key(g,SDL_GetJoystickPathForID(ids[i]),nullptr,SDL_GetJoystickPlayerIndexForID(ids[i]));
            for(int j=0;j<owner;++j) if(plan.input[j]==k){owner=j;break;}
        }
        SDL_free(ids);
        return owner==seat-1;
    }
    bool allow_force(bool race, bool foreground, bool menu, bool visible) const {
        return active() && connected && !keyboard && race && foreground && !menu && visible;
    }
    void refresh(int seat,const Devices& d,const Controls& c) {
        if (!active() || !dirty || seat<1 || seat>plan.count) return;
        dirty=false; connected=false; own={}; name.clear();
        auto &wanted=plan.input[seat-1];
        keyboard=wanted=="K";
        if(keyboard){connected=true;return;}
        auto all=inventory(d);
        auto *item=lookup(all,wanted);
        if(!item) return;
        name=item->name;
        if(item->pad) {
            for(auto *p:d.pads) if(SDL_GetGamepadID(p)==item->instance) own.add_pad(p);
            connected=own.pad!=nullptr;
        } else {
            if(!mapped(d,c,*item)) return;
            for(auto *j:d.joys) {
                if(SDL_GetJoystickID(j)==item->instance) {
                    own.joys.push_back(j); connected=true;continue;
                }
                // Keep separately bound pedals and shifters with the wheel.
                // Never include another player's pad, a second wheel or another steering device.
                const auto id=SDL_GetJoystickID(j);
                if(SDL_IsGamepad(id) || SDL_GetJoystickType(j)==SDL_JOYSTICK_TYPE_WHEEL ||
                   plan.uses(key(j))) continue;
                const auto guid=joystick_guid(j);
                auto bound=[&](const JoyInput& b){return b.kind!=JoyInput::None && same_model(b.guid,guid);};
                if(bound(c.bind[SteerLeft].joy)||bound(c.bind[SteerRight].joy)) continue;
                for(int a=Accelerate;a<=GearDown;++a) {
                    auto& b=c.bind[a];
                    if(bound(b.joy)||std::any_of(b.extra.begin(),b.extra.end(),bound)){
                        own.joys.push_back(j);break;
                    }
                }
            }
        }
    }
};
} // namespace app::local
