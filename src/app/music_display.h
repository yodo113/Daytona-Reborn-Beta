#pragma once
#include "app/folder_player.h"
#include "app/music_panel.h"
#include "app/i18n.h"
#include "imgui.h"
#include <cmath>
#include <cfloat>
#include <cstdio>

namespace app::music_display {

// Pause to read the first word, then feed the next copy in behind the last
// one. Use the audio playhead so pausing and skipping also control the LCD.
inline float scroll(double elapsed, float length, float window) {
    if (length <= window) return 0;
    return float(std::max(0.,std::fmod(elapsed,1.35+(length+36.)/32.)-1.35)*32.);
}

inline float fraction(const FolderPlayer::Status &song) {
    return song.duration>0 ? std::clamp(float(song.elapsed/song.duration),0.f,1.f) : 0.f;
}

// Five columns of seven phosphor cells. Non-ASCII titles keep their original
// script in the launcher's own font rather than being transliterated.
inline const unsigned char *glyph(char c) {
    static constexpr unsigned char columns[][5] = {
        {62,65,65,65,62},{0,66,127,64,0},{98,81,73,73,70},{34,65,73,73,54},
        {24,20,18,127,16},{39,69,69,69,57},{62,73,73,73,50},{1,113,9,5,3},
        {54,73,73,73,54},{38,73,73,73,62},
        {126,9,9,9,126},{127,73,73,73,54},{62,65,65,65,34},{127,65,65,65,62},
        {127,73,73,73,65},{127,9,9,9,1},{62,65,73,73,122},{127,8,8,8,127},
        {0,65,127,65,0},{32,64,65,63,1},{127,8,20,34,65},{127,64,64,64,64},
        {127,2,12,2,127},{127,4,8,16,127},{62,65,65,65,62},{127,9,9,9,6},
        {62,65,81,33,94},{127,9,25,41,70},{38,73,73,73,50},{1,1,127,1,1},
        {63,64,64,64,63},{31,32,64,32,31},{63,64,56,64,63},{99,20,8,20,99},
        {3,4,120,4,3},{97,81,73,69,67},
        {0,0,0,0,0},{8,8,8,8,8},{0,96,96,0,0},{0,54,54,0,0},
        {64,64,64,64,64},{32,16,8,4,2},{0,28,34,65,0},{0,65,34,28,0},
        {0,0,95,0,0},{0,0,3,0,0},{8,8,62,8,8}
    };
    if (c>='0' && c<='9') return columns[c-'0'];
    if (c>='A' && c<='Z') return columns[10+c-'A'];
    if (c>='a' && c<='z') return columns[10+c-'a'];
    constexpr char punctuation[] = " -.:_/()!'+";
    for (size_t i=0; i<sizeof(punctuation)-1; ++i)
        if (c==punctuation[i]) return columns[36+i];
    return nullptr;
}

struct Face {
    ImDrawList *d;
    ImVec2 start;
    float s;
    ImVec2 p(float x,float y) const { return {start.x+x*s,start.y+y*s}; }
    void fill(float x,float y,float w,float h,ImU32 col,float rounding=0) const {
        d->AddRectFilled(p(x,y),p(x+w,y+h),col,rounding*s);
    }
    void text(float x,float y,float size,ImU32 col,const char *label) const {
        if (size * s > 0) d->AddText(ImGui::GetFont(),size*s,p(x,y),col,label);
    }
    void title(const FolderPlayer::Status &song,float x,float y,float room,ImU32 ink,bool lcd) const {
        const auto &name = song.title;
        const bool dots = lcd && s>=.8f && std::all_of(name.begin(),name.end(),glyph);
        const float step=2.25f, height=20.f;
        const float length = dots ? float(name.size())*6*step :
            ImGui::GetFont()->CalcTextSizeA(height*s,FLT_MAX,0,name.c_str()).x/s;
        // Keep each dot's raster footprint stable throughout the crawl.
        const float offset = std::round(scroll(song.elapsed,length,room)*s)/s;
        d->PushClipRect(p(x,y-2),p(x+room,y+22),true);
        for (float left=x-offset; left<x+room; left+=length+36) {
            if (dots) {
                const int first = std::max(0,int((x-left)/(6*step)));
                for (int j=first; j<int(name.size()) && left+6*step*j<x+room; ++j) {
                    const auto *g = glyph(name[j]);
                    for (int c=0; c<5; ++c) for (int r=0; r<7; ++r) {
                        if (!(g[c] & (1<<r))) continue;
                        const float dx=left+(6*j+c)*step, dy=y+2+r*2.55f;
                        const auto dot=p(dx,dy);
                        const float u=std::round(dot.x), v=std::round(dot.y);
                        const float w=std::max(1.f,std::round((step-.25f)*s)), h=std::max(1.f,std::round(2.16f*s));
                        d->AddRectFilled({u-s,v-s},{u+w+s,v+h+s},(ink&0xffffff)|IM_COL32(0,0,0,36));
                        d->AddRectFilled({u,v},{u+w,v+h},ink);
                    }
                }
            } else {
                text(left,y,height,ink,name.c_str());
            }
            if (length<=room) break;
        }
        d->PopClipRect();
    }
    // The same repeat / repeat-one / shuffle glyph at any HUD scale.
    void play_mode(float x,float y,float width,ImU32 ink,MusicMode mode) const {
        const float k=width/24.f;
        auto at=[&](float u,float v) { return p(x+u*k,y+v*k); };
        auto line=[&](float a,float b,float c,float e) {
            d->AddLine(at(a,b),at(c,e),ink,std::max(1.f,2.f*k*s));
        };
        auto arrow=[&](float u,float v,float dir) {
            d->AddTriangleFilled(at(u,v),at(u-dir*5,v-3.5f),at(u-dir*5,v+3.5f),ink);
        };
        if (mode==MusicMode::Shuffle) {
            for (float v : {4.f,16.f}) {
                line(1,v,6,v); line(6,v,17,20-v); line(17,v,20,v);
                arrow(24,v,1);
            }
        } else {
            line(2,11,2,6); line(2,6,5,3); line(5,3,17,3); arrow(21,3,1);
            line(22,9,22,14); line(22,14,19,17); line(19,17,7,17); arrow(3,17,-1);
            if (mode==MusicMode::One) {
                line(9,9,12,6); line(12,6,12,14); line(9,14,15,14);
            }
        }
    }
    void transport(float x,float y,ImU32 col,bool paused) const {
        if (paused) {
            fill(x,y,3,11,col); fill(x+6,y,3,11,col);
        } else d->AddTriangleFilled(p(x,y),p(x+9,y+5.5f),p(x,y+11),col);
    }
    void radio(const FolderPlayer::Status &song,float volume,bool amber,bool selected) const {
        const auto light=amber ? IM_COL32(255,195,79,255) : IM_COL32(186,255,128,255);
        const auto accent=amber ? IM_COL32(255,150,37,255) : IM_COL32(118,237,122,255);
        const auto glass=amber ? IM_COL32(47,23,8,255) : IM_COL32(9,37,29,255);
        const auto dim=amber ? IM_COL32(91,51,19,255) : IM_COL32(28,72,47,255);
        const auto black=IM_COL32(5,8,12,255), steel=IM_COL32(163,175,184,255);
        fill(0,0,356,92,black,7);
        fill(2,2,352,88,IM_COL32(38,42,49,255),5);
        fill(3,3,350,2,IM_COL32(95,104,114,255),1);
        fill(3,85,350,4,IM_COL32(19,22,28,255),1);
        // Metal volume dial. Both the needle and the illuminated scale
        // follow the actual music setting, independently of the engine.
        const auto center=p(35,45);
        auto polar=[&](float level,float r) {
            const float a=2.34f+4.75f*level;
            return p(35+r*std::cos(a),45+r*std::sin(a));
        };
        for (int i=0; i<=24; ++i) {
            float t=i/24.f;
            d->AddLine(polar(t,24),polar(t,i%6==0 ? 28.f : 26.f),t<=volume ? accent : steel,1.25f*s);
        }
        d->AddCircleFilled(center,22*s,black);
        d->AddCircleFilled(center,20*s,steel);
        d->AddCircleFilled(p(35,46),19*s,IM_COL32(53,59,66,255));
        d->AddCircleFilled(center,16*s,IM_COL32(21,25,32,255));
        d->AddCircle(center,14*s,IM_COL32(80,88,96,255));
        d->AddLine(polar(volume,10),polar(volume,18),light,2.5f*s);
        char buf[48];
        std::snprintf(buf,sizeof buf,"%s %02d",TX("VOL"),int(100*volume+.5f));
        text(10,72,12,steel,buf);
        // Inset tinted glass and two rows with separate clipping.
        fill(66,8,283,61,IM_COL32(100,105,109,255),4);
        fill(66,7,283,61,black,4);
        fill(70,11,275,53,glass,2);
        fill(73,12,268,1,dim);
        title(song,77,15,174,light,true);
        fill(77,39,175,1,dim);
        transport(78,46,light,song.paused);
        std::snprintf(buf,sizeof buf,"%02d/%02d  %02d:%02d",song.index,song.count,int(song.elapsed)/60,int(song.elapsed)%60);
        d->PushClipRect(p(92,42),p(225,63),true);
        text(94,44,16,accent,buf);
        d->PopClipRect();
        play_mode(229,43,21,light,song.mode);
        fill(256,16,1,43,dim);
        for (size_t i=0; i<song.levels.size(); ++i) {
            const int bars=int(11*song.levels[i]+.5f);
            const float bx=262+6.5f*i;
            if (bars) fill(bx-1,58-3.85f*bars,7,3.85f*bars+2,(light&0xffffff)|IM_COL32(0,0,0,27));
            for (int j=0; j<11; ++j)
                fill(bx,56-3.85f*j,5,2.8f,j>=bars ? dim : j==bars-1 ? light : accent);
        }
        // Six ridged preset keys and a separate seek strip.
        for (int i=0; i<6; ++i) {
            const float x=66+28.f*i;
            fill(x,72,26,15,black,2);
            fill(x+1,73,24,11,IM_COL32(58,63,70,255),1);
            fill(x+2,73,22,1,IM_COL32(103,110,120,255));
            buf[0]=char('1'+i); buf[1]=0;
            text(x+10,73,10,song.index==i+1 ? light : steel,buf);
        }
        fill(240,74,108,9,black,2);
        fill(243,77,102,3,dim);
        fill(243,77,102*fraction(song),3,accent);
        if (selected) d->AddRect(p(0,0),p(356,92),light,7*s,0,2*s);
    }
    void modern(const FolderPlayer::Status &song,float volume,bool selected) const {
        const auto cyan=IM_COL32(74,246,234,255), lilac=IM_COL32(192,161,255,255);
        fill(0,0,316,76,IM_COL32(15,15,35,239),12);
        fill(10,10,56,56,IM_COL32(43,39,81,255),9);
        for (size_t i=0; i<song.levels.size(); ++i) {
            const float h=2+40*song.levels[i];
            fill(15+4.f*i,38-h*.5f,2.75f,h,i<6 ? cyan : lilac,1);
        }
        title(song,78,10,226,IM_COL32_WHITE,false);
        transport(79,39,cyan,song.paused);
        char buf[70];
        std::snprintf(buf,sizeof buf,"%02d/%02d  %d:%02d  %s %d%%",song.index,song.count,
                      int(song.elapsed)/60,int(song.elapsed)%60,TX("VOL"),int(100*volume+.5f));
        d->PushClipRect(p(93,34),p(279,57),true);
        text(96,37,15,cyan,buf);
        d->PopClipRect();
        play_mode(282,36,21,lilac,song.mode);
        fill(78,60,226,4,IM_COL32(76,71,110,255),2);
        fill(78,60,226*fraction(song),4,lilac,2);
        if (selected) d->AddRect(p(0,0),p(316,76),cyan,12*s,0,2*s);
    }
};
} // namespace app::music_display
