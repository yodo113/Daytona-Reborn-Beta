#pragma once
#include "app/music_cassette.h"
#include "app/clear_cassette.h"
#include <random>

namespace app::music_display {

// This bag belongs to the local player, independent of the arcade RNG.
// Consume a model only when the incoming tape replaces the old sticker.
class TapeShuffle {
    using Skin = MusicPanel::Skin;
    std::minstd_rand random;
    std::array<Skin,3> bag{Skin::Gold,Skin::Silver,Skin::Cassette};
    size_t next = bag.size();
    Skin current = Skin::Compact;
    uint64_t last_id = 0;
public:
    explicit TapeShuffle(uint64_t seed) : random(static_cast<std::minstd_rand::result_type>(seed)) {}
    Skin pick(uint64_t playback_id) {
        if (current!=Skin::Compact && playback_id==last_id) return current;
        if (next==bag.size()) {
            std::shuffle(bag.begin(),bag.end(),random);
            if (bag.front()==current)
                std::swap(bag.front(),bag[std::uniform_int_distribution<int>(1,2)(random)]);
            next=0;
        }
        last_id=playback_id;
        current=bag[next++];
        return current;
    }
};

// One reversible travel coordinate, measured in seconds. The tray first
// rises into the HUD, then the tape slides in, then the smoked lid closes.
struct CassetteDeck {
    static constexpr double empty=.32, seated=.75, closed=1.14, hold=5.;
    double travel=0, last=0, hide_after=0, raw_elapsed=0;
    bool started=false, wake=false;
    float volume=0;
    FolderPlayer::Status shown;

    bool update(double now, const FolderPlayer::Status &song, float gain, bool automatic) {
        // Wall time drives the mechanism even when the audio clock is stopped.
        const double dt=started ? std::clamp(now-last,0.,.10) : 0.;
        last=now;
        const bool exchange=started && (song.playback_id!=shown.playback_id || song.index!=shown.index ||
                                        song.title!=shown.title || song.elapsed+.02<raw_elapsed);
        if (exchange && travel>empty) {
            // Retain the old sticker until it has physically cleared the slot.
            // Further skips simply replace the pending track.
            travel=std::max(empty,travel-1.55*dt);
            // Expose the empty stop for one frame even on fast changes.
            // The next insertion must cross it from below or exactly on it.
            return true;
        }
        if (!started || exchange || wake || gain!=volume || song.paused!=shown.paused)
            hide_after=now+(closed-travel)+hold;
        // The stream consumes blocks of samples. Integrate at presentation
        // time and gently correct the speed against the audio clock. Cap
        // extrapolation if the device stalls. Only this HUD copy is filtered.
        double position=song.elapsed;
        if (started && !exchange && std::abs(song.elapsed-shown.elapsed)<.25) {
            position=shown.elapsed;
            if (!song.paused) {
                const double error=song.elapsed-(position+dt);
                const double step=dt*(1.+std::clamp(2.*error,-.08,.08));
                position=std::max(position,std::min(position+step,song.elapsed+.075));
                if (song.duration>0) position=std::min(position,song.duration);
            }
        }
        wake=false;
        started=true;
        raw_elapsed=song.elapsed;
        shown=song;
        shown.elapsed=position;
        volume=gain;
        if (automatic && now>=hide_after) travel=std::max(0.,travel-dt);
        else {
            if (travel<closed) hide_after=now+(closed-travel)+hold;
            travel=std::min(closed,travel+dt);
        }
        return travel>0;
    }
    static float ramp(double position,double a,double b) {
        const float u=float(std::clamp((position-a)/(b-a),0.,1.));
        return u*u*(3.f-2.f*u);
    }
    static double demo(double time) {
        const double period=2*closed+hold;
        const double t=std::fmod(time+closed,period);
        return std::min({closed,t,period-t});
    }
};

// A rigid glass door hinged along its upper edge. Project the frame, the
// inset window and its reflections from the same local plane. The moving
// edge is closer to the driver as the hinge opens.
inline void glass_lid(const Face &f,float shut) {
    const float angle=(1.f-shut)*1.442f;
    const float c=std::cos(angle), sn=std::sin(angle);
    auto project=[&](float x,float y) {
        const float perspective=1.f/(1.f-y*sn/920.f);
        return f.p(133+(x-133)*perspective,4+y*c*perspective);
    };
    auto strip=[&](float x0,float y0,float x1,float y1,ImU32 color) {
        f.d->AddQuadFilled(project(x0,y0),project(x1,y0),project(x1,y1),project(x0,y1),color);
    };
    // Soft shadow under the lip and a narrow reveal on the edge of the glass.
    const float bottom=146;
    auto a=project(5,bottom), b=project(261,bottom);
    f.d->AddRectFilled(a,{b.x,b.y+(3.f+7.f*sn)*f.s},IM_COL32(0,0,0,92));
    strip(6,0,260,bottom,IM_COL32(25,65,82,24));
    const float light=sn*.6f;
    auto gleam=[&](float x,float width,int alpha) {
        const float shift=sn*65.f;
        f.d->AddQuadFilled(project(x+shift,2),project(x+shift+width,2),
                           project(x+shift+width-53,144),project(x+shift-53,144),
                           IM_COL32(215,248,255,alpha+int(light*64)));
    };
    gleam(79,17,18);
    gleam(100,4,26);
    gleam(171,27,10);
    const auto rim=IM_COL32(57,67,76,255);
    strip(4,0,9,bottom,rim);
    strip(257,0,262,bottom,rim);
    strip(5,1,6,bottom,IM_COL32(162,181,191,225));
    strip(260,1,261,bottom,IM_COL32(142,166,176,205));
    strip(9,1,257,3,IM_COL32(171,193,199,175));
    strip(5,140,261,146,IM_COL32(40,48,57,255));
    strip(6,140,260,141,IM_COL32(190,212,215,230));
    f.d->AddRectFilled(a,{b.x,b.y+(1+3*sn)*f.s},IM_COL32(12,19,26,255));
    strip(108,139,158,146,IM_COL32(91,104,113,255));
    for (int i=0; i<3; ++i) strip(112,140+2*i,154,141+2*i,IM_COL32(26,33,41,255));
    for (float x : {18.f,215.f}) {
        f.fill(x,1,33,6,IM_COL32(11,15,19,255),2);
        f.fill(x+2,2,29,2,IM_COL32(166,181,188,255),1);
    }
}

inline void draw_deck(Face f,const FolderPlayer::Status &song,float volume,bool selected,double travel,MusicPanel::Skin skin) {
    if (travel<=0) return;
    const float raise=CassetteDeck::ramp(travel,0,CassetteDeck::empty);
    const float insert=CassetteDeck::ramp(travel,CassetteDeck::empty,CassetteDeck::seated);
    const float shut=CassetteDeck::ramp(travel,CassetteDeck::seated,CassetteDeck::closed);
    // Nothing, including the open door and the travelling cartridge, can
    // spill out of the player's movable rectangle or into the letterbox.
    f.d->PushClipRect(f.start,f.p(266,154),true);
    f.start.y+=154*(1-raise)*f.s;
    f.fill(0,0,266,154,IM_COL32(7,11,17,248),7);
    f.fill(2,2,262,150,IM_COL32(55,65,74,255),5);
    f.fill(6,5,254,145,IM_COL32(11,15,20,255),4);
    if (insert<1.f) {
        for (float x : {78.f,188.f}) {
            f.d->AddCircleFilled(f.p(x,76),19*f.s,IM_COL32(41,49,53,255));
            f.d->AddCircleFilled(f.p(x,76),13*f.s,IM_COL32(6,9,13,255));
            f.d->AddCircleFilled(f.p(x,76),6*f.s,IM_COL32(149,160,170,255));
            f.d->AddCircleFilled(f.p(x,76),3*f.s,IM_COL32(31,35,41,255));
        }
        for (float x : {10.f,249.f}) {
            f.fill(x,29,7,94,IM_COL32(73,81,88,255),2);
            f.fill(x+2,31,2,89,IM_COL32(24,28,36,255));
        }
        f.fill(109,124,48,9,IM_COL32(61,68,76,255),2);
    }
    if (insert>0.f) {
        f.d->PushClipRect(f.p(7,5),f.p(259,147),true);
        const Face tape{f.d,f.p(11,6+142*(1-insert)),f.s*244/266};
        if (skin==MusicPanel::Skin::Cassette) cassette(tape,song,volume,false);
        else clear_cassette(tape,song,volume,skin==MusicPanel::Skin::Gold);
        f.d->PopClipRect();
    }
    glass_lid(f,shut);
    f.fill(15,146,14,3,shut==1.f && !song.paused ? IM_COL32(87,244,178,255) : IM_COL32(255,158,60,255),1);
    if (selected) f.d->AddRect(f.p(0,0),f.p(266,154),IM_COL32(255,158,60,255),7*f.s,0,2*f.s);
    f.d->PopClipRect();
}
} // namespace app::music_display
