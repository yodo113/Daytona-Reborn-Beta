#pragma once
#include "app/music_display.h"
#include <SDL3/SDL_stdinc.h>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string_view>

namespace app::music_display {

// Loaded into this ImGui context only. Do not ship copies of system fonts.
inline void add_marker_font() {
    auto load = [](const std::string &file) {
        if (!std::ifstream(file,std::ios::binary)) return false;
        ImFontConfig cfg;
        std::snprintf(cfg.Name,sizeof cfg.Name,"Cassette lettering");
        return ImGui::GetIO().Fonts->AddFontFromFileTTF(file.c_str(),0.f,&cfg)!=nullptr;
    };
#ifdef _WIN32
    if (const char *windows=std::getenv("WINDIR")) {
        const auto folder=std::string(windows)+"/Fonts/";
        if (!load(folder+"Inkfree.ttf")) load(folder+"segoeprb.ttf");
    }
#elif defined(__APPLE__)
    load("/System/Library/Fonts/Supplemental/Marker Felt.ttc");
#else
    load("/usr/share/fonts/truetype/comic-neue/ComicNeue-Bold.ttf");
#endif
}

inline ImFont *label_font(const std::string &title) {
    for (auto *font : ImGui::GetIO().Fonts->Fonts) {
        if (std::strcmp(font->GetDebugName(),"Cassette lettering")!=0) continue;
        const char *p=title.c_str();
        while (*p) {
            const Uint32 cp=SDL_StepUTF8(&p,nullptr);
            if (cp>IM_UNICODE_CODEPOINT_MAX || !font->IsGlyphInFont(ImWchar(cp)))
                return ImGui::GetFont();
        }
        return font;
    }
    return ImGui::GetFont();
}

struct TapeReel { float radius, angle; };
inline TapeReel reel(const FolderPlayer::Status &song, bool supply) {
    // Equal tape area leaves the left reel and arrives on the right. Integrate
    // v/r(t) analytically, so a pause, track change or dropped frame never
    // needs a separate animation clock.
    constexpr double core=17., full=37., speed=94.;
    const double part=fraction(song);
    const double r=std::sqrt(core*core+(full*full-core*core)*(supply ? 1.-part : part));
    const double angle=-2.*speed*song.elapsed/((supply ? full : core)+r);
    return {float(r),float(std::fmod(angle,6.28318530718))};
}

struct Label {
    std::string_view first, second;
    float size;
};
inline Label inscription(ImFont *font, const std::string &title, float scale, double elapsed,
                         size_t artist_bytes=0) {
    constexpr float width=195.f;
    if (artist_bytes && artist_bytes+3<title.size()) {
        const std::string_view label=title;
        const auto artist=label.substr(0,artist_bytes), track=label.substr(artist_bytes+3);
        auto length=[&](std::string_view row) {
            return font->CalcTextSizeA(16.f*scale,FLT_MAX,0,row.data(),row.data()+row.size()).x;
        };
        const float longest=std::max(length(artist),length(track));
        if (longest<=width*scale*1.12f)
            return {artist,track,16.f*scale*std::min(1.f,width*scale/std::max(1.f,longest))};
    }
    const float heading=24.f*scale;
    const float length=font->CalcTextSizeA(heading,FLT_MAX,0,title.c_str()).x;
    if (length<=width*scale*1.3f)
        return {title,{},heading*std::min(1.f,width*scale/std::max(1.f,length))};
    // Wrap on words or UTF-8 character boundaries. Extra pages turn only
    // for unusually long labels, and use the same paused playhead.
    const float size=16.f*scale;
    const char *begin=title.c_str(), *end=begin+title.size();
    auto line=[&](const char *&p) {
        const char *start=p;
        if (p<end) {
            p=font->CalcWordWrapPosition(size,p,end,width*scale);
            if (p==start) SDL_StepUTF8(&p,nullptr);
        }
        const char *last=p;
        while (last>start && last[-1]==' ') --last;
        while (p<end && *p==' ') ++p;
        return std::string_view(start,size_t(last-start));
    };
    const char *p=begin;
    int pages=0;
    while (p<end) { line(p); line(p); ++pages; }
    p=begin;
    for (int i=0; i<int(elapsed/5)%std::max(1,pages); ++i) { line(p); line(p); }
    return {line(p),line(p),size};
}

inline void write_label(const Face &f, const FolderPlayer::Status &song) {
    const auto &caption=song.cassette_label.empty() ? song.title : song.cassette_label;
    auto *font=label_font(caption);
    const auto label=inscription(font,caption,f.s,song.elapsed,song.artist_bytes);
    f.d->PushClipRect(f.p(44,12),f.p(249,49),true);
    auto write=[&](std::string_view row,float y) {
        if (row.empty()) return;
        const char *end=row.data()+row.size();
        const float width=font->CalcTextSizeA(label.size,FLT_MAX,0,row.data(),end).x;
        const ImVec2 origin=f.p(146.5f-width/(2*f.s),y-label.size/(2*f.s));
        // A broad dark nib and a slight uphill slant on the paper only.
        const int strokes=(font!=ImGui::GetFont() && label.size>=14.f) ? 2 : 1;
        const float slant=label.second.empty() ? .024f : .012f;
        const float mid=f.p(146.5f,0).x;
        for (int pass=0; pass<strokes; ++pass) {
            const int start=f.d->VtxBuffer.Size;
            f.d->AddText(font,label.size,origin,IM_COL32(22,31,65,255),row.data(),end);
            for (int i=start; i<f.d->VtxBuffer.Size; ++i) {
                auto &v=f.d->VtxBuffer[i].pos;
                v.y-=slant*(v.x-mid);
                v.x+=pass*label.size*.037f;
            }
        }
    };
    write(label.first,label.second.empty()?29.f:21.f);
    write(label.second,37.f);
    f.d->PopClipRect();
}

inline void cassette(const Face &f, const FolderPlayer::Status &song,float volume,bool selected) {
    const auto black=IM_COL32(6,9,13,255), carbon=IM_COL32(33,37,44,255);
    const auto ivory=IM_COL32(250,239,208,255), silver=IM_COL32(158,168,172,255);
    const auto orange=IM_COL32(255,124,44,255), red=IM_COL32(215,57,42,255);
    auto circle=[&](float x,float y,float r,ImU32 c) {
        f.d->AddCircleFilled(f.p(x,y),r*f.s,c);
    };
    auto line=[&](float x,float y,float u,float v,ImU32 c,float t=1.f) {
        f.d->AddLine(f.p(x,y),f.p(u,v),c,t*f.s);
    };
    // Moulded shell, ribbed edges and cream paper label.
    f.fill(0,0,266,154,black,9);
    f.fill(2,2,262,149,IM_COL32(86,90,96,255),7);
    f.fill(3,4,260,146,carbon,6);
    for (int i=0; i<34; ++i) for (float x : {4.f,254.f})
        f.fill(x,16+3.f*i,8,1,IM_COL32(68,73,84,255));
    f.fill(12,9,242,115,black,6);
    f.fill(14,11,238,111,ivory,4);
    f.fill(17,16,26,26,carbon,3);
    f.play_mode(19,20,22,ivory,song.mode);
    line(46,46,246,46,IM_COL32(167,150,120,255));
    write_label(f,song);
    // Three continuous printed stripes, interrupted by the tape window.
    f.fill(14,50,238,53,carbon);
    constexpr ImU32 stripes[][3] = {
        {IM_COL32(255,194,60,255),IM_COL32(255,124,44,255),IM_COL32(215,57,42,255)},
        {IM_COL32(114,227,202,255),IM_COL32(26,159,188,255),IM_COL32(44,92,157,255)},
        {IM_COL32(255,157,161,255),IM_COL32(223,66,121,255),IM_COL32(121,60,144,255)}
    };
    const auto &colors=stripes[(std::max(1,song.index)-1)%IM_ARRAYSIZE(stripes)];
    for (int i=0; i<3; ++i) f.fill(14,55.f+11*i,238,11,colors[i]);
    f.text(20,89,11,ivory,"RUA");
    f.text(229,89,11,ivory,"90");
    f.fill(44,50,178,54,IM_COL32(99,100,94,255),26);
    f.fill(45,50,176,53,black,26);
    f.fill(48,53,170,47,IM_COL32(100,113,118,255),23);
    // The tape packs sit behind the aperture, independently of the hubs.
    f.d->PushClipRect(f.p(74,54),f.p(192,99),true);
    for (bool left : {true,false}) {
        const auto roll=reel(song,left);
        const float x=left ? 74.f : 192.f;
        circle(x,76.5f,roll.radius,IM_COL32(45,27,23,255));
        circle(x,76.5f,roll.radius-1.5f,IM_COL32(21,17,20,255));
        f.d->AddCircle(f.p(x,76.5f),(roll.radius-3)*f.s,IM_COL32(65,49,46,255));
    }
    f.d->PopClipRect();
    for (int i=-6;i<=6;++i) {
        const float h=i%3 ? 2.f : 5.f;
        line(133+5.f*i,76-h,133+5.f*i,76+h,ivory);
    }
    for (bool left : {true,false}) {
        const auto roll=reel(song,left);
        const float x=left ? 74.f : 192.f, y=76.5f;
        circle(x,y,22,black);
        circle(x,y,17,IM_COL32(161,149,124,255));
        circle(x,y,15.5f,ivory);
        circle(x,y,11.5f,black);
        for (int i=0; i<6; ++i) {
            const float a=roll.angle+i*1.04719755f;
            const float dx=std::cos(a), dy=std::sin(a);
            line(x+8*dx,y+8*dy,x+13*dx,y+13*dy,ivory,3.6f);
            if (!i) circle(x+13.6f*dx,y+13.6f*dy,2.1f,red);
        }
        circle(x,y,4,IM_COL32(36,41,48,255));
        circle(x,y,2,black);
    }
    // Playback and track information remains on the lower label.
    f.transport(23,107,red,song.paused);
    char info[64];
    std::snprintf(info,sizeof info,"%02d/%02d   %02d:%02d   %s %d",song.index,song.count,
                  int(song.elapsed)/60,int(song.elapsed)%60,TX("VOL"),int(100*volume+.5f));
    f.d->PushClipRect(f.p(37,104),f.p(248,122),true);
    f.text(39,105,15,carbon,info);
    f.d->PopClipRect();
    f.d->AddQuadFilled(f.p(54,126),f.p(212,126),f.p(224,153),f.p(42,153),black);
    f.d->AddQuadFilled(f.p(55,128),f.p(211,128),f.p(221,153),f.p(45,153),IM_COL32(53,56,64,255));
    line(56,128,210,128,silver);
    for (float x : {64.f,202.f}) { circle(x,142,6,silver);circle(x,142,5,black); }
    for (float x : {87.f,169.f}) f.fill(x,135,10,8,black,3);
    auto screw=[&](float x,float y) {
        circle(x,y,4.4f,black);
        circle(x,y,3.1f,silver);
        line(x-2,y+1,x+2,y-1,carbon);
        line(x-1,y-2,x+1,y+2,carbon);
    };
    for (float x : {9.f,257.f}) { screw(x,9);screw(x,144); }
    screw(133,137);
    f.fill(104,146,58,2,black);
    f.fill(104,146,58*fraction(song),2,orange);
    if (selected) f.d->AddRect(f.p(0,0),f.p(266,154),orange,9*f.s,0,2*f.s);
}

} // namespace app::music_display
