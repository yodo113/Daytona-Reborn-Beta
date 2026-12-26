#pragma once
#include "app/music_cassette.h"

namespace app::music_display {

inline void metal_spool(const Face &f,float x,TapeReel roll,bool gold) {
    auto *d=f.d;
    const auto centre=f.p(x,80);
    const auto dark=IM_COL32(13,15,19,255), white=IM_COL32(246,250,254,246);
    auto circle=[&](float r,ImU32 col) { d->AddCircleFilled(centre,r*f.s,col); };
    auto point=[&](float a,float r) { return f.p(x+r*std::cos(a),80+r*std::sin(a)); };
    circle(50,dark);
    circle(48,gold ? IM_COL32(149,94,29,255) : IM_COL32(113,127,136,255));
    // Brushed metal catches stationary light while the cut-outs rotate.
    auto metal=[&](float t) {
        t=std::clamp(t,0.f,1.f);
        if (gold) return IM_COL32(int(143+112*t),int(86+154*t),int(22+148*t*t),255);
        return IM_COL32(int(100+155*t),int(112+143*t),int(127+128*t),255);
    };
    constexpr int slices=56;
    const auto uv=ImGui::GetFontTexUvWhitePixel();
    auto shade=[&](float a) {
        return metal(.57f+.31f*std::cos(4*a-1)+.12f*std::sin(7*a)+.06f*std::cos(11*a+roll.angle));
    };
    d->PrimReserve(3*slices,3*slices);
    for (int i=0; i<slices; ++i) {
        const float a=6.283185307f*i/slices, b=6.283185307f*(i+1)/slices;
        d->PrimVtx(centre,uv,metal(.78f));
        d->PrimVtx(point(a,46.5f),uv,shade(a));
        d->PrimVtx(point(b,46.5f),uv,shade(b));
    }
    d->AddCircle(centre,46*f.s,IM_COL32(255,249,240,192),slices);
    d->AddCircle(centre,43.5f*f.s,IM_COL32(38,27,21,64),slices);
    for (int i=0; i<3; ++i) {
        const float a=roll.angle+i*2.0943951f;
        auto p=point(a-.34f,37), q=point(a+.34f,37), r=point(a+.30f,23), s=point(a-.30f,23);
        d->AddQuadFilled(p,q,r,s,IM_COL32(50,62,66,255));
        // The visible length of oxide behind the holes tracks the winding.
        const float radius=std::clamp(roll.radius,23.f,37.f);
        if (radius>23.f)
            d->AddQuadFilled(point(a-.34f,radius),point(a+.34f,radius),r,s,IM_COL32(32,21,20,255));
        d->AddLine(p,q,IM_COL32(37,32,25,232),1.6f*f.s);
        d->AddLine(r,s,white,1.3f*f.s);
        d->AddCircleFilled(point(a+1.0472f,21),1.4f*f.s,metal(.14f));
    }
    circle(17,metal(.18f));
    circle(15.5f,white);
    circle(14,IM_COL32(78,84,90,255));
    circle(12.5f,dark);
    for (int j=0; j<6; ++j) {
        const float a=roll.angle+j*1.04719755f;
        d->AddLine(point(a,9),point(a,13),IM_COL32(184,193,194,255),3.4f*f.s);
    }
    circle(5.5f,IM_COL32(63,69,75,255));
    circle(3,dark);
}

inline void clear_cassette(const Face &f,const FolderPlayer::Status &song,float volume,bool gold) {
    auto *d=f.d;
    const auto edge=IM_COL32(221,237,246,207), shadow=IM_COL32(12,19,28,227);
    f.fill(0,0,266,154,IM_COL32(144,171,187,106),7);
    d->AddRect(f.p(1,1),f.p(265,153),edge,7*f.s,0,1.6f*f.s);
    d->AddRect(f.p(4,4),f.p(262,150),IM_COL32(171,202,215,152),5*f.s);
    for (float x : {6.f,249.f}) {
        for (int i=0;i<27;++i) f.fill(x,24+3.f*i,11,1,IM_COL32(212,223,232,107));
        f.fill(x+3,108,5,17,IM_COL32(32,43,55,155),2);
        for (float y : {12.f,142.f}) {
            const auto pos=f.p(x+5.5f,y);
            d->AddCircleFilled(pos,6*f.s,shadow);
            d->AddCircleFilled(pos,4.5f*f.s,edge);
            d->AddCircleFilled(pos,2.5f*f.s,shadow);
        }
    }
    // Rollers and the exposed length of tape inside the clear housing.
    d->AddLine(f.p(32,131),f.p(234,131),IM_COL32(44,27,17,255),3*f.s);
    for (float x : {32.f,234.f}) {
        d->AddCircleFilled(f.p(x,125),7*f.s,shadow);
        d->AddCircleFilled(f.p(x,125),5*f.s,edge);
        d->AddCircleFilled(f.p(x,125),3*f.s,shadow);
    }
    metal_spool(f,74,reel(song,true),gold);
    metal_spool(f,192,reel(song,false),gold);
    for (float y : {52.f,109.f}) {
        d->AddCircle(f.p(133,y),5*f.s,edge);
        d->AddCircleFilled(f.p(133,y),3*f.s,shadow);
    }
    d->AddQuadFilled(f.p(56,3),f.p(68,3),f.p(25,150),f.p(13,150),IM_COL32(246,254,255,33));
    f.fill(41,4,184,31,IM_COL32(249,242,220,253),2);
    f.fill(42,32,182,1,IM_COL32(170,158,136,179));
    write_label({d,f.p(7,-6),f.s*.86f},song);
    f.fill(16,6,24,25,shadow,2);
    f.play_mode(18,10,20,IM_COL32_WHITE,song.mode);
    f.text(228,13,12,edge,"90");
    f.fill(27,133,212,18,shadow,4);
    f.transport(34,136,gold ? IM_COL32(255,194,65,255) : IM_COL32(138,228,244,255),song.paused);
    char info[64];
    std::snprintf(info,sizeof info,"%02d/%02d   %02d:%02d   %s %d",song.index,song.count,
                  int(song.elapsed)/60,int(song.elapsed)%60,TX("VOL"),int(100*volume+.5f));
    d->PushClipRect(f.p(48,133),f.p(237,151),true);
    f.text(50,134,15,IM_COL32_WHITE,info);
    d->PopClipRect();
}
} // namespace app::music_display
