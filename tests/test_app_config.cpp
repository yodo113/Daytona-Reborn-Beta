#include "runtime/race_announcements.h"
// Persisted scenery settings round-trip through the same format as launcher.ini.
// Streams keep tests isolated from the user's live profile.
#include "app/config.h"
#include "app/dvc.h"
#include "app/hdr_shadow.h"
#include <cstdio>
#include <cmath>
#include <sstream>

int main() {
    int failures = 0;
    auto check = [&](bool value, const char *message) {
        if (!value) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message); }
    };
    {
        app::Config c;
        check(!c.glass_reflections, "glass defaults off");
        std::istringstream legacy("music_volume=0.25\nrace_announcements=0\nnight_mode=1\n");
        c.read(legacy);
        check(!c.glass_reflections && c.night_mode, "no opt-in on migration");
        c.glass_reflections=true;
        c.apply_display_preset(false);
        c.apply_display_preset(true);
        check(c.glass_reflections, "independent of display presets");
        for (bool value : {true,false}) {
            c.glass_reflections=value;
            std::ostringstream bytes; c.write(bytes);
            std::istringstream saved(bytes.str());
            app::Config restarted; restarted.read(saved);
            check(restarted.glass_reflections==value, "glass round-trip");
            check(restarted.music_volume==.25f && !restarted.race_announcements, "independent sound");
        }
    }
    {
        app::Config c;
        using P = app::MusicPanel;
        check(!c.player.enabled, "old profiles never opt into folder playback");
        {
            app::Config before;
            std::istringstream old("mute=0\nmusic_volume=0.5\neffects_volume=0.75\n");
            before.read(old);
            check(c.race_announcements && before.race_announcements && snd::play_race_calls(),
                  "race calls default on, including existing profiles");
            for (bool enable : {false, true}) {
                before.race_announcements = enable;
                std::ostringstream written;
                before.write(written);
                app::Config after;
                after.race_announcements = !enable;
                std::istringstream file(written.str());
                after.read(file);
                check(after.race_announcements == enable && !after.mute &&
                      after.music_volume == 0.5f && after.effects_volume == 0.75f,
                      "race calls persist independently of music, effects and mute");
            }
            for (unsigned sample = 0; sample < 512; ++sample) {
                const bool fixed = sample >= 22 && sample <= 24;
                const bool banked = sample >= 55 && sample <= 59;
                check(!snd::race_call(0,1,sample) && snd::race_call(1,0,sample)==fixed &&
                      snd::race_call(1,2,sample)==fixed && snd::race_call(1,1,sample)==(fixed||banked),
                      "only spoken race cues on PCM2");
            }
        }
        check(c.player.mode==app::MusicMode::All && c.player.keys[P::CycleMode]==SDL_SCANCODE_R,
              "existing playlists default to repeat all with R");
        check(app::next_mode(app::MusicMode::Shuffle)==app::MusicMode::All &&
              app::next_mode(app::MusicMode::All)==app::MusicMode::One &&
              app::next_mode(app::MusicMode::One)==app::MusicMode::Shuffle,"one playback mode button");
        app::Config legacy;
        std::istringstream oldest("player_key2=R\nplayer_enabled=1\nplayer_mode=bad\n");
        legacy.read(oldest);
        check(legacy.player.command(SDL_SCANCODE_R,legacy.controls)==P::Next &&
              legacy.player.mode==app::MusicMode::All,"old custom R binding wins");
        check(c.player.command(SDL_SCANCODE_MUTE,c.controls)==-1,"inactive player ignores hardware keys");
        app::Config old_m;
        std::istringstream assigned_m("player_key2=M\nplayer_enabled=1\n");
        old_m.read(assigned_m);
        check(old_m.player.command(SDL_SCANCODE_M,old_m.controls)==P::Next &&
              old_m.player.command(SDL_SCANCODE_MUTE,old_m.controls)==P::Mute,"keep custom M and hardware mute");
        old_m.controls.bind[app::Brake].key=SDL_SCANCODE_MEDIA_NEXT_TRACK;
        check(old_m.player.command(SDL_SCANCODE_MEDIA_NEXT_TRACK,old_m.controls)==-1,
              "driving bindings win over hardware media aliases");
        c.player.enabled=true;
        c.player.mode=app::MusicMode::Shuffle;
        c.player.visible=false;
        c.player.skin=P::Skin::Amber;
        c.player.hide_cassette=true;
        c.player.x=827; c.player.y=49; c.player.size=138;
        c.player.keys[P::Next]=SDL_SCANCODE_F12;
        c.music_directory="C:/Music/Tour 3";
        c.original_track=2;
        check(c.player.folder(c.music_directory)==c.music_directory, "inherit existing folder");
        c.player.directory="C:/Mix";
        std::stringstream saved;
        c.write(saved);
        app::Config b;
        b.read(saved);
        check(b.player.enabled && !b.player.visible && b.player.size==138 && b.player.x==827 &&
              b.player.hide_cassette && b.player.skin==P::Skin::Amber && b.player.y==49 && b.original_track==2 && b.music_directory==c.music_directory && b.player.folder(b.music_directory)=="C:/Mix","player and fallback survive restart");
        check(b.player.mode==app::MusicMode::Shuffle && b.player.command(SDL_SCANCODE_R,b.controls)==P::CycleMode,
              "saved shuffle mode and shortcut");
        check(b.player.command(SDL_SCANCODE_F12,b.controls)==P::Next,"hidden player still receives shortcuts");
        check(b.player.mute_key_loaded && b.player.keys[P::Mute]==c.player.keys[P::Mute],
              "saved mute key is preserved on relaunch");
        check(b.player.conflict(P::Next,SDL_SCANCODE_F5,b.controls) &&
              b.player.conflict(P::Next,SDL_SCANCODE_F11,b.controls) &&
              b.player.conflict(P::Next,SDL_SCANCODE_F8,b.controls),"reserved and duplicate keys");
        b.controls.bind[app::Accelerate].key=SDL_SCANCODE_F12;
        check(b.player.command(SDL_SCANCODE_F12,b.controls)==-1,"driving always wins after rebinding");
        std::istringstream bad("player_skin=invalid\nplayer_rect=-15,6000,9999\nplayer_key7=F8\n");
        b.read(bad);
        check(b.player.skin==P::Skin::Compact && b.player.x==0 && b.player.y==1000 && b.player.size==160,"invalid positions clamped");
        P panel;
        panel.x=1000;
        panel.y=1000;
        for (auto skin : {P::Skin::Cassette,P::Skin::Gold,P::Skin::Silver,P::Skin::RandomTape}) {
            panel.skin=skin;
            for (int size : {75,100,130,160}) {
                panel.size=size;
                const auto r=panel.rect(3360,1440);
                const float scale=2.f*size/100.f*.65f;
                check(std::abs(r.w-266*scale)<.001f && std::abs(r.h-154*scale)<.001f,
                      "all tapes shrink equally without changing proportions");
                check(std::abs(r.x+r.w-3360)<.001f && std::abs(r.y+r.h-1440)<.001f,
                      "resized tape remains anchored to the selected corner");
            }
        }
        panel.size=100;
        for (auto skin : {P::Skin::Compact,P::Skin::Radio,P::Skin::Amber,P::Skin::Modern}) {
            panel.skin=skin;
            const auto r=panel.rect(1280,720);
            check(r.w==panel.width_units() && r.h==panel.height_units(),"non-tape styles keep their size");
        }
        for (float w : {1280.f,2560.f,3840.f}) {
            auto rect=b.player.rect(w,720);
            check(rect.x>=0 && rect.y>=0 && rect.x+rect.w<=w && rect.y+rect.h<=720,"player fits widescreen bounds");
        }
    }
    app::Config original;
    check(original.draw_budget == 0 && original.aspect_ratio() == 0, "new installs preserve original defaults");
    check(original.music_version == app::MusicVersion::Arcade && original.music_directory.empty(),
          "new settings use arcade music next to the game by default");
    {   // display presets: Performance never turns on variable refresh; Basique is the original image
        app::Config preset;
        preset.pace_vrr = true;
        preset.volume = 0.3f;
        preset.apply_display_preset(true);
        check(preset.display_preset_is_performance() && !preset.pace_vrr && preset.volume == 0.3f,
              "Performance preset: enhanced image, no VRR, sound untouched");
        check(preset.draw_distance == 2, "Performance preset: the farthest scenery");
        preset.apply_display_preset(false);
        check(!preset.display_preset_is_performance() && preset.renderer == "software" && !preset.sun_shadows,
              "Basique preset: the original image");
        check(preset.draw_distance == 0, "Basique preset: the cabinet's own draw distance");
        // an existing profile with an option unticked keeps it on load
        app::Config ticked;
        ticked.apply_display_preset(true);
        ticked.sun_shadows = false;
        std::ostringstream saved;
        ticked.write(saved);
        app::Config reloaded;
        std::istringstream back(saved.str());
        reloaded.read(back);
        check(!reloaded.sun_shadows && reloaded.hdr10 && reloaded.scenery_3d, "an unticked option survives save/load");
        app::Config sandbox_session;
        sandbox_session.apply_display_preset(true);
        sandbox_session.session_software = true;
        check(!sandbox_session.uses_hardware_renderer(), "a sandbox session draws with the software renderer");
        std::ostringstream session_saved;
        sandbox_session.write(session_saved);
        check(session_saved.str().find("renderer=hardware\n") != std::string::npos &&
              session_saved.str().find("session_software") == std::string::npos,
              "the sandbox session does not rewrite the saved hardware profile");
        app::Config session_reloaded;
        std::istringstream session_back(session_saved.str());
        session_reloaded.read(session_back);
        check(session_reloaded.renderer == "hardware" && !session_reloaded.session_software &&
              session_reloaded.uses_hardware_renderer(),
              "the saved profile still draws hardware on a physical PC");
        // a Performance profile saved before the preset set the distance: farthest once
        app::Config old_preset;
        old_preset.apply_display_preset(true);
        old_preset.draw_distance = 0;
        std::ostringstream old_saved;
        old_preset.write(old_saved);
        std::string old_text = old_saved.str();
        const auto mark = old_text.find("draw_distance_chosen=1\n");
        check(mark != std::string::npos, "the draw distance choice is recorded");
        if (mark != std::string::npos) old_text.erase(mark, std::string("draw_distance_chosen=1\n").size());
        app::Config migrated;
        std::istringstream old_back(old_text);
        migrated.read(old_back);
        check(migrated.draw_distance == 2, "an old Performance profile gets the farthest scenery");
        app::Config kept;
        std::istringstream new_back(old_saved.str());
        kept.read(new_back);
        check(kept.draw_distance == 0, "a recorded draw distance is kept");
    }
    original.music_version = app::MusicVersion::Dreamcast;
    original.music_directory = "my tracks/music";
    original.aspect = "21:9";
    original.draw_distance = 2;
    original.draw_budget = 5000;
    std::ostringstream output;
    original.write(output);
    app::Config loaded;
    std::istringstream input(output.str());
    loaded.read(input);
    check(loaded.music_version == app::MusicVersion::Dreamcast && loaded.music_directory == "my tracks/music",
          "music version and local directory survive save/load");
    std::istringstream unknown("music_version=unsupported\n");
    loaded.read(unknown);
    check(loaded.music_version == app::MusicVersion::Arcade, "unsupported music version falls back to Arcade");
    check(loaded.aspect_ratio() == 21.0 / 9.0 && loaded.draw_budget == 5000 && loaded.draw_distance == 2,
          "custom budget independent of aspect and distance survives save/load");
    std::istringstream automatic("draw_budget=0\naspect=21:9\n");
    loaded.read(automatic);
    check(loaded.draw_budget == 0 && loaded.aspect_ratio() == 21.0 / 9.0, "return to Automatic survives load");
    loaded.aspect = "32:9";
    check(loaded.solo_race_aspect(16.0 / 9.0) == 32.0 / 9.0, "32:9 preview on a narrower screen");
    loaded.aspect = "48:9";
    std::ostringstream panorama;
    loaded.write(panorama);
    std::istringstream saved_panorama(panorama.str());
    app::Config restored;
    restored.read(saved_panorama);
    check(restored.solo_race_aspect(21.0 / 9.0) == 48.0 / 9.0, "48:9 survives save and relaunch");
    loaded.aspect = "64:9";
    check(loaded.aspect_ratio() == 48.0 / 9.0, "unsupported ratio capped");
    loaded.aspect = "21:9";
    check(loaded.solo_race_aspect(16.0 / 9.0) == 16.0 / 9.0, "legacy native fit");
    loaded.aspect.clear();
    check(loaded.solo_race_aspect(48.0 / 9.0) == 48.0 / 9.0, "automatic on a flat panoramic desktop");
    loaded.aspect = "4:3";
    check(loaded.solo_race_aspect(48.0 / 9.0) == 0.0, "arcade framing on a panoramic desktop");
    for (auto value : {"-1", "1000001", "4294967296", "123oops", ""}) {
        std::istringstream bad(std::string("draw_budget=") + value + "\n");
        loaded.draw_budget = 9000;
        loaded.read(bad);
        check(loaded.draw_budget == 0, "invalid budget falls back to Automatic");
    }
    std::istringstream legacy("aspect=16:9\ndraw_distance=1\n");
    app::Config old;
    old.read(legacy);
    check(old.draw_budget == 0 && old.draw_distance == 1, "old settings use Automatic");
    check(!old.scenery_3d && !old.interpolate && !old.cars_near_model, "beta enhancements default off");
    check(!vibrance::enabled && vibrance::intensity == 25 && hdr_shadow::depth == 0,
          "older profiles keep the reference colour settings");
    {
        app::Config customized;
        std::istringstream settings("language=ja\nrtx_dynamic_vibrance=0\nrtx_vibrance_intensity=63\nhdr_shadow_depth=25\n");
        customized.read(settings);
        std::ostringstream saved;
        customized.write(saved);
        app::Config restored;
        std::istringstream contents(saved.str());
        restored.read(contents);
        check(restored.language == "ja" && !vibrance::enabled && vibrance::intensity == 63 && hdr_shadow::depth == 25,
              "a disabled filter retains its intensity alongside the user's language and HDR settings");
        restored.language = "de";
        std::ostringstream german;
        restored.write(german);
        app::Config reopened;
        std::istringstream second_load(german.str());
        reopened.read(second_load);
        check(reopened.language == "de" && !vibrance::enabled && vibrance::intensity == 63 && hdr_shadow::depth == 25,
              "selecting German persists on restart without changing the display settings");
        std::istringstream excessive("rtx_dynamic_vibrance=1\nrtx_vibrance_intensity=120\n");
        restored.read(excessive);
        check(vibrance::enabled && vibrance::intensity == 100, "restored filter intensity stays in range");
    }
    {
        app::Config beta;
        beta.scenery_3d = beta.interpolate = beta.cars_near_model = true;
        std::ostringstream saved;
        beta.write(saved);
        app::Config back;
        std::istringstream in(saved.str());
        back.read(in);
        check(back.scenery_3d && back.interpolate && back.cars_near_model, "beta enhancements survive save/load");
    }
    for (auto mode : {"native", "native-direct", "1", "4"}) {
        app::Config saved;
        const std::string setting = std::string("supersampling=") + mode + "\n";
        std::istringstream resolution(setting);
        saved.read(resolution);
        const bool native = std::string_view(mode).starts_with("native");
        check(saved.uses_native_resolution() == native, "only native modes follow the window");
        std::ostringstream serialized;
        saved.write(serialized);
        check(serialized.str().find(setting) != std::string::npos, "resolution mode survives save/load");
    }
    for (auto value : {"nan:9", "21:inf", "21:0", "-21:9"}) {
        loaded.aspect = value;
        check(loaded.aspect_ratio() == 0, "non-finite and invalid aspect rejected");
    }
    {   // A 4:3 cabinet can have four individually wired view switches.
        app::Config fixture;
        fixture.aspect = "4:3";
        fixture.controls.set_defaults();
        constexpr SDL_Scancode custom[] = {SDL_SCANCODE_J, SDL_SCANCODE_K, SDL_SCANCODE_L, SDL_SCANCODE_H};
        constexpr app::Action views[] = {app::View1, app::View2, app::View3, app::View4};
        for (int i = 0; i < 4; ++i) fixture.controls.bind[views[i]].key = custom[i];
        std::ostringstream saved;
        fixture.write(saved);
        std::istringstream profile(saved.str());
        app::Config loaded;
        loaded.read(profile);
        check(loaded.aspect == "4:3", "cabinet aspect restored");
        bool keys[SDL_SCANCODE_COUNT]{};
        app::Devices none;
        const auto neutral = loaded.controls.sample(keys, none);
        for (int i = 0; i < 4; ++i) {
            check(loaded.controls.bind[views[i]].key == custom[i], "custom view key restored");
            keys[custom[i]] = true;
            const auto down = loaded.controls.sample(keys, none);
            check((neutral.in0 ^ down.in0) == (i < 3 ? (0x20 << i) : 0) &&
                  (neutral.in1 ^ down.in1) == (i == 3 ? 1 : 0), "custom view port after reload");
            keys[custom[i]] = false;
            const auto up = loaded.controls.sample(keys, none);
            check(up.in0 == neutral.in0 && up.in1 == neutral.in1, "custom view released after reload");
        }
    }
    {   // A wheel button's binding, the trace and the chosen wheel survive a restart.
        app::Config wheel;
        wheel.controls.bind[app::View1].joy = app::JoyInput::parse("button:030000b70e0000002000000000007600:39");
        wheel.input_log = true;
        wheel.wheel_model = "generic";
        std::ostringstream out;
        wheel.write(out);
        app::Config back;
        std::istringstream in(out.str());
        back.read(in);
        check(back.controls.bind[app::View1].joy.save() == "button:030000b70e0000002000000000007600:39",
              "wheel button binding survives save/load");
        check(back.input_log && back.wheel_model == "generic", "input trace and wheel model survive save/load");
    }
    return failures ? 1 : 0;
}
