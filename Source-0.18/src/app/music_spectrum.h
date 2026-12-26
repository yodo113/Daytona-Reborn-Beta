#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace app {

using MusicLevels = std::array<float,12>;

// Worker-only, metering the source before gain without changing the samples.
// Store 60 readings/s for over a second: the playback queue plus one decode
// block is at most 406 ms at 8 kHz. The HUD reads the *played* time.
class MusicSpectrum {
    struct Band {
        float b = 0, a1 = 0, a2 = 0;
        float z1[2]{}, z2[2]{}, energy = 0;
    };
    struct Reading { uint64_t end = 0; MusicLevels bars{}; };
    std::array<Band,12> filters_{};
    std::array<Reading,64> history_{};
    size_t head_ = 0;
    uint64_t frame_ = 0;
    unsigned channels_, period_, remaining_;
    void snapshot() {
        auto &last = history_[head_];
        head_ = (head_+1) % history_.size();
        auto &next = history_[head_];
        next.end = frame_;
        for (size_t i=0; i<filters_.size(); ++i) {
            auto &band = filters_[i];
            const float power = band.energy / (period_ * channels_);
            band.energy = 0;
            const float db = 10.f * std::log10(std::max(1e-10f,power));
            // Give the common -40 to -20 dB range most of the LEDs, with
            // enough room on either side for quiet intros and stronger hits.
            const float level = std::clamp((db+54.f)/48.f,0.f,1.f);
            const float target = level*level*(3.f-2.f*level);
            // Fast attack, slower release, independent of the render framerate.
            const float prev = last.bars[i];
            next.bars[i] = prev + (target-prev)*(target>prev ? .89f : .24f);
        }
    }
public:
    MusicSpectrum(unsigned rate, unsigned channels)
        : channels_(std::clamp(channels,1u,2u)), period_(std::max(1u,rate/60)), remaining_(period_) {
        constexpr unsigned hz[] = {63,100,160,250,400,630,1000,1600,2500,4000,6300,10000};
        for (size_t i=0; i<filters_.size(); ++i) {
            if (2*hz[i]>=rate) continue;
            // Constant peak band-pass biquad, Q = 2.2.
            const float w = 6.283185307f * hz[i] / rate;
            const float alpha = std::sin(w)/4.4f;
            filters_[i] = {alpha/(1+alpha), -2*std::cos(w)/(1+alpha), (1-alpha)/(1+alpha)};
        }
    }
    void push(const float *pcm, unsigned frames) {
        while (frames) {
            const unsigned n = std::min(remaining_,frames);
            for (auto &band : filters_) {
                if (!band.b) continue;
                // Sum independent channel powers so wide stereo doesn't cancel.
                for (unsigned ch=0; ch<channels_; ++ch) {
                    float z1=band.z1[ch], z2=band.z2[ch], energy=0;
                    for (unsigned j=0; j<n; ++j) {
                        const float input = pcm[j*channels_+ch];
                        const float x = std::isfinite(input) ? std::clamp(input,-1.f,1.f)*band.b : 0.f;
                        const float y = x + z1;
                        z1 = z2-band.a1*y;
                        z2 = -x-band.a2*y;
                        energy += y*y;
                    }
                    band.energy += energy;
                    band.z1[ch] = std::abs(z1)<1e-20f ? 0.f : z1;
                    band.z2[ch] = std::abs(z2)<1e-20f ? 0.f : z2;
                }
            }
            remaining_ -= n;
            frame_ += n;
            pcm += n*channels_;
            frames -= n;
            if (!remaining_) {
                snapshot();
                remaining_ = period_;
            }
        }
    }
    MusicLevels at(uint64_t played) const {
        for (size_t j=0; j<history_.size(); ++j) {
            const auto &r = history_[(head_+history_.size()-j)%history_.size()];
            if (r.end <= played) return r.bars;
        }
        return {};
    }
};
} // namespace app
