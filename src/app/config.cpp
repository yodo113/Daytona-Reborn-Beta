#include "app/dvc.h"
#include "app/config.h"
#include "app/hdr_shadow.h"
#include "runtime/scenery.h"

#include <algorithm>
#include <cmath>
#ifdef _WIN32
#include <filesystem>
#include <process.h>
#endif

#include <SDL3/SDL.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace app {

std::string Config::pref_dir() {
    // per ROM set (and profile): settings, EEPROM, backup RAM
    const std::string app = profile.empty() ? std::string(M2_ROMSET) : std::string(M2_ROMSET) + "-" + profile;
    char *base = SDL_GetPrefPath("daytona-recomp", app.c_str());
    std::string p = base ? std::string(base) : std::string();
    SDL_free(base);
    return p;
}

std::string Config::path() { return pref_dir() + "launcher.ini"; }

void Config::load() {
    load_failed = save_failed = false;
#ifdef _WIN32
    const auto file = std::filesystem::u8path(path());
    std::ifstream f(file);
    if (!f) {
        std::error_code ec;
        const bool existing = std::filesystem::exists(file, ec);
        if (existing || ec) {
            // Never replace an unreadable configuration with first-run defaults.
            save_failed = true;
            load_failed = true;
            return;
        }
    }
#else
    std::ifstream f(path());
#endif
    if (!f) {
        first_run = true;
#if defined(_WIN32) && !defined(M2_MOBILE)
        apply_display_preset(true);
        // A new Windows profile has no explicit HDR preference. The display's
        // HDR signal alone is not a request for native HDR in this game.
        hdr10 = false;
        save(); // recorded now: an update finds a profile and keeps it
#endif
        return;
    }
    read(f);
    if (f.bad()) load_failed = save_failed = true;
}

void Config::apply_display_preset(bool performance) {
    pace_vrr = false; // G-Sync/FreeSync left to the player, never by a preset
    draw_mode = 0;    // double buffered
    if (performance) {
        renderer = "hardware";
        gpu = "direct3d12";
        interpolate = true;
        hdr10 = true;        // falls back to SDR when Windows is not in HDR
        scenery_3d = true;
        sun_shadows = true;  // falls back to none without DXR (tier 1.1)
        supersampling = kNativeDirect; // the screen's own resolution
        draw_distance = 2;   // the farthest scenery: a new player's preset left the game's own short range
    } else {
        renderer = "software";
        magpie_mode = native_vibrance = 0;
        gpu.clear();
        interpolate = false;
        hdr10 = false;
        scenery_3d = false;
        sun_shadows = false;
        sky_light = false;
        supersampling = 1;
        draw_distance = 0;   // the cabinet's own range
    }
}

bool Config::display_preset_is_performance() const {
    return renderer == "hardware" && gpu == "direct3d12" && draw_mode == 0 && interpolate && hdr10 &&
           scenery_3d && sun_shadows && supersampling == kNativeDirect;
}

void Config::read(std::istream &f) {
    hud_layout = {};
    player = {};
    vibrance::enabled=false;
    vibrance::intensity=25;
    hdr_shadow::depth = 0;
    magpie_mode = native_vibrance = 0;
    magpie_pacing = true;
    magpie_preserve_color = true;
    hdr10 = false;
    bool distance_recorded = false;
    std::array<std::string, GearDown - Gear1 + 1> gear_buttons{};
    bool legacy_zone = false, gas_zone = false, brake_zone = false;
    std::string line;
    while (std::getline(f, line)) {
        const auto eq = line.find('=');
        if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
        const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k == "rom") rom_path = v;
        else if (k == "gpu") gpu = v;
        else if (k == "renderer") renderer = v == "hardware" ? v : "software";
        else if (k == "fullscreen") fullscreen = v == "1";
        else if (k == "window_borderless") window_borderless = v == "1";
        else if (k == "local_duo" && v.size() <= 64) local_duo = v;
        else if (k == "local_duo_accessory" || k == "local_trio_accessory") {
            if (v.size()==16 && v.find_first_not_of("0123456789abcdef")==std::string::npos)
                (k=="local_duo_accessory" ? local_duo_accessory : local_trio_accessory)=v;
        }
        else if (k == "local_trio" && v.size() <= 64) local_trio = v;
        else if (k == "window_4k") window_4k = v.size() == 1 && v[0] >= '1' && v[0] <= '3' ? v[0] - '0' : 0;
        else if (k == "skip_launcher") skip_launcher = v == "1";
        else if (k == "aspect") aspect = v;
        else if (k == "language") language = v;
        else if (k == "hud_times" || k == "hud_position" || k == "hud_map") {
            int x, y;
            char extra;
            if (std::sscanf(v.c_str(), "%d,%d %c", &x, &y, &extra) == 2 &&
                x >= 0 && x <= rt::HudLayout::units && y >= 0 && y <= rt::HudLayout::units) {
                auto item = k == "hud_times" ? rt::HudLayout::Times :
                            k == "hud_map" ? rt::HudLayout::Map : rt::HudLayout::Position;
                hud_layout.anchors[item] = {x, y};
            }
        }
        else if (k == "hud_edges") hud_edges = v == "1";
        else if (k == "stretch_backdrop") stretch_backdrop = v == "1";
        else if (k == "game_length") game_length = std::clamp(std::atoi(v.c_str()), 0, 2);
        else if (k == "draw_distance") draw_distance = std::clamp(std::atoi(v.c_str()), -2, 2);
        else if (k == "draw_distance_chosen") distance_recorded = true;
        else if (k == "scenery_3d") scenery_3d = v == "1";
        else if (k == "night_mode") night_mode = v == "1";
        else if (k == "night_glow") night_glow = std::clamp(std::atoi(v.c_str()), 0, 100);
        else if (k == "garage_car") {
            const int n=std::atoi(v.c_str());
            garage_car=n>=0 && n<25 && std::to_string(n)==v ? n : 0;
        }
        else if (k == "glass_opacity") glass_opacity = std::clamp(std::atoi(v.c_str()),0,100);
        else if (k == "glass_cabin") glass_cabin = std::clamp(std::atoi(v.c_str()),0,100);
        else if (k == "glass_reflections") glass_reflections = v == "1";
        else if (k == "night_star") night_star = std::clamp(std::atoi(v.c_str()), 0, 100);
        else if (k == "night_dim") night_dim = std::clamp(std::atoi(v.c_str()), 0, 100);
        else if (k == "interpolate") interpolate = v == "1";
        else if (k == "cars_near_model") cars_near_model = v == "1";
        else if (k == "sun_shadows") sun_shadows = v == "1";
        else if (k == "rtx_dynamic_vibrance") vibrance::enabled=(v=="1");
        else if (k == "rtx_vibrance_intensity") vibrance::intensity=std::clamp(std::atoi(v.c_str()),0,100);
        else if (k == "hdr_shadow_depth") hdr_shadow::depth = std::clamp(std::atoi(v.c_str()), 0, 50);
        else if (k == "magpie_vibrance") {
            int n=0;
            if (!v.empty() && v.size()<=3 && v.find_first_not_of("0123456789")==std::string::npos)
                n=std::atoi(v.c_str());
            native_vibrance = n<=100 ? n : 0;
        }
        else if (k == "magpie_preserve_color") magpie_preserve_color = v != "0";
        else if (k == "magpie_pacing") magpie_pacing = v == "1";
        else if (k == "magpie_mode") magpie_mode = v == "performance" ? 1 : v == "quality" ? 2 : 0;
        else if (k == "hdr10") hdr10 = v == "1";
        else if (k == "sky_light") sky_light = v == "1";
        else if (k == "sun_height") {
            const int value = std::atoi(v.c_str());
            sun_height = value <= 0 ? 0 : std::clamp(value, 10, 80);
        }
        else if (k == "display_gamma") {
            const float value = std::strtof(v.c_str(), nullptr);
            display_gamma = std::isfinite(value) && value >= 2.0f ? std::clamp(value, 2.0f, 2.8f) : 0.0f;
        }
        else if (k == "display_saturation") {
            const float value = std::strtof(v.c_str(), nullptr);
            display_saturation = std::isfinite(value) ? std::clamp(value, 0.5f, 1.5f) : 1.0f;
        }
        else if (k == "draw_budget") {
            if (!rt::parse_scenery_budget(v, draw_budget)) {
                draw_budget = 0;
                std::fprintf(stderr, "Ignoring invalid draw_budget; using Automatic\n");
            }
        }
        else if (k == "draw_mode") draw_mode = std::clamp(std::atoi(v.c_str()), 0, 2);
        else if (k == "supersampling") {
            if (v == "native") supersampling = kNativeResolution;
            else if (v == "native-direct") supersampling = kNativeDirect;
            else supersampling = std::clamp(std::atoi(v.c_str()), 1, 4);
        }
        else if (k == "volume") volume = std::clamp(std::strtof(v.c_str(), nullptr), 0.0f, 1.0f);
        else if (k == "mute") mute = v == "1";
        else if (k == "race_announcements") race_announcements = v != "0";
        else if (k == "fullscreen_mode") fullscreen_mode = v;
        else if (k == "hide_cursor") hide_cursor = v == "1";
        else if (k == "pace_smooth") pace_smooth = v == "1";
        else if (k == "pace_sync_display") pace_sync_display = v == "1";
        else if (k == "pace_vrr") pace_vrr = v == "1";
        else if (k == "music_volume") music_volume = std::clamp(std::strtof(v.c_str(), nullptr), 0.0f, 1.0f);
        else if (k == "effects_volume") effects_volume = std::clamp(std::strtof(v.c_str(), nullptr), 0.0f, 1.0f);
        else if (k == "original_track") original_track = original_track_index(v);
        else if (k == "music_version") music_version = music_version_from(v);
        else if (k == "music_directory") music_directory = v;
        else if (k == "player_enabled") player.enabled = v == "1";
        else if (k == "player_directory") player.directory = v;
        else if (k == "player_hide_cassette") player.hide_cassette = v == "1";
        else if (k == "show_fps") show_fps = v == "1";
        else if (k == "player_loop") read_loop(v, player.loops);
        else if (k == "player_mode") player.mode = music_mode(v);
        else if (k == "player_skin") player.select_skin(v);
        else if (k == "player_visible") player.visible = v == "1";
        else if (k == "player_rect") {
            int x, y, size;
            if (std::sscanf(v.c_str(), "%d,%d,%d", &x, &y, &size) == 3) {
                player.x = std::clamp(x, 0, 1000);
                player.y = std::clamp(y, 0, 1000);
                player.size = std::clamp(size, 75, 160);
            }
        } else if (k.size() == 11 && k.starts_with("player_key")) {
            int i = k.back() - '0';
            auto key = SDL_GetScancodeFromName(v.c_str());
            if (i >= 0 && i < MusicPanel::Count && key != SDL_SCANCODE_UNKNOWN) {
                player.keys[i] = key;
                if (i == MusicPanel::Mute) player.mute_key_loaded = true;
            }
        }
        else if (k == "native_audio") native_audio = v == "1";
        else if (k == "deadzone") controls.deadzone = std::strtof(v.c_str(), nullptr);
        else if (k == "joy_deadzone" || k == "accelerator_deadzone" || k == "brake_deadzone") {
            char *end = nullptr;
            const float zone = std::strtof(v.c_str(), &end);
            if (end == v.c_str() || !std::isfinite(zone)) continue;
            while (*end == ' ' || *end == '\t' || *end == '\r') ++end;
            if (*end) continue;
            const float z = std::clamp(zone, 0.0f, 0.4f);
            if (k == "joy_deadzone") { controls.joy_deadzone = z; legacy_zone = true; }
            else if (k == "accelerator_deadzone") { controls.accelerator_deadzone = z; gas_zone = true; }
            else { controls.brake_deadzone = z; brake_zone = true; }
        }
        else if (k == "wheel_sensitivity") {
            const float value = std::strtof(v.c_str(), nullptr);
            controls.wheel_sensitivity = std::isfinite(value) ? std::clamp(value, 0.25f, 3.0f) : 1.0f;
        }
        else if (k == "steer_invert") controls.steer_invert = v == "1";
        else if (k == "link") link = v == "1";
        else if (k == "link_port") link_port = std::clamp(std::atoi(v.c_str()), 1, 65535);
        else if (k == "link_next") link_next = v;
        else if (k == "link_framesync") link_framesync = v == "1";
        else if (k == "relay_url") relay_url = v;
        else if (k == "relay_frames") relay_frames = std::clamp(std::atoi(v.c_str()), 1, 4);
        else if (k == "ffb_strength") ffb_strength = std::clamp(std::strtof(v.c_str(), nullptr), 0.0f, 1.0f);
        else if (k == "ffb_invert") ffb_invert = v == "1";
        else if (k == "pad_steer_sensitivity") {
            const float value = std::strtof(v.c_str(), nullptr);
            controls.pad_steer_sensitivity = std::isfinite(value) ? std::clamp(value, 0.25f, 1.0f) : 0.55f;
        }
        else if (k == "pad_steer_speed") {
            const float value = std::strtof(v.c_str(), nullptr);
            controls.pad_steer_speed = std::isfinite(value) ? std::clamp(value, 0.02f, 1.0f) : 0.07f;
        }
        else if (k == "ffb_log") ffb_log = v == "1";
        else if (k == "input_log") input_log = v == "1";
        else if (k == "wheel_model") wheel_model = v;
        else if (k == "ffb_centring_override") ffb_centring_override = v == "1";
        else if (k == "legacy_logitech_wheels") legacy_logitech_wheels = v == "1";
        else
            for (int a = 0; a < kNumActions; a++) {
                const std::string base = action_key(Action(a));
                if (k == base + ".key") controls.bind[a].key = v.empty() ? SDL_SCANCODE_UNKNOWN : SDL_GetScancodeFromName(v.c_str());
                else if (k == base + ".pad") controls.bind[a].pad = PadInput::parse(v);
                else if (k == base + ".joy") controls.bind[a].replace_joy(JoyInput::parse(v));
                else if (a >= Gear1 && a <= GearDown && k == base + ".buttons")
                    gear_buttons[a - Gear1] = v;
            }
    }
    for (int a = Gear1; a <= GearDown; ++a) {
        const auto &buttons = gear_buttons[a - Gear1];
        for (size_t at = 0; at < buttons.size();) {
            const size_t end = buttons.find(',', at);
            const std::string entry = buttons.substr(at, end - at);
            const JoyInput extra = JoyInput::parse(entry);
            if (extra.save() == entry) controls.bind[a].add_button(extra);
            if (end == std::string::npos) break;
            at = end + 1;
        }
    }
    // Older profiles used one value for all joystick axes. Migrate once,
    // independent of the order of the saved keys.
    if (legacy_zone && !gas_zone) controls.accelerator_deadzone = controls.joy_deadzone;
    if (legacy_zone && !brake_zone) controls.brake_deadzone = controls.joy_deadzone;
    // New defaults R and M must yield to shortcuts saved by older players.
    for (int added : {MusicPanel::CycleMode, MusicPanel::Mute})
        for (int i=0; i<added; ++i)
            if (player.keys[i]==player.keys[added]) player.keys[added]=SDL_SCANCODE_UNKNOWN;
    // Profiles made by the Performance preset before it set the draw distance
    // (0.16.3 and older) kept the cabinet's short range without the player
    // choosing it: the tower and bridge arches of Expert came in late. Once,
    // give such a profile the farthest scenery; a choice saved since is kept.
    if (!distance_recorded && draw_distance == 0 && display_preset_is_performance()) draw_distance = 2;
}

void Config::apply_night_graphics() {
    if (before_night) return;
    before_night = NightDefaults{renderer, gpu, draw_mode, supersampling, interpolate, scenery_3d};
    renderer = "hardware";
    gpu = "direct3d12";
    draw_mode = 0;
    supersampling = kNativeDirect;
    interpolate = scenery_3d = true;
}

void Config::save() const {
    ++save_serial;
    save_failed = true;
    if (load_failed) return;
#ifdef _WIN32
    const auto file = std::filesystem::u8path(path());
    if (!file.has_parent_path()) return;
    auto pending = file;
    pending += ".tmp-" + std::to_string(_getpid());
    std::ofstream f(pending);
#else
    std::ofstream f(path());
#endif
    if (!f) return;
    if (!before_night) write(f);
    else {
        Config disk = *this;
        if (renderer == "hardware") disk.renderer = before_night->renderer;
        if (gpu == "direct3d12") disk.gpu = before_night->gpu;
        if (draw_mode == 0) disk.draw_mode = before_night->draw_mode;
        if (supersampling == kNativeDirect) disk.supersampling = before_night->supersampling;
        if (interpolate) disk.interpolate = before_night->interpolate;
        if (scenery_3d) disk.scenery_3d = before_night->scenery;
        disk.write(f);
    }
    f.close();
#ifdef _WIN32
    std::error_code ec;
    if (f) std::filesystem::rename(pending, file, ec);
    if (!f || ec) {
        std::filesystem::remove(pending, ec);
        return;
    }
#else
    if (!f) return;
#endif
    save_failed = false;
}

void Config::write(std::ostream &f) const {
    f << "# Daytona USA launcher settings\n";
    f << "rom=" << rom_path << "\n";
    f << "gpu=" << gpu << "\n";
    f << "renderer=" << renderer << "\n";
    f << "fullscreen=" << (fullscreen ? 1 : 0) << "\n";
    f << "window_borderless=" << (window_borderless ? 1 : 0) << "\n";
    f << "local_duo=" << local_duo << "\nlocal_trio=" << local_trio << "\n";
    f << "local_duo_accessory=" << local_duo_accessory << "\nlocal_trio_accessory=" << local_trio_accessory << "\n";
    f << "window_4k=" << window_4k << "\n";
    f << "skip_launcher=" << (skip_launcher ? 1 : 0) << "\n";
    f << "aspect=" << aspect << "\n";
    f << "language=" << language << "\n";
    constexpr const char *hud_keys[] = {"hud_times", "hud_position", "hud_map"};
    for (int i = 0; i < rt::HudLayout::Count; ++i) {
        auto p = hud_layout.anchors[i];
        if (p.x >= 0 && p.y >= 0) f << hud_keys[i] << "=" << p.x << "," << p.y << "\n";
    }
    f << "hud_edges=" << (hud_edges ? 1 : 0) << "\n";
    f << "stretch_backdrop=" << (stretch_backdrop ? 1 : 0) << "\n";
    f << "game_length=" << game_length << "\n";
    f << "draw_distance=" << draw_distance << "\n";
    f << "draw_distance_chosen=1\n";
    f << "scenery_3d=" << (scenery_3d ? 1 : 0) << "\n";
    f << "night_mode=" << (night_mode ? 1 : 0) << "\n";
    f << "night_glow=" << night_glow << "\n";
    f << "garage_car=" << garage_car << "\n";
    f << "glass_opacity=" << glass_opacity << "\n";
    f << "glass_cabin=" << glass_cabin << "\n";
    f << "glass_reflections=" << (glass_reflections ? 1 : 0) << "\n";
    f << "night_star=" << night_star << "\n";
    f << "night_dim=" << night_dim << "\n";
    f << "interpolate=" << (interpolate ? 1 : 0) << "\n";
    f << "cars_near_model=" << (cars_near_model ? 1 : 0) << "\n";
    f << "sun_shadows=" << (sun_shadows ? 1 : 0) << "\n";
    f << "rtx_dynamic_vibrance=" << int(vibrance::enabled) << "\n";
    f << "rtx_vibrance_intensity=" << vibrance::intensity << "\n";
    f << "hdr_shadow_depth=" << hdr_shadow::depth << "\n";
    f << "magpie_vibrance=" << native_vibrance << "\n";
    f << "magpie_preserve_color=" << (magpie_preserve_color ? 1 : 0) << "\n";
    f << "magpie_pacing=" << (magpie_pacing ? 1 : 0) << "\n";
    f << "magpie_mode=" << (magpie_mode == 1 ? "performance" : magpie_mode == 2 ? "quality" : "original") << "\n";
    f << "hdr10=" << (hdr10 ? 1 : 0) << "\n";
    f << "sun_height=" << sun_height << "\n";
    f << "sky_light=" << (sky_light ? 1 : 0) << "\n";
    f << "display_gamma=" << display_gamma << "\n";
    f << "display_saturation=" << display_saturation << "\n";
    f << "draw_budget=" << draw_budget << "\n";
    f << "draw_mode=" << draw_mode << "\n";
    f << "supersampling=";
    if (supersampling == kNativeResolution) f << "native\n";
    else if (supersampling == kNativeDirect) f << "native-direct\n";
    else f << supersampling << '\n';
    f << "volume=" << volume << "\n";
    f << "show_fps=" << (show_fps ? 1 : 0) << "\n";
    f << "mute=" << (mute ? 1 : 0) << "\n";
    f << "race_announcements=" << int(race_announcements) << "\n";
    f << "fullscreen_mode=" << fullscreen_mode << "\n";
    f << "hide_cursor=" << (hide_cursor ? 1 : 0) << "\n";
    f << "pace_smooth=" << (pace_smooth ? 1 : 0) << "\n";
    f << "pace_sync_display=" << (pace_sync_display ? 1 : 0) << "\n";
    f << "pace_vrr=" << (pace_vrr ? 1 : 0) << "\n";
    if (!player.directory.empty()) f << "player_directory=" << player.directory << "\n";
    f << "player_enabled=" << int(player.enabled) << "\n";
    f << "player_hide_cassette=" << int(player.hide_cassette) << "\n";
    for (const auto &[name, loop] : player.loops)
        if (loop.on()) f << "player_loop=" << write_loop(name, loop) << "\n";
    f << "player_mode=" << mode_id(player.mode) << "\n";
    f << "player_skin=" << MusicPanel::skin_ids[size_t(player.skin)] << "\n";
    f << "player_visible=" << int(player.visible) << "\n";
    f << "player_rect=" << player.x << "," << player.y << "," << player.size << "\n";
    for (int i = 0; i < MusicPanel::Count; ++i)
        f << "player_key" << i << "=" << SDL_GetScancodeName(player.keys[i]) << "\n";
    f << "music_volume=" << music_volume << "\n";
    f << "music_version=" << music_version_name(music_version) << "\n";
    if (original_track > 0) f << "original_track=" << original_tracks[original_track-1].file << "\n";
    if (!music_directory.empty()) f << "music_directory=" << music_directory << "\n";
    f << "effects_volume=" << effects_volume << "\n";
    f << "native_audio=" << (native_audio ? 1 : 0) << "\n";
    f << "deadzone=" << controls.deadzone << "\n";
    f << "joy_deadzone=" << controls.joy_deadzone << "\n";
    f << "accelerator_deadzone=" << controls.accelerator_deadzone << "\n";
    f << "brake_deadzone=" << controls.brake_deadzone << "\n";
    f << "wheel_sensitivity=" << controls.wheel_sensitivity << "\n";
    f << "steer_invert=" << (controls.steer_invert ? 1 : 0) << "\n";
    f << "link=" << (link ? 1 : 0) << "\n";
    f << "link_port=" << link_port << "\n";
    f << "link_next=" << link_next << "\n";
    f << "link_framesync=" << (link_framesync ? 1 : 0) << "\n";
    f << "relay_frames=" << relay_frames << "\n";
    f << "relay_url=" << relay_url << "\n";
    f << "ffb_strength=" << ffb_strength << "\n";
    f << "ffb_invert=" << (ffb_invert ? 1 : 0) << "\n";
    f << "pad_steer_sensitivity=" << controls.pad_steer_sensitivity << "\n";
    f << "pad_steer_speed=" << controls.pad_steer_speed << "\n";
    f << "ffb_log=" << (ffb_log ? 1 : 0) << "\n";
    f << "input_log=" << (input_log ? 1 : 0) << "\n";
    f << "wheel_model=" << wheel_model << "\n";
    f << "ffb_centring_override=" << (ffb_centring_override ? 1 : 0) << "\n";
    f << "legacy_logitech_wheels=" << (legacy_logitech_wheels ? 1 : 0) << "\n";
    for (int a = 0; a < kNumActions; a++) {
        const Binding &b = controls.bind[a];
        f << action_key(Action(a)) << ".key=" << (b.key == SDL_SCANCODE_UNKNOWN ? "" : SDL_GetScancodeName(b.key)) << "\n";
        f << action_key(Action(a)) << ".pad=" << b.pad.save() << "\n";
        f << action_key(Action(a)) << ".joy=" << b.joy.save() << "\n";
        if (a >= Gear1 && a <= GearDown && !b.extra.empty()) {
            f << action_key(Action(a)) << ".buttons=";
            for (size_t i = 0; i < b.extra.size(); ++i) f << (i ? "," : "") << b.extra[i].save();
            f << "\n";
        }
    }
}

double Config::aspect_ratio() const {
    double w = 0, h = 0;
    if (std::sscanf(aspect.c_str(), "%lf:%lf", &w, &h) != 2 || !std::isfinite(w) || !std::isfinite(h) || w <= 0 || h <= 0) return 0;
    return std::min(w / h, kMaxAspect);
}

double Config::solo_race_aspect(double native_window_aspect) const {
    if (arcade_43()) return 0.0;
    const double chosen = aspect_ratio();
    if (native_window_aspect <= 0.0 || chosen >= 32.0 / 9.0) return chosen;
    if (chosen == 0.0) return std::min(native_window_aspect, kMaxAspect);
    return std::min(chosen, native_window_aspect);
}

} // namespace app
