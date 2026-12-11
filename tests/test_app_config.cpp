// Persisted scenery settings round-trip through the same format as launcher.ini.
// Streams keep tests isolated from the user's live profile.
#include "app/config.h"
#include "app/dvc.h"
#include "app/hdr_shadow.h"
#include <cstdio>
#include <sstream>

int main() {
    int failures = 0;
    auto check = [&](bool value, const char *message) {
        if (!value) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message); }
    };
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
