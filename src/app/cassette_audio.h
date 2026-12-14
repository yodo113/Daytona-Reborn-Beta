#pragma once
#include "app/cassette_deck.h"
#include <SDL3/SDL_audio.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace app::music_display {

// Hit a detent once on the appropriate edge, including when a render frame
// spans the exact contact point. The editor has no playback path.
enum class TapeCue { None, Insert, Latch, Eject };
inline TapeCue tape_cue(double from, double to) {
    if (from<=CassetteDeck::empty && to>CassetteDeck::empty) return TapeCue::Insert;
    if (from<CassetteDeck::closed && to>=CassetteDeck::closed) return TapeCue::Latch;
    if (from>=CassetteDeck::seated && to<CassetteDeck::seated) return TapeCue::Eject;
    return TapeCue::None;
}

// Original mono Foley, generated once on first use. Damped modes model the
// plastic case and steel catch. Filtered noise supplies the rail texture.
struct TapeSounds {
    static constexpr int rate=44100;
    using Clip=std::vector<float>;
    Clip insert=Clip(rate*49/100), latch=Clip(rate*13/100), eject=Clip(rate*26/100);

    TapeSounds() {
        uint32_t seed=0xc153d941u;
        auto noise=[&] {
            seed=seed*1664525u+1013904223u;
            return float(seed>>8)/8388608.f-1.f;
        };
        constexpr float tau=6.283185307f;
        auto knock=[&](Clip &clip,float start,float gain,float pitch) {
            const int first=int(start*rate);
            float prev=0;
            for (int i=first; i<int(clip.size()) && i<first+rate/12; ++i) {
                const float t=float(i-first)/rate;
                const float x=t*pitch;
                const float n=noise();
                const float transient=(n+.48f*prev)*std::exp(-t*520.f);
                prev=n;
                const float body=.51f*std::sin(tau*284*x)*std::exp(-t*94.f)
                                +.35f*std::sin(tau*781*x)*std::exp(-t*152.f)
                                +.28f*std::sin(tau*2093*x)*std::exp(-t*224.f)
                                +.16f*std::sin(tau*3927*x)*std::exp(-t*138.f);
                clip[i]+=gain*(body+.76f*transient);
            }
        };
        auto rail=[&](Clip &clip,float start,float seconds,float gain) {
            float fast=0, slow=0, grit=0;
            const int first=int(start*rate), count=int(seconds*rate);
            for (int i=0; i<count; ++i) {
                const float u=float(i)/count;
                const float speed=4*u*(1-u);
                const float n=noise();
                fast+=(.22f+.32f*speed)*(n-fast);
                slow+=.093f*(n-slow);
                grit+=.006f*(noise()-grit);
                const float ribs=std::sin(tau*23*(u*u*(3-2*u)));
                clip[first+i]+=gain*speed*(1.f+.24f*ribs+3.f*grit)*(fast-slow);
            }
        };
        knock(insert,0,.19f,1.17f);
        rail(insert,.009f,.383f,.118f);
        knock(insert,.078f,.11f,1.52f);
        knock(insert,.344f,.15f,.88f);
        knock(insert,.392f,.37f,.78f);
        knock(insert,.409f,.17f,1.21f);
        // The pawl hits first, then the lid seats against the stop.
        knock(latch,0,.35f,1.76f);
        knock(latch,.016f,.46f,.96f);
        knock(latch,.043f,.088f,1.50f);
        // The eject spring releases abruptly. Keep the tail shorter than
        // the fastest possible exchange so a new insertion cannot queue up.
        knock(eject,0,.38f,1.38f);
        knock(eject,.024f,.25f,.76f);
        rail(eject,.016f,.187f,.155f);
        knock(eject,.162f,.17f,1.14f);
        knock(eject,.191f,.285f,.86f);
        for (size_t i=0; i<eject.size(); ++i) {
            const float t=float(i)/rate;
            eject[i]+=.08f*std::sin(tau*t*(1380-1450*t))*std::exp(-t*31.f);
        }
        auto trim=[](Clip &clip,float peak) {
            float high=0;
            for (float x : clip) high=std::max(high,std::abs(x));
            for (float &x : clip) x*=peak/std::max(.001f,high);
        };
        trim(insert,.49f);
        trim(latch,.73f);
        trim(eject,.51f);
    }
    const Clip &clip(TapeCue cue) const {
        return cue==TapeCue::Insert ? insert : cue==TapeCue::Latch ? latch : eject;
    }
};

// Separate from the playlist, master music gain, and board audio. SDL
// mixes this short-lived voice on the same physical output as the game.
class CassetteAudio {
    std::unique_ptr<SDL_AudioStream,decltype(&SDL_DestroyAudioStream)> stream_{nullptr,SDL_DestroyAudioStream};
    bool attempted_=false;
    float level_=0;
public:
    void close() {
        stream_.reset();
        attempted_=false;
        level_=0;
    }
    void sync(TapeCue cue,float gain) {
        gain=std::isfinite(gain) ? std::clamp(gain,0.f,1.f) : 0.f;
        if (gain==0) {
            if (stream_ && level_>0) {
                SDL_SetAudioStreamGain(stream_.get(),0.f);
                SDL_ClearAudioStream(stream_.get());
                level_=0;
            }
            return;
        }
        static const TapeSounds sounds;
        if (!attempted_) {
            attempted_=true;
            const SDL_AudioSpec spec{SDL_AUDIO_F32,1,TapeSounds::rate};
            stream_.reset(SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&spec,nullptr,nullptr));
            if (!stream_ || !SDL_ResumeAudioStreamDevice(stream_.get())) {
                SDL_Log("Cassette effects unavailable: %s",SDL_GetError());
                stream_.reset();
            }
        }
        if (!stream_) return;
        auto *s=stream_.get();
        if (level_!=gain) {
            if (!SDL_SetAudioStreamGain(s,gain)) return;
            level_=gain;
        }
        if (cue==TapeCue::None) return;
        const auto &clip=sounds.clip(cue);
        // A fast reversal replaces the previous sound instead of putting
        // the next contact behind the remainder of the old motion.
        if (!SDL_ClearAudioStream(s) ||
            !SDL_PutAudioStreamData(s,clip.data(),int(clip.size()*sizeof(float))) ||
            !SDL_FlushAudioStream(s))
            SDL_Log("Cassette effect skipped: %s",SDL_GetError());
    }
};
} // namespace app::music_display
