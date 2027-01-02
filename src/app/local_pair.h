#pragma once
#include "app/controls.h"
#include "app/local_duo.h"
#include "app/local_assignment.h"
#ifdef _WIN32
#include "local_cable.h"
#endif
#include "runtime/pc_solo.h"

struct LocalPair {
  uint64_t next_present = 0;
  void pace(double refresh, bool smooth) {
    if (!seat)
      return;
    const double target = smooth && raced ? 120.0 : 60.0;
    const double hz = refresh > 0 ? std::min(target, refresh) : target;
    const auto period = uint64_t(1'000'000'000.0 / hz);
    uint64_t now = SDL_GetTicksNS();
    if (next_present > now)
      SDL_DelayPrecise(next_present - now);
    now = SDL_GetTicksNS();
    if (next_present == 0 || now > next_present + period)
      next_present = now;
    next_present += period;
  }
  uint64_t input_ns = 0, board_ns = 0, board_start = 0;
  uint64_t pass_start = 0, acquire_start = 0, acquire_end = 0, pre_input = 0,
           prev_end = 0;
  void rendered(uint64_t frame) {
    if (!trace || !test)
      return;
    auto end = SDL_GetTicksNS();
    std::fprintf(trace,
                 "render,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%u\n",
                 (unsigned long long)frame, (unsigned long long)end,
                 (unsigned long long)input_ns, (unsigned long long)board_ns,
                 (unsigned long long)(acquire_end - acquire_start),
                 (unsigned long long)(end - acquire_end),
                 (unsigned long long)(pre_input - pass_start),
                 (unsigned long long)(pass_start - prev_end),
                 (unsigned long long)(acquire_start - pre_input), raceTicks);
    input_ns = board_ns = 0;
    prev_end = end;
  }
  int seat = 0, seats = 2;
  app::LocalDuoPads duo_pads;
  app::local::Route route;
  SDL_JoystickID menu_pad = 0;
  bool test = false;
  bool raced = false, finished = false;
  void after_frame(rt::M2Board &board) {
    if (seat && raced && rt::PcSolo::back_to_menu(board)) {
      raced = false;
      finished = true;
    }
  }
  SDL_Window *window = nullptr;
  bool keyboard_focused = false;
  unsigned raceTicks = 0;
  rt::PcSolo menu{rt::RaceCourse::Beginner};
  SDL_Joystick *wheel = nullptr, *pad = nullptr, *pad3 = nullptr;
  FILE *trace = nullptr;
  LocalPair() {
#ifdef _WIN32
    const char *s = std::getenv("DAYTONA_LOCAL_SEAT");
    if (const char *n = std::getenv("DAYTONA_LOCAL_PLAYERS"))
      seats = std::string(n) == "3" ? 3 : 2;
    if (s && s[0] >= '1' && s[0] < '1' + seats && s[1] == 0)
      seat = *s - '0';
    test = seat && std::getenv("DAYTONA_LOCAL_TEST");
    if(seat) if(const char *p=std::getenv("DAYTONA_LOCAL_PLAN")) {
      route.plan=app::local::Plan::read(p,seats);
      if(!route.active()) throw std::runtime_error("Invalid local input plan");
      if (const char *owner=std::getenv("DAYTONA_LOCAL_ACCESSORY_SEAT")) {
        if (owner[0]<'0' || owner[0]>'0'+seats || owner[1])
          throw std::runtime_error("Invalid local accessory seat");
        route.accessory_owner=owner[0]-'0';
      }
    }
    if (seat)
      if (auto p = std::getenv("DAYTONA_LOCAL_LOG"))
        trace = std::fopen(p, "w");
#endif
  }
  ~LocalPair() {
    if (trace)
      std::fclose(trace);
  }
#ifdef _WIN32
  std::string session_tag;
  HWND local_hwnd=nullptr;
  void register_view(SDL_Window *win) {
    if(!route.active())return;
    const char *session=std::getenv("DAYTONA_LOCAL_SESSION");
    if(!session || !*session)return;
    const auto handle=static_cast<HWND>(SDL_GetPointerProperty(
        SDL_GetWindowProperties(win),SDL_PROP_WINDOW_WIN32_HWND_POINTER,nullptr));
    if(!handle)return;
    session_tag=std::string("Daytona.View.")+session;
    if(SetPropA(handle,session_tag.c_str(),reinterpret_cast<HANDLE>(handle))) local_hwnd=handle;
  }
  bool local_foreground(bool focused) const {
    const auto top=GetForegroundWindow();
    // During focus loss Windows may still report our old handle. Only
    // a positively identified sibling can keep output alive in that case.
    return local_hwnd && top && (top != local_hwnd || focused) &&
           !IsIconic(top) && IsWindowVisible(top) &&
           GetPropA(top,session_tag.c_str())==reinterpret_cast<HANDLE>(top);
  }
  void unregister_view() {
    if(local_hwnd)RemovePropA(local_hwnd,session_tag.c_str());
    local_hwnd=nullptr;
  }
#endif
  void place(SDL_Window *win) {
    if (!seat)
      return;
    window = win;
    int n = 0;
    auto list = SDL_GetDisplays(&n);
    if (!list || n < 1) {
      SDL_free(list);
      return;
    }
    if (list && n) {
      const bool shared = n<seats || (route.active() && route.plan.shared);
      const int pos = route.active() ? route.plan.slot[seat-1] : seat-1;
      auto id = list[shared ? 0 : pos];
      SDL_Rect area{};
      if (SDL_GetDisplayBounds(id, &area)) {
        if (shared) {
          const int slot = area.w / seats;
          const int height = std::min(area.h, slot * 9 / 16);
          area.x += slot * pos;
          area.y += (area.h - height) / 2;
          area.w = pos==seats-1 ? area.w-slot*pos : slot;
          area.h = height;
        }
        SDL_SetWindowPosition(win, area.x, area.y);
        SDL_SetWindowSize(win, area.w, area.h);
        SDL_SyncWindow(win);
      }
      if (trace)
        std::fprintf(trace, "display,%d,%s,%d,%d\n", seat,
                     SDL_GetDisplayName(id), area.w, area.h);
    }
    SDL_free(list);
    const std::string title = "Daytona - Joueur " + std::to_string(seat);
    SDL_SetWindowTitle(win, title.c_str());
  }
  static SDL_Joystick *device(SDL_JoystickType type, int axes, int buttons,
                              const char *name) {
    SDL_VirtualJoystickDesc d;
    SDL_INIT_INTERFACE(&d);
    d.type = type;
    d.naxes = axes;
    d.nbuttons = buttons;
    d.name = name;
    auto id = SDL_AttachVirtualJoystick(&d);
    return id ? SDL_OpenJoystick(id) : nullptr;
  }
  void setup(app::Controls &c) {
    if (!test)
      return;
    wheel = device(SDL_JOYSTICK_TYPE_WHEEL, 3, 4, "Daytona test wheel");
    pad = device(SDL_JOYSTICK_TYPE_GAMEPAD, SDL_GAMEPAD_AXIS_COUNT,
                 SDL_GAMEPAD_BUTTON_COUNT, "Daytona test pad");
    if (seats == 3)
      pad3 = device(SDL_JOYSTICK_TYPE_GAMEPAD, SDL_GAMEPAD_AXIS_COUNT,
                    SDL_GAMEPAD_BUTTON_COUNT, "Daytona test pad 3");
    if (!wheel || !pad || (seats == 3 && !pad3))
      throw std::runtime_error("Local controls unavailable");
    for (auto a :
         {app::SteerLeft, app::SteerRight, app::Accelerate, app::Brake}) {
      app::JoyInput j;
      j.guid = app::joystick_guid(wheel);
      j.kind = app::JoyInput::Axis;
      j.index = a == app::Accelerate ? 1 : a == app::Brake ? 2 : 0;
      j.full = a == app::SteerLeft ? -32768 : 32767;
      c.bind[a].joy = j;
    }
  }
  rt::Inputs inputs(rt::M2Board &b, app::Controls &c, app::Devices &devices,
                    uint64_t tick) {
    auto begin = SDL_GetTicksNS();
    auto cb = b.comm_board();
    const int mode = b.read_byte(0x5010a0), step = b.read_byte(0x5010f8);
    if (mode == 22 && !finished) {
      raced = true;
      ++raceTicks;
      if (!test && (route.active() && route.plan.uses("K") ? route.keyboard : seat==1) && !keyboard_focused && window) {
        SDL_RaiseWindow(window);
        keyboard_focused = true;
      }
    }
    if (test) {
      const int age = raceTicks;
      SDL_SetJoystickVirtualAxis(wheel, 1, age > 40 && age < 2450 ? 32767 : 0);
      SDL_SetJoystickVirtualAxis(wheel, 0, age % 420 < 45 ? -10000 : 0);
      SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER,
                                 age > 220 && age < 4400 ? 32767 : -32768);
      SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -32768);
      SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_LEFTX,
                                 age % 620 < 30 ? 9000 : 0);
      if (pad3) {
        SDL_SetJoystickVirtualAxis(pad3, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, age > 430 ? 22000 : -32768);
        SDL_SetJoystickVirtualAxis(pad3, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -32768);
        SDL_SetJoystickVirtualAxis(pad3, SDL_GAMEPAD_AXIS_LEFTX, age % 540 < 36 ? -11000 : 0);
      }
      SDL_UpdateJoysticks();
    }
    app::Devices own;
    if (!route.active() && seat == 1) {
      for (auto j : devices.joys) {
        const auto id = SDL_GetJoystickID(j);
        const bool wheel_type =
            SDL_GetJoystickTypeForID(id) == SDL_JOYSTICK_TYPE_WHEEL;
        if ((wheel_type || !SDL_IsGamepad(id)) && (!test || j == wheel))
          own.joys.push_back(j);
      }
    } else if (!route.active() && seats == 3) {
      std::vector<SDL_Gamepad *> candidates;
      for (auto p : devices.pads) {
        auto *joy = SDL_GetGamepadJoystick(p);
        if (SDL_GetJoystickType(joy) != SDL_JOYSTICK_TYPE_WHEEL &&
            (!test || joy == pad || joy == pad3))
          candidates.push_back(p);
      }
      own.add_pad(duo_pads.choose_trio(seat, std::move(candidates)));
    }
    if (!route.active() && seats == 2) {
      app::Devices simulated;
      if (test) {
        simulated.joys.push_back(wheel);
        for (auto *p : devices.pads)
          if (SDL_GetGamepadJoystick(p) == pad) simulated.add_pad(p);
      }
      const auto &available = test ? simulated : devices;
      bool has_wheel = false;
      for (auto *j : available.joys)
        if (SDL_GetJoystickType(j) == SDL_JOYSTICK_TYPE_WHEEL) has_wheel = true;
      own.add_pad(duo_pads.choose(seat, available, has_wheel));
    }
    route.refresh(seat,devices,c);
    const auto &assigned = route.active() ? route.own : own;
    menu_pad = assigned.pad ? SDL_GetGamepadID(assigned.pad) : 0;
    const bool keyboard = route.active() ? route.keyboard : seat==1;
    const bool *keys = keyboard && !test ? SDL_GetKeyboardState(nullptr) : nullptr;
    auto result = route.active() ? route.sample(c, keys) : c.sample(keys, assigned);
    // Local PC players share the cabinet transport, not its maintenance menu.
    app::filter_pc_controls(result);
    if (!raced) result = {};
    if (!raced && !finished && cb && cb->link() == rt::CommBoard::Link::Up) {
      result = menu.input(b);
      // Linked cabinets first join the shared entry countdown.
      if (mode != 18 && tick % 32 < 5)
        result.in0 &= 0xef;
    }
    if (trace && (tick % 16 == 0 || mode != lastMode || step != lastStep)) {
      std::fprintf(trace, "tick,%llu,%d,%d,%u,%d,%d,%d,%u,%u,%u,%u,%u,%u\n",
                   (unsigned long long)tick, mode, step, b.read_byte(0x501460),
                   cb ? int(cb->link()) : -1, cb ? cb->id() : 0,
                   cb ? cb->count() : 0, result.steer, result.accel,
                   result.brake, raceTicks, b.io().eeprom[11],
                   b.io().eeprom[12]);
      std::fflush(trace);
    }
    lastMode = mode;
    lastStep = step;
    input_ns += SDL_GetTicksNS() - begin;
    return result;
  }
  int lastMode = -1, lastStep = -1;
};
