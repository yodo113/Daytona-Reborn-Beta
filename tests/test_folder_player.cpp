#include "app/folder_player.h"
#include "app/music_keys.h"
#include "app/music_tags.h"
#include "app/playlist_order.h"
#include <vector>
#include <SDL3/SDL.h>
#include <cstdio>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;
using app::FolderPlayer;

static void tone(const fs::path &path, bool tagged=false) {
    // 1 s mono, 8 kHz, entirely synthetic.
    std::ofstream f(path, std::ios::binary);
    auto put = [&](unsigned n,int count){ while (count--) { f.put(char(n)); n>>=8; } };
    f.write("RIFF",4); put(16036+(tagged ? 40 : 0),4); f.write("WAVEfmt ",8); put(16,4); put(1,2); put(1,2);
    put(8000,4); put(16000,4); put(2,2); put(16,2); f.write("data",4); put(16000,4);
    for (int i=0; i<8000; ++i) put(i%20 < 10 ? 200 : -200,2);
    if (tagged) {
        f.write("LIST",4); put(32,4); f.write("INFO",4);
        f.write("IART",4); put(4,4); f.write("RUA",4);
        f.write("INAM",4); put(8,4); f.write("Circuit",8);
    }
}

int main() {
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER,"dummy");
    if (!SDL_Init(SDL_INIT_AUDIO)) return 1;
    const auto root = fs::temp_directory_path() / ("music-" + std::to_string(SDL_GetPerformanceCounter()));
    if (!fs::create_directory(root)) return 1;
    auto path = [](const fs::path &p) {
        auto text=p.u8string();
        return std::string(reinterpret_cast<const char*>(text.data()),text.size());
    };
    int errors = 0;
    auto check = [&](bool ok,const char *msg) {
        if (!ok) { std::fprintf(stderr,"FAIL: %s (%s)\n",msg,SDL_GetError()); ++errors; }
    };
    auto wait = [](auto done) {
        for (int i=0; i<300; ++i) {
            if (done()) return true;
            SDL_Delay(10);
        }
        return false;
    };
#ifdef _WIN32
    // A private message-only window. Even unhandled test commands stay here,
    // so this test never sends a volume or playback command to the desktop.
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpszClassName=L"MusicKeysTest";
    wc.lpfnWndProc=[](HWND w,UINT msg,WPARAM wp,LPARAM lp)->LRESULT {
        if (msg==WM_APPCOMMAND) return FALSE;
        return DefWindowProcW(w,msg,wp,lp);
    };
    if (!RegisterClassW(&wc)) return 1;
    HWND target=CreateWindowExW(0,wc.lpszClassName,L"",0,0,0,0,0,HWND_MESSAGE,nullptr,wc.hInstance,nullptr);
    if (!target) return 1;
    {
        SDL_Scancode got=SDL_SCANCODE_UNKNOWN;
        bool active=true;
        app::MusicWindowCommands bindings(target,[&](SDL_Scancode key){ got=key; return active; });
        auto send=[&](int cmd){ return SendMessageW(target,WM_APPCOMMAND,0,MAKELPARAM(0,cmd)); };
        for (auto [cmd,key] : {std::pair{APPCOMMAND_MEDIA_PLAY_PAUSE,SDL_SCANCODE_MEDIA_PLAY_PAUSE},
                {APPCOMMAND_MEDIA_PLAY,SDL_SCANCODE_MEDIA_PLAY},{APPCOMMAND_MEDIA_PAUSE,SDL_SCANCODE_MEDIA_PAUSE},
                {APPCOMMAND_MEDIA_PREVIOUSTRACK,SDL_SCANCODE_MEDIA_PREVIOUS_TRACK},
                {APPCOMMAND_MEDIA_NEXTTRACK,SDL_SCANCODE_MEDIA_NEXT_TRACK},
                {APPCOMMAND_VOLUME_UP,SDL_SCANCODE_VOLUMEUP},{APPCOMMAND_VOLUME_DOWN,SDL_SCANCODE_VOLUMEDOWN},
                {APPCOMMAND_VOLUME_MUTE,SDL_SCANCODE_MUTE}}) {
            check(send(cmd)==TRUE && got==key,"Windows multimedia command");
        }
        active=false;
        check(send(APPCOMMAND_MEDIA_PAUSE)==FALSE,"inactive player passes commands through");
    }
    DestroyWindow(target);
    UnregisterClassW(wc.lpszClassName,wc.hInstance);
#endif
    // Different tones must peak in different bands even in anti-phase stereo.
    for (auto [frequency,peak] : {std::pair{100,1},{1000,6},{6300,10}}) {
        app::MusicSpectrum meter(48000,2);
        std::array<float,4096> pcm{};
        for (int part=0; part<8; ++part) {
            for (int n=0; n<2048; ++n) {
                pcm[n*2]=.25f*float(std::sin((part*2048+n)*frequency*6.283185307/48000));
                pcm[n*2+1]=-pcm[n*2];
            }
            meter.push(pcm.data(),2048);
        }
        check(meter.at(799)==app::MusicLevels{},"never show queued audio early");
        auto bars=meter.at(16000);
        check(std::max_element(bars.begin(),bars.end())==bars.begin()+peak && bars[peak]>.6f,"stereo peak");
        pcm.fill(0);
        for (int j=0;j<20;++j) meter.push(pcm.data(),2048);
        check(meter.at(16000)==bars,"retains audible window");
        auto quiet=meter.at(56000);
        check(*std::max_element(quiet.begin(),quiet.end())<.01f,"falls on silence");
    }
    using app::MusicTags;
    MusicTags tags;
    check(tags.label("Track")=="Track","no tags uses filename");
    std::string legacy(128,' ');
    legacy.replace(0,6,"TAGOld");
    legacy.replace(33,3,"RUA");
    tags.id3v1(legacy);
    check(tags.label("09")=="RUA - Old","ID3v1 fixed-width fields");
    const char utf16[]="ID3\3\0\0\0\0\0\23TIT2\0\0\0\11\0\0\1\xff\xfeN\0e\0w\0";
    tags.id3v2({utf16,sizeof(utf16)-1});
    check(tags.label("09")=="RUA - New","ID3v2.3 UTF-16 overrides legacy title only");
    const std::string accent=path(fs::path(u8"Été"));
    check(MusicTags::text("\xc9t\xe9",MusicTags::Latin1)==accent,"Latin-1 accents");
    check(MusicTags::text(" \t\n ",MusicTags::Utf8).empty(),"blank tag");
    check(MusicTags::text("\xff",MusicTags::Utf8).empty(),"invalid UTF-8");
    check(MusicTags::text(std::string(4096,'a'),MusicTags::Utf8).empty(),"oversized field");
    const char utf8[]="ID3\4\0\0\0\0\0\20TIT2\0\0\0\6\0\0\3\xc3\x89t\xc3\xa9";
    MusicTags partial;
    partial.id3v2({utf8,sizeof(utf8)-2});
    check(partial.label("Track")=="Track","truncated tag");
    partial.id3v2({utf8,sizeof(utf8)-1});
    check(partial.label("Track")==accent,"ID3v2.4 UTF-8 title only");
    check(MusicTags{"RUA",""}.label("Track")=="RUA - Track","artist only");
    check(MusicTags{"RUA",""}.label("RUA - Track")=="RUA - Track","avoid repeated prefix");
    using app::MusicMode;
    for (int count : {1,2,3,11}) {
        for (int seed=1;seed<=20;++seed) {
            app::PlaylistOrder order(seed);
            std::vector<int> history;
            for (int round=0;round<6;++round) {
                std::vector<bool> seen(count);
                for (int i=0;i<count;++i) {
                    const int track=order.pick(count,MusicMode::Shuffle,0,!history.empty());
                    if (track<0 || track>=count) return 1;
                    check(!seen[track],"one of each track per shuffled pass");
                    check(count==1 || history.empty() || track!=history.back(),"no adjacent repeats");
                    seen[track]=true;
                    history.push_back(track);
                }
            }
            for (int offset=2;offset<=count+1;++offset)
                check(order.pick(count,MusicMode::Shuffle,-1,false)==history[history.size()-offset],
                      "previous uses real shuffled history across pass boundary");
            check(order.pick(count,MusicMode::Shuffle,count,false)==history.back(),"forward restores shuffled track");
            order.reset();
            check(order.pick(count,MusicMode::All,0,false)==0,"ordered start");
            check(order.pick(count,MusicMode::All,-1,false)==count-1,"previous wraps");
            check(order.pick(count,MusicMode::One,0,true)==count-1,"repeat one");
            check(order.pick(count,MusicMode::One,1,true)==0,"manual skip overrides repeat");
            if (count>1) check(order.pick(count,MusicMode::Shuffle,0,true)!=0,"shuffle counts current title");
        }
    }
    FolderPlayer a,b;
    app::MusicPanel panel;
    panel.enabled = true;
    app::Controls controls;
    app::MusicKeys keys;
    float volume=.4f;
    Uint64 clock=100;
    auto press=[&](SDL_Scancode key,bool native=false) {
        return keys.press(key,native,clock+=10,a,panel,controls,volume);
    };
    check(!press(SDL_SCANCODE_MEDIA_PLAY_PAUSE),"no shortcuts before playback");
    a.configure(true,path(root/"absent"));
    a.sync(true,false,1);
    check(wait([&]{return a.status().scanned;}) && !a.active(),"missing folder preserves original mix");
    tone(root/"02 - B.WAV",true);
    tone(root/fs::path(u8"01 - Été.wav"));
    std::ofstream(root/"bad.mp3") << "bad";
    std::ofstream(root/"bad.flac") << "bad";
    std::ofstream(root/"bad.wav") << "bad";
    tone(root/"other.txt");
    a.configure(true,path(root));
    check(wait([&]{return a.status().scanned;}) && !a.active() && a.status().count==2,"scan and filter before start");
    a.sync(true,false,.4f);
    check(wait([&]{return a.active() && a.status().elapsed>.06;}),"play");
    check(a.status().title == path(fs::path(u8"01 - Été")) && a.status().duration == 1.,"UTF-8 title and duration");
    check(a.status().levels[4]>.05f && a.status().levels[10]==0,"8 kHz mono has no high bands");
    const auto first_id=a.status().playback_id;
    const double before_mute=a.status().elapsed;
    check(press(SDL_SCANCODE_MUTE,true) && press(SDL_SCANCODE_MUTE) && a.muted(),"one press via Windows and SDL");
    a.sync(true,false,volume);
    check(wait([&]{auto state=a.status();return state.levels==app::MusicLevels{} &&
        !state.paused && state.elapsed>before_mute+.05;}),"mute silences while playhead advances");
    check(press(SDL_SCANCODE_M) && !a.muted() && volume==.4f,"M restores the same volume");
    a.sync(true,false,volume);
    check(wait([&]{return a.status().levels[4]>.05f;}),"unmute restores meter");
    check(press(SDL_SCANCODE_VOLUMEDOWN) && volume<.4f && press(SDL_SCANCODE_VOLUMEUP) &&
          std::abs(volume-.4f)<.001f,"volume keys");
    check(press(SDL_SCANCODE_MEDIA_PAUSE) && press(SDL_SCANCODE_MEDIA_PAUSE) &&
          wait([&]{return a.status().paused;}),"separate pause command is idempotent");
    SDL_Delay(80);
    const auto t=a.status().elapsed;
    SDL_Delay(150);
    check(a.active() && a.status().levels==app::MusicLevels{} && a.status().elapsed==t,"frozen playhead owns music channel");
    check(press(SDL_SCANCODE_MEDIA_PLAY) && press(SDL_SCANCODE_MEDIA_PLAY) &&
          wait([&]{return a.status().elapsed>t;}),"separate play resumes");
    check(press(SDL_SCANCODE_MEDIA_PLAY_PAUSE) && press(SDL_SCANCODE_MEDIA_PLAY_PAUSE,true) &&
          wait([&]{return a.status().paused;}),"duplicate pause is consumed");
    check(press(SDL_SCANCODE_MEDIA_PLAY_PAUSE) && wait([&]{return !a.status().paused;}),
          "a fast second tap resumes");
    b.configure(true,path(root));
    b.sync(true,false,.5f);
    check(wait([&]{return b.active();}),"second player");
    check(first_id && a.status().playback_id==first_id,"pause and volume keep the same cassette");
    check(press(SDL_SCANCODE_MEDIA_PREVIOUS_TRACK),"hardware previous");
    check(wait([&]{return a.status().index==2;}) && b.status().index==1,"previous wraps independently");
    check(a.status().cassette_label=="RUA - Circuit" && a.status().title=="02 - B","RIFF artist and title on tape");
    const auto second_id=a.status().playback_id;
    check(first_id!=second_id,"skip changes cassette");
    check(press(SDL_SCANCODE_MEDIA_NEXT_TRACK),"hardware next");
    check(wait([&]{return a.status().index==1;}),"next wraps");
    check(a.status().cassette_label==path(fs::path(u8"01 - Été")),"untagged tape clears previous metadata");
    const auto replay_id=a.status().playback_id;
    check(replay_id!=second_id && replay_id!=first_id,"return to same file is a new playback");
    check(wait([&]{return a.status().index==2;}),"automatic advance");
    check(replay_id!=a.status().playback_id,"automatic advance changes cassette");
    const auto before_repeat=a.status().playback_id;
    a.sync(true,false,.4f,MusicMode::One);
    check(wait([&]{return a.status().mode==MusicMode::One;}) && a.status().playback_id==before_repeat,
          "mode switch does not restart a playing song");
    check(wait([&]{return a.status().playback_id!=before_repeat;}) && a.status().index==2,
          "repeat one at end of audio");
    a.skip(1);
    check(wait([&]{return a.status().index==1;}),"manual skip during repeat one");
    const auto new_track=a.status().playback_id;
    check(wait([&]{return a.status().playback_id!=new_track;}) && a.status().index==1,
          "repeat follows selected song");
    a.sync(true,false,.4f,MusicMode::Shuffle);
    check(wait([&]{return a.status().index==2;}),"shuffle advances from current song");
    a.sync(true,true,.2f);
    SDL_Delay(100);
    const auto suspended=a.status().elapsed;
    SDL_Delay(120);
    check(a.status().elapsed==suspended,"launcher suspension");
    check(press(SDL_SCANCODE_MUTE) && a.muted(),"mute on");
    a.sync(false,false,1);
    check(!a.active() && !a.muted(),"leave race clears local mute");
    SDL_Delay(100);
    a.sync(true,false,1);
    check(wait([&]{return a.active() && a.status().index==1;}),"next race");
    a.close();
    b.close();
    using app::MusicLoop;
    using app::MusicLoops;
    MusicLoop part;
    part.press(300);
    check(part.placed && !part.on(),"first press: A");
    part.press(400);
    check(!part.on(),"too near A: nothing");
    part.press(900);
    check(part.on() && part.a==300 && part.b==900,"second press: B");
    part.move_a(2000);
    check(part.a==400,"A stays before B");
    part.move_b(0);
    check(part.b==900,"B stays after A");
    part.press(700);
    check(part==MusicLoop{},"third press: neither");
    part.press(900), part.press(300);
    check(part.on() && part.a==300 && part.b==900,"B placed before A");
    MusicLoops parts;
    check(app::read_loop(app::write_loop("a,b=c.mp3",part),parts) && parts["a,b=c.mp3"]==part,"settings line");
    for (const char *bad : {"","1,2","300,900,","900,300,x.wav","x,900,x.wav"}) check(!app::read_loop(bad,parts),"bad settings line");
    {   // 1 s songs: without its part repeating, each would give way to the next
        FolderPlayer c;
        c.configure(true,path(root));
        c.loops({{path(fs::path(u8"01 - Été.wav")),part}});
        c.sync(true,false,.5f);
        check(wait([&]{return c.active();}),"song with a part");
        const auto id=c.status().playback_id;
        bool inside=true, went_back=false;
        double last=0;
        for (int i=0;i<250;++i) {
            SDL_Delay(10);
            const double t=c.status().elapsed;
            inside&=t<=.901;
            if (t<last-.1) { went_back=true; inside&=t>=.299; }
            last=t;
        }
        check(c.status().playback_id==id && c.status().index==1 && inside && went_back,"from A to B, again and again");
        c.loops({});
        check(wait([&]{return c.status().index==2;}),"goes on once A-B is erased");
    }
    {
        app::MusicPreview p;
        p.open(path(root));
        check(wait([&]{return p.view().drawn;}),"song drawn");
        auto v=p.view();
        check(v.names && v.names->size()==2 && std::abs(v.duration-1)<.001 && v.peaks && v.peaks->size()==20 &&
              v.peaks->front()>0 && !v.playing && v.position==0,"its drawing");
        p.set(part,.5f);
        p.seek(.7);
        check(wait([&]{return std::abs(p.view().position-.7)<.001;}) && !p.view().playing,"goes there without playing");
        p.play(true);
        SDL_Delay(1500);
        v=p.view();
        check(v.playing && v.position>=.299 && v.position<=.901,"plays the part");
        p.set({},.5f);
        check(wait([&]{return !p.view().playing;}) && p.view().position==0,"back to the start at the end");
        p.select(1);
        check(wait([&]{return p.view().selected==1 && p.view().drawn;}),"another song");
    }
    fs::remove_all(root);
    SDL_Quit();
    return errors != 0;
}
