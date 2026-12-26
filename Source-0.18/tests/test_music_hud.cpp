#include "app/hud_editor.h"
#include "app/cassette_audio.h"
#include <SDL3/SDL.h>
#include <cstdio>
#include <filesystem>

// Drive the real editor with ImGui events. Identify the bounds of the track
// photograph from its texture so this works across font and layout changes.
int main() {
    ImGui::CreateContext();
    auto &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {1600,900};
    // Match the SDL3 renderer's dynamic font mode. A legacy, fixed atlas
    // cannot report widths for the variable point sizes on the label.
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    io.Fonts->AddFontDefaultVector();
    app::i18n::add_fonts();
    app::music_display::add_marker_font();
    app::Config::profile = "qa-player-" + std::to_string(SDL_GetPerformanceCounter());
    const auto name = app::Config::path();
    const std::filesystem::path file(std::u8string(name.begin(),name.end()));
    if (std::filesystem::exists(file)) return 1;
    app::Config cfg;
    cfg.player.enabled = true;
    int selected = 0;
    ImVec2 grab, top, bottom;
    auto frame = [&] {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0,0});
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("Test",nullptr,ImGuiWindowFlags_NoDecoration);
        app::draw_hud_editor(cfg,selected,grab,reinterpret_cast<SDL_GPUTexture *>(123));
        auto &list = *ImGui::GetWindowDrawList();
        for (auto &cmd : list.CmdBuffer) {
            if (cmd.GetTexID()!=123 || cmd.ElemCount!=6) continue;
            top = list.VtxBuffer[list.IdxBuffer[cmd.IdxOffset]].pos;
            bottom = list.VtxBuffer[list.IdxBuffer[cmd.IdxOffset+2]].pos;
        }
        ImGui::End();
        ImGui::Render();
    };
    int failed=0;
    using Skin=app::MusicPanel::Skin;
    using app::music_display::scroll;
    if (scroll(1,300,174)!=0 || scroll(2,300,174)<=0 || scroll(9,151,174)!=0 ||
        scroll(1.35+(300+36.)/32.,300,174)!=0) ++failed;
    using namespace app::music_display;
    app::FolderPlayer::Status song{"Chasing the Sunrise",1,3,0,120};
    TapeSounds clips;
    for (auto cue : {TapeCue::Insert,TapeCue::Latch,TapeCue::Eject}) {
        const auto &wave=clips.clip(cue);
        float energy=0;
        for (float sample : wave) {
            if (!std::isfinite(sample) || std::abs(sample)>.75f) ++failed;
            energy+=sample*sample;
        }
        if (energy<1.f || std::abs(wave.back())>.001f) ++failed;
    }
    // Every bag holds all three models, including across bag boundaries.
    for (uint64_t seed=1; seed<=32; ++seed) {
        TapeShuffle shuffle(seed);
        auto previous=Skin::Compact;
        for (int i=0; i<300; ++i) {
            bool gold=false, silver=false, classic=false;
            for (int j=0; j<3; ++j) {
                const auto id=3*i+j+1;
                const auto model=shuffle.pick(id);
                if (model==previous || model!=shuffle.pick(id)) ++failed;
                previous=model;
                gold |= model==Skin::Gold;
                silver |= model==Skin::Silver;
                classic |= model==Skin::Cassette;
            }
            if (!gold || !silver || !classic) ++failed;
        }
    }
    // Quantized audio at 44.1 kHz, rendered at three different rates.
    for (int fps : {30,60,120}) {
        CassetteDeck d;
        auto track=song;
        track.playback_id=1;
        double now=0;
        d.update(now,track,.7f,false);
        for (int i=1; i<=fps*10; ++i) {
            now=double(i)/fps;
            track.elapsed=std::floor(now*44100/1024)*1024/44100.;
            const auto before=d.shown;
            d.update(now,track,.7f,false);
            const double step=(d.shown.elapsed-before.elapsed)*fps;
            if (step<.91 || step>1.09 || std::abs(d.shown.elapsed-track.elapsed)>.04) ++failed;
            for (bool left : {true,false}) {
                const double turn=std::remainder(reel(before,left).angle-reel(d.shown,left).angle,6.28318530718);
                if (turn*fps<2.2 || turn*fps>6.1) ++failed;
            }
        }
        const double frozen=d.shown.elapsed;
        track.paused=true;
        for (int i=0; i<fps; ++i) d.update(now+=1./fps,track,.7f,false);
        if (d.shown.elapsed!=frozen) ++failed;
        track.paused=false;
        d.update(now+=1./fps,track,.7f,false);
        if (d.shown.elapsed<=frozen) ++failed;
        for (int i=0; i<fps; ++i) d.update(now+=1./fps,track,.7f,false);
        if (d.shown.elapsed>track.elapsed+.075) ++failed;
        track.playback_id=2;
        track.elapsed=0;
        d.update(now+=1./fps,track,.7f,false);
        if (d.shown.playback_id!=1 || d.travel==d.closed) ++failed;
        for (int i=0; i<fps*2; ++i) d.update(now+=1./fps,track,.7f,false);
        if (d.shown.playback_id!=2 || d.travel!=d.closed) ++failed;
    }
    // Exercise the whole mechanism across different presentation rates.
    for (int fps : {30,60,120}) {
        CassetteDeck d;
        auto track=song;
        int tick=0;
        std::vector<TapeCue> cues;
        auto advance=[&](int frames,bool hide=true) {
            while (frames-->0) {
                const double before=d.travel;
                d.update(double(tick++)/fps,track,.7f,hide);
                const auto cue=tape_cue(before,d.travel);
                if (cue!=TapeCue::None) cues.push_back(cue);
            }
        };
        advance(6*fps);
        if (d.travel!=d.closed) ++failed;
        advance(2*fps);
        if (d.travel!=0) ++failed;
        if (cues!=std::vector<TapeCue>{TapeCue::Insert,TapeCue::Latch,TapeCue::Eject}) ++failed;
        cues.clear();
        track.paused=true;
        advance(2*fps);
        if (d.travel!=d.closed || !d.shown.paused) ++failed;
        track.index=2; track.title="Second";
        advance(fps/4);
        if (d.shown.index!=1 || d.travel<=d.empty || d.travel>=d.closed) ++failed;
        track.index=3; track.title="Third";
        advance(2*fps);
        if (d.shown.title!="Third" || d.travel!=d.closed) ++failed;
        if (cues!=std::vector<TapeCue>{TapeCue::Insert,TapeCue::Latch,TapeCue::Eject,
                                      TapeCue::Insert,TapeCue::Latch}) ++failed;
        advance(10*fps);
        if (d.travel!=0) ++failed;
        d.wake=true;
        advance(fps/2);
        if (d.travel<=d.empty || d.travel>=d.seated) ++failed;
        advance(10*fps,false);
        if (d.travel!=d.closed) ++failed;
        advance(2*fps);
        if (d.travel!=0) ++failed;
        track.elapsed=7.;
        d.update(double(tick++)/fps,track,.8f,true);
        advance(2*fps);
        track.elapsed=0;
        advance(fps/4);
        if (d.travel>=d.closed || d.shown.elapsed!=7.) ++failed;
    }
    if (reel(song,true).radius!=37 || reel(song,false).radius!=17) ++failed;
    song.elapsed=.15;
    if (std::abs(reel(song,false).angle)<=std::abs(reel(song,true).angle)) ++failed;
    song.elapsed=60;
    auto middle=reel(song,false);
    if (std::abs(middle.radius-reel(song,true).radius)>.001f) ++failed;
    song.paused=true;
    if (reel(song,false).angle!=middle.angle) ++failed;
    song.elapsed=120;
    if (reel(song,true).radius!=17 || reel(song,false).radius!=37) ++failed;
    song.duration=0;
    if (!std::isfinite(reel(song,true).angle)) ++failed;
    // Check word wrapping and paging without relying on a particular OS font.
    ImGui::NewFrame();
    const std::string long_name="Nightona After Dark - Midnight Mix";
    const std::string very_long="Long live the cassette " + long_name + " - " + long_name + " - " + long_name;
    for (float scale : {.4875f,.65f,.845f,1.f,1.6f}) {
        auto *font=label_font(long_name);
        const std::string tagged="RUA - Chasing the Sunrise";
        const auto rows=inscription(font,tagged,scale,0,3);
        if (rows.first!="RUA" || rows.second!="Chasing the Sunrise") ++failed;
        const auto short_text=inscription(font,song.title,scale,0);
        const auto two=inscription(font,long_name,scale,0);
        const auto first=inscription(font,very_long,scale,0);
        const auto next=inscription(font,very_long,scale,5);
        if (short_text.first!=song.title || !short_text.second.empty() ||
            two.first.empty() || two.second.empty() || first.first.data()==next.first.data()) {
            std::fprintf(stderr,"Failed cassette label layout at scale %.2f\n",scale);
            ++failed;
        }
        for (auto part : {two.first,two.second})
            if (!part.empty() && font->CalcTextSizeA(two.size,FLT_MAX,0,part.data(),part.data()+part.size()).x>196*scale) ++failed;
    }
    ImGui::EndFrame();
    for (Skin skin : {Skin::Compact,Skin::Radio,Skin::Amber,Skin::Modern,Skin::Cassette,Skin::Gold,Skin::Silver,Skin::RandomTape})
    for (const char *format : {"16:9","32:9","48:9"}) {
        cfg.aspect = format;
        cfg.player = {};
        cfg.player.enabled = true;
        cfg.player.size = 135;
        cfg.player.skin = skin;
        selected=0;
        frame();
        frame();
        const float width=bottom.x-top.x, height=bottom.y-top.y;
        auto r=cfg.player.rect(width,height);
        io.AddMousePosEvent(top.x+r.x+r.w*.5f,top.y+r.y+r.h*.5f);
        frame();
        io.AddMouseButtonEvent(0,true);
        frame();
        io.AddMousePosEvent(bottom.x-2,top.y+2);
        frame();
        io.AddMouseButtonEvent(0,false);
        frame();
        app::Config saved;
        saved.load();
        if (selected!=rt::HudLayout::Count || saved.player.x!=1000 || saved.player.y!=0 ||
            saved.player.skin!=skin || saved.player.size!=135 || !saved.player.enabled || saved.hud_layout.custom()) {
            std::fprintf(stderr,"Failed drag in %s (selected %d, saved %d %d)\n",
                         format,selected,saved.player.x,saved.player.y);
            ++failed;
        }
    }
    // The same saved player must preview correctly after a live language change.
    cfg.player.visible = true;
    cfg.player.directory = "C:/Mix/Моя музыка";
    cfg.player.mode = app::MusicMode::Shuffle;
    for (const auto &lang : app::i18n::languages()) {
        cfg.language = lang.code;
        cfg.save();
        app::Config loaded;
        loaded.load();
        if (loaded.language != lang.code || loaded.player.directory != cfg.player.directory ||
            loaded.player.mode != cfg.player.mode || loaded.player.skin != cfg.player.skin ||
            loaded.player.keys != cfg.player.keys) ++failed;
        app::i18n::set(loaded.language);
        for (auto model : {Skin::Gold, Skin::Silver, Skin::RandomTape}) {
            cfg.player.skin = model;
            top = bottom = {};
            frame();
            if (bottom.x <= top.x || bottom.y <= top.y) ++failed;
        }
    }
    ImGui::DestroyContext();
    std::filesystem::remove(file);
    std::error_code ec;
    std::filesystem::remove(file.parent_path(), ec);
    return failed != 0;
}
