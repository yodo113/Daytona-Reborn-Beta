#pragma once
#include "app/controls.h"
#ifdef _WIN32
#include "local_cable.h"
#endif
#include "runtime/pc_solo.h"

struct LocalPair {
  uint64_t next_present = 0;
  void pace() {
    if (!seat)
      return;
    // The two displays may have different refresh rates. Budget each view at 60
    // Hz.
    constexpr uint64_t period = 1'000'000'000 / 60;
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
  int seat = 0;
  bool test = false;
  bool raced = false;
  SDL_Window *window = nullptr;
  bool keyboard_focused = false;
  unsigned raceTicks = 0;
  rt::PcSolo menu{rt::RaceCourse::Beginner};
  SDL_Joystick *wheel = nullptr, *pad = nullptr;
  FILE *trace = nullptr;
  LocalPair() {
#ifdef _WIN32
    const char *s = std::getenv("DAYTONA_LOCAL_SEAT");
    if (s && (std::string(s) == "1" || std::string(s) == "2"))
      seat = *s - '0';
    test = seat && std::getenv("DAYTONA_LOCAL_TEST");
    if (seat)
      if (auto p = std::getenv("DAYTONA_LOCAL_LOG"))
        trace = std::fopen(p, "w");
#endif
  }
  ~LocalPair() {
    if (trace)
      std::fclose(trace);
  }
  void place(SDL_Window *win) {
    if (!seat)
      return;
    window = win;
    int n = 0;
    auto list = SDL_GetDisplays(&n);
    if (!list || n < 2) {
      SDL_free(list);
      return;
    }
    if (list && n) {
      auto id = list[seat == 2 && n > 1 ? 1 : 0];
      SDL_Rect area{};
      if (SDL_GetDisplayUsableBounds(id, &area)) {
        int w, h;
        SDL_GetWindowSize(win, &w, &h);
        SDL_SetWindowPosition(win, area.x + std::max(0, (area.w - w) / 2),
                              area.y + std::max(0, (area.h - h) / 2));
      }
      if (trace)
        std::fprintf(trace, "display,%d,%s,%d,%d\n", seat,
                     SDL_GetDisplayName(id), area.w, area.h);
    }
    SDL_free(list);
    SDL_SetWindowTitle(win,
                       seat == 1 ? "Daytona - Joueur 1" : "Daytona - Joueur 2");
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
    if (!wheel || !pad)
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
    if (mode == 22) {
      raced = true;
      ++raceTicks;
      if (!test && seat == 1 && !keyboard_focused && window) {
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
      SDL_UpdateJoysticks();
    }
    app::Devices own;
    if (seat == 1) {
      for (auto j : devices.joys) {
        const auto id = SDL_GetJoystickID(j);
        const bool wheel_type =
            SDL_GetJoystickTypeForID(id) == SDL_JOYSTICK_TYPE_WHEEL;
        if ((wheel_type || !SDL_IsGamepad(id)) && (!test || j == wheel))
          own.joys.push_back(j);
      }
    } else {
      for (auto p : devices.pads) {
        const auto id = SDL_GetGamepadID(p);
        if (SDL_GetJoystickTypeForID(id) != SDL_JOYSTICK_TYPE_WHEEL &&
            (!test || SDL_GetGamepadJoystick(p) == pad))
          own.add_pad(p);
      }
    }
    auto result = c.sample(
        seat == 1 && !test ? SDL_GetKeyboardState(nullptr) : nullptr, own);
    if (!raced && cb && cb->link() == rt::CommBoard::Link::Up) {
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
