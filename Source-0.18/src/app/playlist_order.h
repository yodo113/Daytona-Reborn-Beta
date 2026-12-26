#pragma once
#include "app/music_mode.h"
#include <algorithm>
#include <cstdint>
#include <numeric>
#include <random>
#include <utility>
#include <vector>

namespace app {

// Local to the decoder. Stable file indices keep the track counter and
// manual selection independent of both the arcade RNG and cassette artwork.
class PlaylistOrder {
    std::minstd_rand rng_;
    std::vector<int> order_;
    int current_ = -1, cursor_ = 0;

    // Keep the adjacent passes so Previous can undo Next across a wrap.
    void extend(int count, bool previous) {
        std::vector<int> pass(count);
        std::iota(pass.begin(),pass.end(),0);
        std::shuffle(pass.begin(),pass.end(),rng_);
        if (order_.empty()) {
            if (current_>=0 && current_<count) std::swap(pass.front(),*std::find(pass.begin(),pass.end(),current_));
            order_=std::move(pass);
            cursor_=0;
            return;
        }
        const int edge=previous ? count-1 : 0;
        if (count>1 && pass[edge]==(previous ? order_.front() : order_.back())) {
            const int other=std::uniform_int_distribution<int>(1,count-1)(rng_);
            std::swap(pass[edge],pass[previous ? edge-other : other]);
        }
        if (previous) {
            order_.insert(order_.begin(),pass.begin(),pass.end());
            cursor_+=count;
            if (order_.size()>3*pass.size()) order_.resize(3*pass.size());
        } else {
            order_.insert(order_.end(),pass.begin(),pass.end());
            if (order_.size()>3*pass.size()) {
                order_.erase(order_.begin(),order_.begin()+count);
                cursor_-=count;
            }
        }
    }
public:
    explicit PlaylistOrder(uint64_t seed) : rng_(static_cast<std::minstd_rand::result_type>(seed)) {}
    void reset(int first=-1) {
        current_=first;
        order_.clear();
    }

    // Called only on opening a track, never just because the mode changed.
    int pick(int count, MusicMode mode, int skip, bool finished) {
        if (count<=0) { reset(); return -1; }
        if (!skip && finished && mode!=MusicMode::One) skip=1;
        if (mode!=MusicMode::Shuffle) {
            order_.clear();
            current_=(std::max(0,current_)+skip%count+count)%count;
        } else {
            if (order_.empty()) extend(count,false);
            while (skip!=0) {
                const int step=skip>0 ? 1 : -1;
                if (cursor_+step<0 || cursor_+step>=int(order_.size())) extend(count,step<0);
                cursor_+=step;
                skip-=step;
            }
            current_=order_[cursor_];
        }
        return current_;
    }
};
} // namespace app
