// Wheel and pedal bindings (src/app/controls.cpp) against SDL virtual
// joysticks: a wheel (one axis) and separate pedals that rest at +32767 and
// press toward -32768, as many do. Checks the device list follows SDL's
// events, bindings save and load, calibrated axes reach the I/O board's ADC
// ranges, and a binding to a device that is not connected reads as nothing.
// Force feedback: the drive board's commands decode (rt::DriveBoard), and a
// steering device without haptics gets the pushing forces as rumble.

#include "app/controls.h"
#include "app/local_duo.h"
#include "app/local_assignment.h"
#include "app/ffb.h"
#include "app/haptic_test.h"
#include "app/wheel_catalog.h"
#include "runtime/drive_board.h"

#include <SDL3/SDL.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {
int failures = 0;
void check(bool ok, const char *what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

Uint16 rumble_low = 0, rumble_high = 0;
bool SDLCALL rumble(void *, Uint16 low, Uint16 high) {
    rumble_low = low, rumble_high = high;
    return true;
}

SDL_JoystickID attach(SDL_JoystickType type, int axes, int buttons, const char *name, bool can_rumble = false) {
    SDL_VirtualJoystickDesc d;
    SDL_INIT_INTERFACE(&d);
    d.type = Uint16(type);
    d.naxes = Uint16(axes);
    d.nbuttons = Uint16(buttons);
    d.name = name;
    if (can_rumble) d.Rumble = rumble;
    return SDL_AttachVirtualJoystick(&d);
}

void pump(app::Devices &devices) {
    SDL_UpdateJoysticks();
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        // Controls combines all active bindings. A connected pad must not
        // steer the virtual wheel or press a pedal during these checks.
        if (e.type == SDL_EVENT_JOYSTICK_ADDED && !SDL_IsJoystickVirtual(e.jdevice.which)) continue;
        if (e.type == SDL_EVENT_GAMEPAD_ADDED && !SDL_IsJoystickVirtual(e.gdevice.which)) continue;
        devices.handle_event(e);
    }
}

std::string guid(SDL_Joystick *j) {
    char b[64];
    SDL_GUIDToString(SDL_GetJoystickGUID(j), b, sizeof b);
    return b;
}
// Virtual SDL wheels expose their motor outputs as two measurable channels.
// The hardware-only spring and constant-force paths have their own fake backend.
struct MotorReading { Uint16 low=0,high=0; };
bool SDLCALL measure_motor(void *data,Uint16 low,Uint16 high) {
    *static_cast<MotorReading *>(data)={low,high};
    return true;
}
void check_cabinet_forces() {
    using namespace app::local;
    std::array<MotorReading,3> motors{};
    std::array<SDL_JoystickID,3> ids{};
    std::array<Route,3> route;
    std::array<app::ForceFeedback,3> ffb;
    app::Devices devices;
    app::Controls c;c.set_defaults();
    for(int i=0;i<3;++i) {
        SDL_VirtualJoystickDesc d;SDL_INIT_INTERFACE(&d);
        d.type=SDL_JOYSTICK_TYPE_WHEEL;d.naxes=3;d.nbuttons=4;
        d.name="Triplet";d.Rumble=measure_motor;d.userdata=&motors[i];
        ids[i]=SDL_AttachVirtualJoystick(&d);
    }
    pump(devices);
    auto wheel=[&](int i){return SDL_GetJoystickFromID(ids[i]);};
    Plan plan;
    plan.count=3;plan.slot={1,2,0};
    for(int i=0;i<3;++i) {
        if(!wheel(i)){check(false,"three virtual wheels available");return;}
        SDL_SetJoystickPlayerIndex(wheel(i),i+4);
        plan.input[i]=key(wheel(i));
    }
    for(auto action:{app::SteerLeft,app::SteerRight}) {
        auto &j=c.bind[action].joy;
        j.kind=app::JoyInput::Axis;j.guid=app::joystick_guid(wheel(0));
        j.index=0;j.full=action==app::SteerLeft?-32768:32767;
    }
    std::swap(plan.input[0],plan.input[2]);
    for(int i=0;i<3;++i) {
        route[i].plan=Plan::read(plan.encode(),3);
        for(int j=0;j<3;++j)check(route[i].accepts(i+1,ids[j],c)==(j==2-i),"only the assigned wheel can open");
        route[i].refresh(i+1,devices,c);
        check(route[i].connected && route[i].own.joys.size()==1 && route[i].own.joys[0]==wheel(2-i),"one wheel per cabinet after swap");
        check(!route[i].allow_force(false,true,false,true) && !route[i].allow_force(true,true,true,true)
              && !route[i].allow_force(true,true,false,false),"no effects before start, in a menu or when minimized");
    }
    auto drive=[&](int seat,uint8_t cmd,bool focused=true,float strength=1.f) {
        auto &r=route[seat];
        ffb[seat].update({0x07,cmd},r.own,c,r.allow_force(true,focused,false,true)?strength:0.f,false);
        SDL_UpdateJoysticks();
    };
    drive(0,0x57);drive(1,0x47);drive(2,0x67,true,.25f);
    check(motors[2].low==65535 && !motors[2].high && !motors[1].low && motors[1].high==65535 &&
          std::abs(int(motors[0].low)-16384)<=1 && !motors[0].high, "three independent motor channels at three stations");
    drive(0,0x57,true,0);
    check(!motors[2].low && motors[1].high && motors[0].low,"zero force on first station does not mute others");
    for(int i=0;i<3;++i) drive(i,0x57,false);
    for(auto m:motors)check(!m.low&&!m.high,"another application in foreground stops all stations");
    for(int i=0;i<3;++i) drive(i,0x57);
    SDL_SetJoystickVirtualAxis(wheel(1),0,32767);
    SDL_UpdateJoysticks();
    check(route[1].sample(c,nullptr).steer==224,"second wheel at full lock before unplug");
    ffb[1].device_removed(ids[1]);SDL_UpdateJoysticks();
    check(motors[0].low && !motors[1].low && motors[2].low,"stop only the unplugged steering device");
    SDL_DetachVirtualJoystick(ids[1]);pump(devices);
    for(int i=0;i<3;++i) {
        route[i].dirty=true;route[i].refresh(i+1,devices,c);
        check(route[i].allow_force(true,true,false,true)==(i!=1),"unplugged wheel cannot borrow a neighbour");
        ffb[i].close();
    }
    SDL_UpdateJoysticks();
    for(auto m:motors)check(!m.low&&!m.high,"race shutdown silences all wheels");
    const auto released=route[1].sample(c,nullptr);
    check(released.steer==128 && released.accel==32 && released.brake==32,
          "first disconnected sample is neutral, not a digital steering ramp");
    SDL_DetachVirtualJoystick(ids[0]);SDL_DetachVirtualJoystick(ids[2]);pump(devices);devices.close_all();
}

void check_shared_accessories() {
    using namespace app::local;
    app::Devices source;
    auto a=attach(SDL_JOYSTICK_TYPE_WHEEL,3,4,"Twin wheel");
    auto b=attach(SDL_JOYSTICK_TYPE_WHEEL,3,4,"Twin wheel");
    auto pedals=attach(SDL_JOYSTICK_TYPE_UNKNOWN,2,2,"External pedals");
    auto shift=attach(SDL_JOYSTICK_TYPE_UNKNOWN,0,5,"External shifter");
    auto pad=attach(SDL_JOYSTICK_TYPE_GAMEPAD,SDL_GAMEPAD_AXIS_COUNT,SDL_GAMEPAD_BUTTON_COUNT,"Pad");
    pump(source);
    auto joy=[](SDL_JoystickID id){return SDL_GetJoystickFromID(id);};
    if(!joy(a)||!joy(b)||!joy(pedals)||!joy(shift)||!joy(pad)) {
        check(false,"mixed accessories available");source.close_all();return;
    }
    SDL_SetJoystickPlayerIndex(joy(a),4);SDL_SetJoystickPlayerIndex(joy(b),5);
    Plan p;p.count=3;p.slot={1,2,0};p.input={key(joy(pad)),key(joy(b)),key(joy(a))};
    const auto devices=inventory(source);
    const int owner=accessory_seat(p,devices);
    check(accessory_seat(p,devices,key(joy(a)))==3,"preferred separate pedals assigned to third station");
    check(accessory_seat(p,devices,key(joy(pad)))==2,"pad cannot claim pedals by saved ID");
    p.assign(p.input,1,key(joy(a)));
    check(accessory_seat(p,devices,key(joy(a)))==2,"separate pedals follow the chosen wheel across a swap");
    p.assign(p.input,1,key(joy(b)));
    check(owner==2,"first wheel, not first player or leftmost display, gets external devices");
    app::Controls c;c.set_defaults();
    for(auto action:{app::SteerLeft,app::SteerRight,app::Accelerate}) {
        auto& binding=c.bind[action].joy;
        binding.kind=app::JoyInput::Axis;
        binding.guid=app::joystick_guid(joy(action==app::Accelerate?pedals:a));
        binding.index=0;binding.full=action==app::SteerLeft?-32768:32767;
    }
    c.bind[app::Gear3].joy=app::JoyInput::button(shift,1);
    SDL_SetJoystickVirtualAxis(joy(pedals),0,32767);
    SDL_SetJoystickVirtualButton(joy(shift),1,true);
    pump(source);
    std::array<Route,3> route;
    for(int i=0;i<3;++i) {
        auto& r=route[i];r.plan=p;r.accessory_owner=owner;
        for(auto id:{pedals,shift})
            check(r.accepts(i+1,id,c)==(i==1),"only one seat may open separate accessories");
        r.refresh(i+1,source,c);
        check(r.connected,"mixed seat is connected");
        if(i==0)continue;
        auto player=c;
        auto v=r.sample(player,nullptr);
        check(v.accel==(i==1?224:32) && (player.gear==3)==(i==1),
              "one pedal and one shift affect only the assigned wheel");
    }
    for(int i=1;i<3;++i) {
        auto& r=route[i];
        r.accessory_owner=accessory_seat(p,devices,key(joy(a))); r.dirty=true;
        r.refresh(i+1,source,c);
        auto player=c;
        check(r.sample(player,nullptr).accel==(i==2?224:32) && (player.gear==3)==(i==2),
              "pedal and shifter move together when explicitly reassigned");
        r.accessory_owner=owner; r.dirty=true;r.refresh(i+1,source,c);
    }
    SDL_DetachVirtualJoystick(b);pump(source);
    for(int i=1;i<3;++i) {
        auto& r=route[i];r.dirty=true;r.refresh(i+1,source,c);
        auto player=c;
        check(r.connected==(i==2) && r.sample(player,nullptr).accel==32 && player.gear!=3,
              "accessories do not migrate after the assigned wheel leaves");
    }
    for(auto id:{a,pedals,shift,pad})SDL_DetachVirtualJoystick(id);
    pump(source);source.close_all();
}
void check_window_assignments() {
    using namespace app::local;
    app::Controls ca,cb;
    ca.set_defaults();cb.set_defaults();
    app::Devices source;
    auto pad=[] {return attach(SDL_JOYSTICK_TYPE_GAMEPAD,SDL_GAMEPAD_AXIS_COUNT,SDL_GAMEPAD_BUTTON_COUNT,"Twin");};
    auto a=pad(),b=pad(),wheel=attach(SDL_JOYSTICK_TYPE_WHEEL,3,4,"Wheel");
    auto pedals=attach(SDL_JOYSTICK_TYPE_UNKNOWN,2,1,"Pedals");
    pump(source);
    auto joy=[](SDL_JoystickID id){return SDL_GetJoystickFromID(id);};
    check(joy(a)&&joy(b)&&joy(wheel)&&joy(pedals),"opened virtual inputs");
    auto ak=key(joy(a)),bk=key(joy(b)),wk=key(joy(wheel));
    check(ak!=bk,"identical pads get different keys");
    auto devices=inventory(source);
    auto *ap=lookup(devices,ak),*bp=lookup(devices,bk);
    check(ap && bp && ap->name!=bp->name, "identical pads have distinct labels");
    Plan p; p.count=2;p.input={ak,bk,""};
    const auto saved=p.encode();
    check(Plan::read(saved,2).encode()==saved,"two-player route roundtrip");
    check(!Plan::read(saved,3).count && !Plan::read("S.0K.1K",2).count &&
          !Plan::read("M.0K.0"+bk,2).count && !Plan::read(saved+".2K",2).count &&
          !Plan::read("S.0K.1x",2).count,"invalid plans never start");
    p.assign(p.slot,1,0);
    p.assign(p.input,0,bk);
    check(p.slot[0]==1 && p.slot[1]==0 && p.input[0]==bk && p.input[1]==ak,"exchange positions and controllers");
    Route r1,r2;
    r1.plan=r2.plan=p;
    r1.refresh(1,source,ca);
    std::reverse(source.pads.begin(),source.pads.end());
    std::reverse(source.joys.begin(),source.joys.end());
    r2.refresh(2,source,cb);
    check(r1.own.pad&&r2.own.pad&&SDL_GetGamepadID(r1.own.pad)==b&&SDL_GetGamepadID(r2.own.pad)==a,"wheel does not override two selected pads");
    SDL_SetJoystickVirtualAxis(joy(a),SDL_GAMEPAD_AXIS_LEFTX,-32768);
    SDL_SetJoystickVirtualAxis(joy(b),SDL_GAMEPAD_AXIS_LEFTX,32767);
    pump(source);
    check(r1.sample(ca,nullptr).steer>128 && r2.sample(cb,nullptr).steer<128,"opposite steering reaches the right players");
    for(auto axis:{app::SteerLeft,app::SteerRight,app::Accelerate}) {
        auto& j=ca.bind[axis].joy;
        j.kind=app::JoyInput::Axis;
        j.guid=app::joystick_guid(joy(axis==app::Accelerate?pedals:wheel));
        j.index=0;j.full=axis==app::SteerLeft?-32768:32767;
    }
    p.count=3;p.shared=false;p.input[2]=wk;
    Route r3;r3.plan=Plan::read(p.encode(),3);r3.refresh(3,source,ca);
    check(r3.connected && !r3.own.pad && r3.own.joys.size()==2 && r3.own.find(app::joystick_guid(joy(pedals)))==joy(pedals),"wheel and pedals for third window");
    p.input[1]="K";r2.plan=p;r2.dirty=true;r2.refresh(2,source,cb);
    check(r2.keyboard && r2.connected && !r2.own.pad && r2.own.joys.empty(),"keyboard assigned to second window");
    SDL_DetachVirtualJoystick(b);pump(source);r1.dirty=true;r1.refresh(1,source,ca);
    check(!r1.connected && !r1.own.pad && r1.own.joys.empty(),"disconnected controller stays unassigned");
    check(r1.sample(ca,nullptr).steer==128,"unplugged pad goes neutral on its next sample");
    auto replacement=pad();pump(source);r1.dirty=true;r1.refresh(1,source,ca);
    check(!r1.connected || (r1.own.pad&&SDL_GetGamepadID(r1.own.pad)==replacement),"reconnect cannot capture surviving pad");
    for(auto id:{a,replacement,wheel,pedals}) SDL_DetachVirtualJoystick(id);
    pump(source);source.close_all();
}
void check_duo_pads() {
    const auto attach_pad = [] {
        return attach(SDL_JOYSTICK_TYPE_GAMEPAD, SDL_GAMEPAD_AXIS_COUNT, SDL_GAMEPAD_BUTTON_COUNT, "Twin pad");
    };
    app::Devices devices;
    app::LocalDuoPads p1, p2;
    auto first = attach_pad();
    pump(devices);
    if (devices.pads.size() != 1) {
        check(false, "first pad available");
        devices.close_all();
        SDL_DetachVirtualJoystick(first);
        return;
    }
    auto *single = devices.pads.front();
    check(!p1.choose(1, devices, false) && p2.choose(2, devices, false) == single, "one pad stays with P2");
    auto other = attach_pad();
    pump(devices);
    check(devices.pads.size() == 2, "both identical pads available");
    if (devices.pads.size() == 2) {
        app::LocalDuoPads wheel;
        check(!wheel.choose(1, devices, true) && wheel.choose(2, devices, true), "wheel keeps P1");
        auto *a = p1.choose(1, devices, false);
        std::swap(devices.pads[0], devices.pads[1]);
        auto *b = p2.choose(2, devices, false);
        check(a && b && a != b, "opposite enumeration still selects different pads");
        if (a && b && a != b) {
            SDL_DetachVirtualJoystick(SDL_GetGamepadID(b));
            pump(devices);
            check(p1.choose(1, devices, false) == a && !p2.choose(2, devices, false), "P2 cannot take over P1");
            other = attach_pad();
            pump(devices);
            check(p1.choose(1, devices, false) == a && SDL_GetGamepadID(p2.choose(2, devices, false)) == other,
                  "replacement pad fills only the free seat");
            first = SDL_GetGamepadID(a);
            SDL_DetachVirtualJoystick(first);
            pump(devices);
            first = 0;
            check(!p1.choose(1, devices, false) && SDL_GetGamepadID(p2.choose(2, devices, false)) == other,
                  "P1 cannot take over P2");
        }
    }
    devices.close_all();
    if (first) SDL_DetachVirtualJoystick(first);
    SDL_DetachVirtualJoystick(other);
}

// The trio has two pads for P2/P3. Each process sees its own SDL event
// sequence, so also exercise reversed enumeration and a dormant third pad.
void check_trio_reconnect() {
    for (bool spare : {false, true}) {
        app::Devices devices;
        app::LocalDuoPads p2, p3;
        auto plug = [&] {
            auto id = attach(SDL_JOYSTICK_TYPE_GAMEPAD, SDL_GAMEPAD_AXIS_COUNT,
                             SDL_GAMEPAD_BUTTON_COUNT, "Twin pad");
            pump(devices);
            return id;
        };
        auto routes = [&](SDL_JoystickID a, SDL_JoystickID b) {
            auto *left = p2.choose_trio(2, devices.pads);
            auto reversed = devices.pads;
            std::reverse(reversed.begin(), reversed.end());
            auto *right = p3.choose_trio(3, reversed);
            check((left ? SDL_GetGamepadID(left) : 0) == a, "trio: P2 keeps its own pad");
            check((right ? SDL_GetGamepadID(right) : 0) == b, "trio: P3 keeps its own pad");
        };
        auto a = plug();
        routes(0, 0);
        auto b = plug();
        check(a && b && a != b, "trio: identical virtual pads opened");
        routes(a, b);
        auto extra = spare ? plug() : 0;
        routes(a, b);
        for (int seat : {2, 3, 3, 2}) {
            auto &id = seat == 2 ? a : b;
            check(SDL_DetachVirtualJoystick(id), "trio: detach pad");
            pump(devices);
            routes(seat == 2 ? 0 : a, seat == 3 ? 0 : b);
            auto replacement = plug();
            check(replacement && replacement != id, "trio: reconnect creates a new SDL instance");
            id = replacement;
            routes(a, b);
        }
        devices.close_all();
        for (auto id : {a, b, extra}) if (id) SDL_DetachVirtualJoystick(id);
    }
}


void check_pad_steering() {
    const auto id = attach(SDL_JOYSTICK_TYPE_GAMEPAD, SDL_GAMEPAD_AXIS_COUNT,
                           SDL_GAMEPAD_BUTTON_COUNT, "Test steering pad");
    app::Devices devices;
    devices.pad = SDL_OpenGamepad(id);
    check(devices.pad != nullptr, "virtual steering gamepad opened");
    if (devices.pad) {
        SDL_Joystick *pad = SDL_GetGamepadJoystick(devices.pad);
        app::Controls controls;
        controls.set_defaults();
        // The four cabinet views use three IN0 lines and one IN1 line.
        // Compare keys and the SDL pad with the same throttle held through
        // each switch. A camera key must not change gear or inject steering.
        constexpr SDL_Scancode keys[] = {SDL_SCANCODE_A, SDL_SCANCODE_S, SDL_SCANCODE_D, SDL_SCANCODE_F};
        constexpr SDL_GamepadButton buttons[] = {SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST,
                                                 SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH};
        for (bool keyboard : {false, true}) {
            app::Controls views;
            views.set_defaults();
            bool held[SDL_SCANCODE_COUNT]{};
            held[SDL_SCANCODE_UP] = true;
            for (int tick = 0; tick < 90; ++tick) views.sample(held, devices);
            const auto initial = views.sample(held, devices);
            check(initial.accel > 0, "throttle is held through the view changes");
            for (int i = 0; i < 4; ++i) {
                for (bool press : {true, false}) {
                    if (keyboard) held[keys[i]] = press;
                    else {
                        check(SDL_SetJoystickVirtualButton(pad, buttons[i], press), "virtual camera button");
                        SDL_UpdateJoysticks();
                    }
                    for (int tick=0; tick<8; ++tick) {
                        const auto v = views.sample(held, devices);
                        check((initial.in0 ^ v.in0) == (press && i < 3 ? (0x20 << i) : 0) &&
                              (initial.in1 ^ v.in1) == (press && i == 3 ? 1 : 0), "cabinet camera ports");
                        check(v.accel == initial.accel && v.brake == initial.brake && v.steer == initial.steer,
                              "camera button preserves driving axes");
                    }
                }
            }
        }
        controls.pad_steer_sensitivity = 0.25f;
        controls.pad_steer_speed = 0.04f;
        auto sample = [&](Sint16 x, int frames = 64) {
            check(SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_LEFTX, x),
                  "virtual steering axis set");
            SDL_UpdateJoysticks();
            rt::Inputs in;
            for (int frame = 0; frame < frames; ++frame)
                in = controls.sample(nullptr, devices);
            return int(in.steer);
        };

        check(sample(2000) == 0x80, "small stick drift stays in the dead zone");
        int previous = 0x80;
        for (Sint16 x : {4096, 8192, 16384, 24575, 32767}) {
            const int right = sample(x);
            const int left = sample(Sint16(-x));
            std::printf("stick=%d right=%d left=%d\n", int(x), right, left);
            check(right > previous, "low sensitivity retains distinct steering steps");
            check(left == 0x100 - right, "left and right are symmetric");
            previous = right;
        }
        check(previous == 0xe0 && sample(-32768) == 0x20, "both directions retain full lock");
        const int first_release = sample(0, 1);
        int return_ticks = 1;
        int released = first_release;
        while (released != 0x80 && return_ticks < 64) {
            released = sample(0, 1);
            ++return_ticks;
        }
        std::printf("return_ticks=%d first_release=%d\n", return_ticks, first_release);
        check(released == 0x80 && return_ticks == 25, "released stick returns at the configured rate");
        check(sample(32767, 1) == 0x84, "steering speed still limits the first tick");

        controls.pad_steer_sensitivity = 1.0f;
        check(std::abs(sample(16384) - 0xac) <= 1, "maximum sensitivity remains linear after dead zone");
        controls.steer_invert = true;
        check(sample(32767) == 0x20, "inversion still applies to gamepad steering");

        // Virtual SDL trigger axes use the whole signed input range, which
        // SDL maps to the unsigned half-axis exposed by SDL_GetGamepadAxis.
        auto pedals = [&](float throttle, float brake) {
            const auto raw = [](float amount) {
                return Sint16(std::lround(-32768.f + amount * 65535.f));
            };
            check(SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, raw(throttle)),
                  "virtual accelerator axis set");
            check(SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, raw(brake)),
                  "virtual brake axis set");
            SDL_UpdateJoysticks();
            return controls.sample(nullptr, devices);
        };
        int previous_pedal = 0x20;
        for (const float amount : {0.0f, 0.01f, 0.04f, 0.08f, 0.25f, 0.5f, 1.0f}) {
            const auto gas = pedals(amount, 0.0f);
            const auto brake = pedals(0.0f, amount);
            std::printf("trigger=%.2f accelerator=%u brake=%u\n", amount, gas.accel, brake.brake);
            check(gas.brake == 0x20 && brake.accel == 0x20, "the triggers act independently");
            check(gas.accel == brake.brake, "both triggers have the same response");
            if (amount <= 0.01f)
                check(gas.accel == 0x20, "trigger stays neutral at rest and on small noise");
            else
                check(gas.accel > previous_pedal, "light trigger presses have distinct pedal values");
            previous_pedal = gas.accel;
        }
        check(previous_pedal == 0xe0, "full trigger travel reaches full pedal");
        const auto both = pedals(1.0f, 1.0f);
        check(both.accel == 0xe0 && both.brake == 0xe0, "both triggers can be used simultaneously");
    }
    devices.close_all();
    if (id) SDL_DetachVirtualJoystick(id);
}

// The chain a player reported broken (a Fanatec wheel: buttons detected and
// bound in the launcher, then nothing in the race; the shifter works). One
// rim button is followed from the device's event, through the launcher's
// capture and the saved line, to the I/O board's bit in the race: on at the
// press, off at the release, and still after the device comes back with a new
// SDL instance, in another order, beside an identical device, with another
// firmware version, and when the binding was made on a second gamepad.
SDL_JoystickID attach_model(const char *name, Uint16 vendor, Uint16 product, int axes, int buttons, int hats,
                            SDL_JoystickType type = SDL_JOYSTICK_TYPE_WHEEL) {
    SDL_VirtualJoystickDesc d;
    SDL_INIT_INTERFACE(&d);
    d.type = Uint16(type);
    d.vendor_id = vendor, d.product_id = product;
    d.naxes = Uint16(axes), d.nbuttons = Uint16(buttons), d.nhats = Uint16(hats);
    d.name = name;
    return SDL_AttachVirtualJoystick(&d);
}

// Events go to the devices, as in the game's loop; the first button press is
// captured as the launcher captures it.
app::JoyInput pump_capture(app::Devices &devices) {
    SDL_UpdateJoysticks();
    app::JoyInput captured;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        devices.handle_event(e);
        if (e.type == SDL_EVENT_JOYSTICK_BUTTON_DOWN && captured.kind == app::JoyInput::None)
            captured = app::JoyInput::button(e.jbutton.which, e.jbutton.button);
        if (e.type == SDL_EVENT_JOYSTICK_HAT_MOTION && captured.kind == app::JoyInput::None && e.jhat.value)
            captured = app::JoyInput::hat(e.jhat.which, e.jhat.hat, e.jhat.value);
    }
    return captured;
}

bool view1(const rt::Inputs &in) { return !(in.in0 & 0x20); } // active low

void check_pc_controls() {
    app::Controls controls;
    controls.set_defaults();
    controls.bind[app::Coin].key = SDL_SCANCODE_F9;
    controls.bind[app::Test].key = SDL_SCANCODE_F10;
    controls.bind[app::Service].key = SDL_SCANCODE_F11;
    controls.bind[app::View1].key = SDL_SCANCODE_F12;
    controls.set_defaults(true);
    check(controls.bind[app::Coin].key == SDL_SCANCODE_F9 &&
          controls.bind[app::Test].key == SDL_SCANCODE_F10 &&
          controls.bind[app::Service].key == SDL_SCANCODE_F11 &&
          controls.bind[app::View1].key == SDL_SCANCODE_A, "PC reset preserves hidden bindings");
    for (int a = 0; a < app::kNumActions; ++a) {
        check(app::cabinet_only(a) == (a == app::Coin || a == app::Test || a == app::Service),
              "only maintenance and credit inputs are hidden");
    }
    for (int pattern = 0; pattern < 256; ++pattern) {
        rt::Inputs input;
        input.in0 = input.in1 = uint8_t(pattern);
        app::filter_pc_controls(input);
        check(input.in0 == (pattern | 0x0d) && input.in1 == pattern, "PC keeps Start, views and gears");
    }
}

void check_button_chain() {
    app::Devices devices;
    pump(devices);
    const Uint16 fanatec = 0x0eb7, csl_dd = 0x0020;
    SDL_JoystickID base = attach_model("FANATEC Wheel", fanatec, csl_dd, 3, 64, 1);
    pump(devices);
    SDL_Joystick *j = SDL_GetJoystickFromID(base);
    check(j != nullptr, "chain: wheel base attached");
    if (!j) return;

    // Press rim button 40 while the launcher waits for it: captured, saved.
    SDL_SetJoystickVirtualButton(j, 39, true);
    const app::JoyInput captured = pump_capture(devices);
    check(captured.kind == app::JoyInput::Button && captured.index == 39, "chain: the press is captured");
    SDL_SetJoystickVirtualButton(j, 39, false);
    pump(devices);
    const std::string line = captured.save();
    std::printf("chain: saved view1.joy=%s\n", line.c_str());

    app::Controls c;
    c.set_defaults();
    c.bind[app::View1].joy = app::JoyInput::parse(line); // read back as launcher.ini is
    check(c.bind[app::View1].joy.save() == line, "chain: the saved binding reads back the same");
    check(!view1(c.sample(nullptr, devices)), "chain: released before the race");
    SDL_SetJoystickVirtualButton(j, 39, true);
    pump(devices);
    check(view1(c.sample(nullptr, devices)), "chain: press gives the action in the race");
    SDL_SetJoystickVirtualButton(j, 39, false);
    pump(devices);
    check(!view1(c.sample(nullptr, devices)), "chain: release is taken into account");

    // The funky switch (a hat) the same way.
    SDL_SetJoystickVirtualHat(j, 0, SDL_HAT_LEFT);
    const app::JoyInput hat = pump_capture(devices);
    check(hat.kind == app::JoyInput::Hat && hat.mask == SDL_HAT_LEFT, "chain: hat captured");
    c.bind[app::View2].joy = app::JoyInput::parse(hat.save());
    check(!(c.sample(nullptr, devices).in0 & 0x40), "chain: hat gives its action");
    SDL_SetJoystickVirtualHat(j, 0, SDL_HAT_CENTERED);
    pump(devices);
    check(c.sample(nullptr, devices).in0 & 0x40, "chain: hat released");

    // An identical device listed first (a second interface of the base, two
    // identical USB boxes): the button on the bound one still counts.
    SDL_DetachVirtualJoystick(base);
    pump(devices);
    const SDL_JoystickID twin = attach_model("FANATEC Wheel", fanatec, csl_dd, 3, 64, 1);
    base = attach_model("FANATEC Wheel", fanatec, csl_dd, 3, 64, 1); // reconnected, a new instance, second
    pump(devices);
    j = SDL_GetJoystickFromID(base);
    check(j && app::joystick_guid(j) == app::joystick_guid(SDL_GetJoystickFromID(twin)), "chain: the two share a GUID");
    if (j) {
        SDL_SetJoystickVirtualButton(j, 39, true);
        pump(devices);
        check(view1(c.sample(nullptr, devices)), "chain: second device with the same GUID gives the action");
        SDL_SetJoystickVirtualButton(j, 39, false);
        pump(devices);
        check(!view1(c.sample(nullptr, devices)), "chain: and its release");
    }
    SDL_DetachVirtualJoystick(twin);
    pump(devices);

    // Saved before a firmware update or under another SDL backend: the GUID's
    // version and driver bytes differ; vendor, product and name match.
    {
        SDL_GUID g = SDL_StringToGUID(line.substr(7, 32).c_str());
        g.data[12] ^= 0x11, g.data[13] ^= 0x01; // version
        g.data[14] = 'r';                       // driver signature
        char other[64];
        SDL_GUIDToString(g, other, sizeof other);
        app::JoyInput older = c.bind[app::View1].joy;
        older.guid = other;
        check(older.guid != app::joystick_guid(j), "chain: the older GUID differs");
        check(app::same_model(older.guid, app::joystick_guid(j)), "chain: and names the same model");
        c.bind[app::View1].joy = older;
        SDL_SetJoystickVirtualButton(j, 39, true);
        pump(devices);
        check(view1(c.sample(nullptr, devices)), "chain: binding from another firmware still works");
        SDL_SetJoystickVirtualButton(j, 39, false);
        pump(devices);
        // Another model never answers for it.
        SDL_GUID g2 = SDL_StringToGUID(other);
        g2.data[8] ^= 0x01; // product
        SDL_GUIDToString(g2, other, sizeof other);
        check(!app::same_model(other, app::joystick_guid(j)), "chain: another product is not the same model");
        check(!app::same_model("00000000000000000000000000000000", "00000000000000000000000000000000x"), "chain: malformed GUID");
    }
    SDL_DetachVirtualJoystick(base);
    pump(devices);

    // A gamepad binding made on the second gamepad (a wheel SDL also sees as
    // a gamepad, after another pad or a virtual one): read in the race too.
    const SDL_JoystickID first = attach_model("Test first pad", 0, 0, SDL_GAMEPAD_AXIS_COUNT, SDL_GAMEPAD_BUTTON_COUNT, 0,
                                              SDL_JOYSTICK_TYPE_GAMEPAD);
    const SDL_JoystickID second = attach_model("Test second pad", 0, 0, SDL_GAMEPAD_AXIS_COUNT, SDL_GAMEPAD_BUTTON_COUNT, 0,
                                               SDL_JOYSTICK_TYPE_GAMEPAD);
    pump(devices);
    check(devices.pad && SDL_GetGamepadID(devices.pad) == first, "chain: the first gamepad is the main one");
    c.bind[app::View3].pad.kind = app::PadInput::Button;
    c.bind[app::View3].pad.index = SDL_GAMEPAD_BUTTON_SOUTH; // as captured from the second
    c.bind[app::View3].pad = app::PadInput::parse(c.bind[app::View3].pad.save());
    if (SDL_Joystick *p2 = SDL_GetJoystickFromID(second)) {
        SDL_SetJoystickVirtualButton(p2, SDL_GAMEPAD_BUTTON_SOUTH, true);
        pump(devices);
        check(!(c.sample(nullptr, devices).in0 & 0x80), "chain: second gamepad's button gives the action");
        SDL_SetJoystickVirtualButton(p2, SDL_GAMEPAD_BUTTON_SOUTH, false);
        pump(devices);
        check(c.sample(nullptr, devices).in0 & 0x80, "chain: second gamepad's release");
    }
    SDL_DetachVirtualJoystick(first);
    pump(devices);
    check(devices.pad && SDL_GetGamepadID(devices.pad) == second, "chain: the next gamepad takes over");
    SDL_DetachVirtualJoystick(second);
    pump(devices);
    check(devices.pad == nullptr && devices.pads.empty(), "chain: no gamepad left");
    devices.close_all();
}
// The wheel screen's identification and its force feedback test, on what
// virtual devices can show: rumble only (SDL has no virtual haptics).
void check_wheel_screen_parts() {
    namespace w = app::wheels;
    bool exact = false;
    auto match = [&](unsigned pid, const char *name) -> const w::Model & {
        return w::identify(0x044f, pid, name, false, exact);
    };
    check(match(0xb696, "Thrustmaster Advance Racer").role == w::Role::Base && !exact,
          "shared T248/T598 identifier is not a model");
    check(match(0xb696, nullptr).role == w::Role::Base && !exact, "shared USB identity without name");
    check(&match(0xb696, "THRUSTMASTER T598") == w::model_by_id("thrustmaster-t598") && exact,
          "T598 by explicit name in PC mode");
    check(&match(0xb696, "T248 Racing Wheel") == w::model_by_id("thrustmaster-t248") && exact,
          "preserve unambiguous T248");
    check(match(0xb691, "Thrustmaster Racing Wheel FFB").role == w::Role::Base && !exact,
          "initial mode is ambiguous");
    check(&match(0xb691, "Thrustmaster TS-XW") == w::model_by_id("thrustmaster-tsxw-init") && exact,
          "preserve unambiguous TS-XW");
    check(match(0xb66d, "Thrustmaster Racing Wheel FFB").role == w::Role::Base && !exact,
          "PS mode 1 generic name can also be a T598");
    check(&match(0xb66d, "Thrustmaster T300 RS") == w::model_by_id("thrustmaster-t300-ps4") && exact,
          "explicit T300 RS name preserved");
    check(match(0xb6a1, "Racing Wheel").role == w::Role::Base && !exact, "preset ID is a hint");
    check(match(0xb6a5, "Racing Wheel").role == w::Role::Base && !exact, "initial mode without name");
    check(match(0xb660, "Thrustmaster").role == w::Role::Shifter && !exact, "USB shifter family");
    check(match(0xb660, "TH8A").role == w::Role::Shifter && exact, "TH8A named");
    check(w::identify(0x9999, 0xb696, "T598", false, exact).role == w::Role::Generic && !exact,
          "a similar name cannot override a different vendor");
    const w::Model &dd = w::identify(0x0eb7, 0x0020, "FANATEC Wheel", false, exact);
    check(exact && std::string(dd.brand) == "Fanatec" && dd.role == w::Role::Base, "catalogue: a Fanatec base by VID/PID");
    check(w::identify(0x0eb7, 0x183b, "FANATEC ClubSport Pedals", false, exact).role == w::Role::Pedals && !exact,
          "catalogue: separate pedals by name");
    check(w::identify(0x1234, 0x0001, "USB Shifter", false, exact).role == w::Role::Shifter, "catalogue: a shifter by name");
    check(w::identify(0x1234, 0x0002, "Controller", true, exact).role == w::Role::Gamepad, "catalogue: a gamepad");
    check(std::string(w::brand_of_vendor(0x346e)) == "MOZA" && !*w::brand_of_vendor(0x0483), "catalogue: brands by vendor");
    std::string saved = w::choose("", "aaaa", "generic-wheel");
    saved = w::choose(saved, "bbbb", "fanatec-dd");
    saved = w::choose(saved, "aaaa", "generic-pedals");
    check(w::chosen(saved, "aaaa") == "generic-pedals" && w::chosen(saved, "bbbb") == "fanatec-dd", "catalogue: choices per device");
    check(w::chosen(w::choose(saved, "aaaa", ""), "aaaa").empty(), "catalogue: back to automatic");
    int count = 0;
    const w::Model *all = w::models(count);
    for (int i = 0; i < count; i++) check(w::model_by_id(all[i].id) == &all[i], "catalogue: unique ids");

    const SDL_JoystickID id = attach(SDL_JOYSTICK_TYPE_GAMEPAD, 2, 4, "Test rumble pedals", true);
    app::Devices devices;
    pump(devices);
    SDL_Joystick *j = SDL_GetJoystickFromID(id);
    app::HapticTest test;
    const auto caps = test.probe(j);
    check(caps.rumble && caps.effect[app::HapticTest::Rumble] && !caps.effect[app::HapticTest::Pulse],
          "haptic test: rumble only on a rumble device");
    rumble_low = rumble_high = 0;
    check(test.play(j, app::HapticTest::Rumble, 0.25f, 1, false, 300) && test.running(), "haptic test: rumble sent");
    SDL_UpdateJoysticks();
    check(std::abs(int(rumble_low) - 0x4000) <= 1, "haptic test: at the chosen strength");
    test.device_removed(id);
    SDL_UpdateJoysticks();
    check(!test.running() && rumble_low == 0, "haptic test: stops when its device goes");
    check(!test.play(j, app::HapticTest::Pulse, 0.2f, 1, false, 300), "haptic test: no force on a device without haptics");
    check(!test.running(), "haptic test: nothing left running after a refusal");
    test.stop();
    devices.close_all();
    SDL_DetachVirtualJoystick(id);
    pump(devices);
}
} // namespace

int main() {
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    app::Devices devices;
    pump(devices);
    check(devices.joys.empty() && devices.pads.empty(), "device fixture starts empty");
    const SDL_JoystickID wheel_id = attach(SDL_JOYSTICK_TYPE_WHEEL, 1, 2, "Test wheel");
    const SDL_JoystickID pedals_id = attach(SDL_JOYSTICK_TYPE_THROTTLE, 2, 0, "Test pedals");
    pump(devices);
    check(devices.joys.size() == 2, "both virtual devices opened");
    SDL_Joystick *wheel = SDL_GetJoystickFromID(wheel_id), *pedals = SDL_GetJoystickFromID(pedals_id);
    check(wheel && pedals, "devices found by id");
    if (!wheel || !pedals) return 1;
    SDL_SetJoystickVirtualAxis(pedals, 0, 32767); // pedals at rest
    SDL_SetJoystickVirtualAxis(pedals, 1, 32767);
    pump(devices);

    // Bindings as the launcher makes them: steering both ways on the wheel's
    // axis (full lock at a quarter turn each way), pedals from rest to floor.
    app::Controls c;
    c.set_defaults();
    c.joy_deadzone = c.accelerator_deadzone = c.brake_deadzone = 0.0f;
    auto axis = [&](SDL_Joystick *j, int index, int rest, int full) {
        app::JoyInput in;
        in.kind = app::JoyInput::Axis, in.guid = guid(j), in.index = index, in.rest = rest, in.full = full;
        return app::JoyInput::parse(in.save()); // through the config format
    };
    c.bind[app::SteerLeft].joy = axis(wheel, 0, 0, -8192);
    c.bind[app::SteerRight].joy = axis(wheel, 0, 0, 8192);
    c.bind[app::Accelerate].joy = axis(pedals, 0, 32767, -32768);
    c.bind[app::Brake].joy = axis(pedals, 1, 32767, -32768);
    app::JoyInput button;
    button.kind = app::JoyInput::Button, button.guid = guid(wheel), button.index = 1;
    c.bind[app::GearUp].joy = app::JoyInput::parse(button.save());
    check(c.bind[app::Accelerate].joy.rest == 32767 && c.bind[app::Accelerate].joy.full == -32768, "axis binding round trip");

    const bool *no_keys = nullptr;
    rt::Inputs in = c.sample(no_keys, devices);
    check(in.steer == 0x80 && in.accel == 0x20 && in.brake == 0x20, "at rest: centred, pedals up");

    {
        app::Controls alt;
        alt.set_defaults();
        auto &plus = alt.bind[app::GearUp];
        plus.replace_joy(app::JoyInput::button(wheel_id, 1));
        const auto shifter_id = attach(SDL_JOYSTICK_TYPE_UNKNOWN, 0, 7, "Test USB shifter");
        pump(devices);
        auto *shifter = SDL_GetJoystickFromID(shifter_id);
        check(shifter != nullptr, "second device for a gear");
        if (!shifter) return 1;
        check(plus.add_button(app::JoyInput::button(shifter_id, 1)), "second button on a different USB device");
        check(!plus.add_button(app::JoyInput::button(shifter_id, 1)), "duplicate blocked");
        check(plus.add_button(app::JoyInput::button(shifter_id, 2)) &&
              plus.add_button(app::JoyInput::button(shifter_id, 3)) &&
              !plus.add_button(app::JoyInput::button(shifter_id, 4)), "four buttons per gear");
        alt.gear = 1;
        SDL_SetJoystickVirtualButton(shifter, 1, true);
        pump(devices);
        alt.sample(nullptr, devices);
        check(alt.gear == 2, "secondary shifter works");
        SDL_SetJoystickVirtualButton(wheel, 1, true);
        pump(devices);
        alt.sample(nullptr, devices);
        check(alt.gear == 2, "overlapping inputs produce one press");
        SDL_SetJoystickVirtualButton(wheel, 1, false);
        SDL_SetJoystickVirtualButton(shifter, 1, false);
        pump(devices);
        alt.sample(nullptr, devices);
        plus.remove_input(0);
        check(plus.joy.guid == guid(shifter) && plus.extra.size() == 2, "clear one input promotes another");
        plus.remove_input(1);
        check(plus.extra.size() == 1 && plus.extra.front().index == 3, "remove only selected input");
        plus.replace_joy(app::JoyInput::button(wheel_id, 0));
        check(plus.extra.empty(), "remapping never leaves hidden inputs behind");
        SDL_DetachVirtualJoystick(shifter_id);
        pump(devices);
    }
    // A first step off centre must not suppress travel on either pedal.
    SDL_SetJoystickVirtualAxis(wheel, 0, 100);
    SDL_SetJoystickVirtualAxis(pedals, 0, 30000);
    SDL_SetJoystickVirtualAxis(pedals, 1, 30000);
    pump(devices);
    c.accelerator_deadzone = 0.1f;
    in = c.sample(no_keys, devices);
    check(in.steer > 128 && in.accel == 32 && in.brake > 32, "gas dead zone is independent");
    c.joy_deadzone = 0.02f;
    c.accelerator_deadzone = 0.f;
    c.brake_deadzone = 0.1f;
    in = c.sample(no_keys, devices);
    check(in.steer == 128 && in.accel > 32 && in.brake == 32, "wheel and brake dead zones independent");
    c.joy_deadzone = c.brake_deadzone = 0.f;

    SDL_SetJoystickVirtualAxis(wheel, 0, 8192); // full right lock, a quarter turn
    SDL_SetJoystickVirtualAxis(pedals, 0, -32768); // accelerator floored
    SDL_SetJoystickVirtualAxis(pedals, 1, 0);     // brake half way
    pump(devices);
    in = c.sample(no_keys, devices);
    check(in.steer == 0xe0, "full right");
    check(in.accel == 0xe0, "accelerator floored");
    check(std::abs(int(in.brake) - 0x80) <= 1, "brake half way");

    SDL_SetJoystickVirtualAxis(wheel, 0, 4096);
    pump(devices);
    const auto linear = c.sample(no_keys, devices);
    c.wheel_sensitivity = 0.5f;
    const auto gentle = c.sample(no_keys, devices);
    c.wheel_sensitivity = 2.0f;
    const auto sensitive = c.sample(no_keys, devices);
    check(gentle.steer < linear.steer && sensitive.steer > linear.steer,
          "wheel sensitivity changes intermediate steering response");
    check(gentle.accel == linear.accel && sensitive.brake == linear.brake,
          "wheel sensitivity leaves pedals unchanged");
    SDL_SetJoystickVirtualAxis(wheel, 0, 0);
    pump(devices);
    check(c.sample(no_keys, devices).steer == 0x80, "sensitivity preserves centre");
    SDL_SetJoystickVirtualAxis(wheel, 0, 8192);
    pump(devices);
    check(c.sample(no_keys, devices).steer == 0xe0, "sensitivity preserves full right lock");
    c.wheel_sensitivity = 1.0f;

    SDL_SetJoystickVirtualAxis(wheel, 0, -32768); // past the bound lock: clamps
    pump(devices);
    in = c.sample(no_keys, devices);
    check(in.steer == 0x20, "full left (clamped)");

    const int gear = c.gear;
    SDL_SetJoystickVirtualButton(wheel, 1, true);
    pump(devices);
    c.sample(no_keys, devices);
    check(c.gear == std::min(gear + 1, 4), "wheel paddle shifts up");

    app::JoyInput missing = c.bind[app::Accelerate].joy;
    missing.guid = "00000000000000000000000000000000";
    check(missing.value(devices, 0.0f) == 0.0f, "unconnected device reads 0");
    check(missing.describe(devices).find("non connecté") != std::string::npos, "unconnected device described");

    // The drive board, as its program (EPR-16488A) handles the commands: one
    // effect at a time, strength in the low 3 bits, only once the motor is on.
    using Effect = rt::DriveBoard::Effect;
    rt::DriveBoard drive;
    drive.command(0x3b);
    check(drive.effect == Effect::CentreDeadZone && drive.level(Effect::CentreDeadZone) == 0, "motor off at power-on");
    drive.command(0x07);
    check(drive.motor_on && std::fabs(drive.level(Effect::CentreDeadZone) - 13.0f / 31.0f) < 1e-6f,
          "0x07 turns the motor on; 0x3b: centring spring with a dead zone");
    drive.command(0x34);
    check(drive.effect == Effect::Centre && drive.level(Effect::CentreDeadZone) == 0 &&
              std::fabs(drive.level(Effect::Centre) - 15.0f / 31.0f) < 1e-6f,
          "0x34: centring spring; one effect at a time");
    drive.command(0x27);
    check(drive.effect == Effect::Resistance && drive.level(Effect::Centre) == 0 &&
              std::fabs(drive.level(Effect::Resistance) - 21.0f / 31.0f) < 1e-6f,
          "0x27: resistance");
    drive.command(0x57);
    check(drive.force() == 1.0f, "0x57: the strongest pull right");
    drive.command(0x64);
    check(std::fabs(drive.force() + 25.0f / 31.0f) < 1e-6f, "0x64: pull left");
    drive.command(0x71), drive.command(0x80), drive.command(0xc0), drive.command(0xff);
    check(std::fabs(drive.force() + 25.0f / 31.0f) < 1e-6f, "0x7- and queries leave the effect");
    drive.command(0x43);
    check(drive.effect == Effect::Uncentre && std::fabs(drive.level(Effect::Uncentre) - 23.0f / 31.0f) < 1e-6f,
          "0x43: uncentring");
    drive.command(0x58);
    check(drive.effect == Effect::None && drive.force() == 0, "0x58: no force");
    drive.command(0x57), drive.command(0x01);
    check(!drive.motor_on && drive.force() == 0, "0x01 turns the motor off");
    drive.command(0x0a);
    check(drive.motor_on && drive.force() == 1.0f, "0x0a turns it on again; the effect was kept");
    drive.command(0x1f);
    check(drive.effect == Effect::None && drive.force() == 0, "0x1-: no force");

    // The board's own loop on the wheel's position (the centring override).
    drive.command(0x34); // centring spring, dead zone 2%, full level by 10%
    const float spring = drive.level(Effect::Centre);
    check(drive.motor(0.0f) == 0 && drive.motor(0.015f) == 0, "spring: nothing in its dead zone");
    check(drive.motor(0.5f) == -spring && drive.motor(-0.5f) == spring, "spring: back to the centre at its level");
    check(std::fabs(drive.motor(0.06f) + spring / 2) < 1e-6f, "spring: half way up its ramp");
    drive.command(0x3c); // with the wider dead zone
    check(drive.motor(0.05f) == 0 && drive.motor(0.5f) < 0, "dead-zone spring: 6%");
    drive.command(0x44);
    check(drive.motor(0.3f) > 0 && drive.motor(-0.3f) < 0, "uncentring: away from the centre");
    drive.command(0x64);
    check(drive.motor(0.7f) == drive.force(), "constant force: as it is");
    drive.command(0x27);
    check(drive.motor(0.5f) == 0, "resistance: no direction");
    drive.command(0x34), drive.command(0x01);
    check(drive.motor(0.5f) == 0, "motor off: nothing");
    drive.command(0x0a);

    // Force feedback on a steering device without haptics: rumble. The wheel
    // here is replaced by a pad-like joystick that can rumble.
    const SDL_JoystickID rumbler_id = attach(SDL_JOYSTICK_TYPE_GAMEPAD, 2, 4, "Test rumbler", true);
    pump(devices);
    SDL_Joystick *rumbler = SDL_GetJoystickFromID(rumbler_id);
    c.bind[app::SteerLeft].joy = axis(rumbler, 0, 0, -32768);
    c.bind[app::SteerRight].joy = axis(rumbler, 0, 0, 32767);
    app::ForceFeedback ffb;
    ffb.update({0x07, 0x57}, devices, c, 1.0f, false); // motor on, the strongest pull right
    SDL_UpdateJoysticks();
    check(std::string(ffb.device_kind()) == "manette (vibrations)", "rumble device chosen");
    check(rumble_low == 0xffff && rumble_high == 0, "the pull on the large motor");
    ffb.update({0x47}, devices, c, 1.0f, false); // uncentring
    SDL_UpdateJoysticks();
    check(rumble_low == 0 && rumble_high == 0xffff, "uncentring on the small motor");
    ffb.update({}, devices, c, 0.5f, false); // the state holds; the strength scales it
    SDL_UpdateJoysticks();
    check(std::abs(int(rumble_high) - 0x8000) <= 1, "strength scales rumble");
    ffb.update({0x3b}, devices, c, 1.0f, false); // the centring spring: on all race, no rumble
    SDL_UpdateJoysticks();
    check(rumble_low == 0 && rumble_high == 0, "no rumble for the spring");
    ffb.update({0x57}, devices, c, 1.0f, false);
    ffb.stop();
    SDL_UpdateJoysticks();
    check(rumble_low == 0 && rumble_high == 0, "stop: rumble off");
    ffb.update({}, devices, c, 1.0f, false); // resumed: the board's state was kept
    SDL_UpdateJoysticks();
    check(rumble_low == 0xffff, "resume: the pull again");

    ffb.update({0x47}, devices, c, 0.0f, false); // host output disabled, commands still consumed
    SDL_UpdateJoysticks();
    check(rumble_low == 0 && rumble_high == 0, "disabled host output stays neutral");
    check(ffb.state().level(rt::DriveBoard::Effect::Uncentre) == 1.0f,
          "disabled host output still applies commands to the board");
    ffb.update({0x57}, devices, c, 1.0f, false);
    SDL_UpdateJoysticks();

    // Removal is told to force feedback before SDL closes the joystick. An
    // unrelated id leaves the effect armed. The matching id requests neutral
    // while the handle is still valid, and the board's command stays.
    ffb.device_removed(pedals_id);
    check(std::string(ffb.device_kind()) == "manette (vibrations)", "unrelated removal leaves the device");
    check(rumble_low == 0xffff && rumble_high == 0, "unrelated removal leaves the pull armed");
    check(SDL_GetJoystickFromID(rumbler_id) != nullptr, "unrelated removal leaves the joystick open");
    ffb.device_removed(rumbler_id);
    check(SDL_GetJoystickFromID(rumbler_id) != nullptr, "matching removal is before SDL closes the joystick");
    check(rumble_low == 0 && rumble_high == 0, "matching removal requests neutral while the handle is valid");
    check(std::string(ffb.device_kind()) == "aucun", "matching removal releases the device");
    check(ffb.state().force() == 1.0f, "matching removal keeps the board's pull");
    SDL_DetachVirtualJoystick(rumbler_id);
    pump(devices);
    check(SDL_GetJoystickFromID(rumbler_id) == nullptr, "SDL detach closes the joystick");
    check(rumble_low == 0 && rumble_high == 0, "detach does not re-arm rumble");
    check(std::string(ffb.device_kind()) == "aucun", "detach leaves force feedback released");

    const SDL_JoystickID rumbler_again = attach(SDL_JOYSTICK_TYPE_GAMEPAD, 2, 4, "Test rumbler", true);
    pump(devices);
    SDL_Joystick *again = SDL_GetJoystickFromID(rumbler_again);
    check(again != nullptr, "rumbler reattached");
    if (again) {
        c.bind[app::SteerLeft].joy = axis(again, 0, 0, -32768);
        c.bind[app::SteerRight].joy = axis(again, 0, 0, 32767);
    }
    ffb.update({}, devices, c, 1.0f, false); // an attached device replays the kept pull
    SDL_UpdateJoysticks();
    check(std::string(ffb.device_kind()) == "manette (vibrations)", "resume after removal reopens an attached device");
    check(rumble_low == 0xffff && rumble_high == 0, "resume after removal replays the kept pull");

    ffb.reset();
    ffb.update({}, devices, c, 1.0f, false); // a new game: motor off until the game turns it on
    SDL_UpdateJoysticks();
    check(rumble_low == 0 && rumble_high == 0, "reset: the motor off");
    ffb.update({}, devices, c, 1.0f, false);
    ffb.update({}, devices, c, 0.0f, false); // strength 0: effects stopped, the device kept open
    SDL_UpdateJoysticks();
    check(std::string(ffb.device_kind()) == "manette (vibrations)", "strength 0 keeps the device open");
    check(rumble_low == 0 && rumble_high == 0, "strength 0 stops the motor");
    ffb.close();
    SDL_DetachVirtualJoystick(rumbler_again);
    pump(devices);

    SDL_DetachVirtualJoystick(pedals_id);
    pump(devices);
    check(devices.joys.size() == 1, "unplugged devices closed");
    in = c.sample(no_keys, devices);
    check(in.accel == 0x20, "pedals gone: accelerator up");

    devices.close_all();
    SDL_DetachVirtualJoystick(wheel_id);
    check_window_assignments();
    check_cabinet_forces();
    check_shared_accessories();
    check_duo_pads();
    check_trio_reconnect();
    check_pad_steering();
    check_pc_controls();
    check_button_chain();
    check_wheel_screen_parts();
    {
        app::Controls gearbox;
        gearbox.set_defaults();
        app::Devices empty;
        auto code = [&](int gate, bool up, bool down) {
            for (int g = 1; g <= 4; ++g) gearbox.touch[app::Gear1 + g - 1] = (g == gate);
            gearbox.touch[app::GearUp] = up;
            gearbox.touch[app::GearDown] = down;
            return (gearbox.sample(nullptr, empty).in1 >> 4) & 7;
        };
        check(code(2, false, false) == 1 && code(2, true, false) == 1, "held gate wins on first paddle frame");
        check(code(0, true, false) == 1, "no queued shift when lever released");
        check(code(0, false, false) == 1 && code(0, true, false) == 6 && code(0, true, false) == 6,
              "fresh paddle press in neutral shifts only once");
        check(code(3, false, true) == 6 && code(0, false, true) == 6, "downshift is consumed under H");
        check(code(0, false, false) == 6 && code(0, true, true) == 6 && code(0, false, true) == 6,
              "opposing paddles do not queue a change");
        gearbox.touch[app::Gear1] = gearbox.touch[app::Gear4] = 1;
        check(gearbox.direct_gear(nullptr, empty) == -1 &&
              ((gearbox.sample(nullptr, empty).in1 >> 4) & 7) == 6, "overlap retains last valid gear");
        check(code(4, false, false) == 5 && code(0, true, false) == 5, "fourth is the upper bound");
        check(code(1, false, false) == 2 && code(0, false, true) == 2, "first is the lower bound");
    }
    SDL_Quit();
    if (failures) return 1;
    std::printf("test_app_controls: ok\n");
    return 0;
}
