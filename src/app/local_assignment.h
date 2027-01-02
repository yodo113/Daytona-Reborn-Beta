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

// Pedals and shifters are bound globally. Freeze their one owner while
// the launcher can still see ALL stations, even for pathless USB devices.
// The order is the cabinet order, independent of display position.
inline bool can_own_accessories(const Device *d) {
    return d && !d->keyboard() && !d->pad;
}
inline int accessory_seat(const Plan& plan, const std::vector<Device>& devices,
                          std::string_view preferred={}) {
    int first=0;
    for (int i=0; i<plan.count; ++i) {
        const auto *d=lookup(devices, plan.input[i]);
        if (!can_own_accessories(d)) continue;
        if (d->id==preferred) return i+1;
        if (!first) first=i+1;
    }
    return first;
}

// Rebuild only after hotplug. Keep borrowed pointers out of the owning Devices list.
struct Route {
    Plan plan;
    int accessory_owner = -1; // -1 for older launchers, 0 for no wheel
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
        // Some primary devices expose their serial only after opening.
        if (SDL_IsGamepad(instance) || SDL_GetJoystickTypeForID(instance)==SDL_JOYSTICK_TYPE_WHEEL)
            return !path || !*path;
        const auto &steer=c.bind[SteerLeft].joy;
        if (steer.kind==JoyInput::None || same_model(steer.guid,guid)) return !path || !*path;
        if (!bound_accessory(guid,c)) return false;
        return seat == (accessory_owner < 0 ? legacy_owner(c) : accessory_owner);
    }
    static bool bound_accessory(const std::string& guid, const Controls& c) {
        auto bound=[&](const JoyInput& b){return b.kind!=JoyInput::None && same_model(b.guid,guid);};
        if (bound(c.bind[SteerLeft].joy) || bound(c.bind[SteerRight].joy)) return false;
        for(int i=Accelerate;i<=GearDown;++i) {
            const auto &b=c.bind[i];
            if(bound(b.joy)||std::any_of(b.extra.begin(),b.extra.end(),bound)) return true;
        }
        return false;
    }
    int legacy_owner(const Controls& c) const {
        const auto &steer=c.bind[SteerLeft].joy;
        if (steer.kind==JoyInput::None) return 0;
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
        return owner==plan.count ? 0 : owner+1;
    }
    bool allow_force(bool race, bool foreground, bool menu, bool visible) const {
        return active() && connected && !keyboard && race && foreground && !menu && visible;
    }
    rt::Inputs sample(Controls& c, const bool* keys) const {
        // Losing an assigned analogue axis must not trigger the keyboard
        // steering ramp. Clear only the live state, never its calibration.
        if (!connected) c.steer = 0.f;
        return c.sample(keyboard && connected ? keys : nullptr, own);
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
            if (accessory_owner < 0) accessory_owner=legacy_owner(c);
            for(auto *j:d.joys) {
                if(SDL_GetJoystickID(j)==item->instance) {
                    own.joys.push_back(j); connected=true;continue;
                }
                // Keep separately bound pedals and shifters with the wheel.
                // Never include another player's pad, a second wheel or another steering device.
                const auto id=SDL_GetJoystickID(j);
                if(SDL_IsGamepad(id) || SDL_GetJoystickType(j)==SDL_JOYSTICK_TYPE_WHEEL ||
                   plan.uses(key(j))) continue;
                if (seat==accessory_owner && bound_accessory(joystick_guid(j), c))
                    own.joys.push_back(j);
            }
        }
    }
};
} // namespace app::local
