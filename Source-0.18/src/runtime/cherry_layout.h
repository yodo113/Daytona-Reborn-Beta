#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace rt::cherries {
struct Point {float x{}, y{}, z{};};
inline Point operator+(Point a, Point b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
inline Point operator-(Point a, Point b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
inline Point operator*(Point a,float s){return {a.x*s,a.y*s,a.z*s};}
inline float dot(Point a,Point b){return a.x*b.x+a.y*b.y+a.z*b.z;}
struct Tree {
    Point foot;
    float height;
    Point inward{};
    float road_distance{};
    Point unshifted_foot{};
    float setback{};

    Point seed_foot() const { return setback > 0.f ? unshifted_foot : foot; }
};
inline constexpr Tree avenue[] = {
#include "cherry_avenue.inc"
};
inline constexpr float avenue_setbacks[] = {
#include "cherry_clearance.inc"
};
static_assert(std::size(avenue) == std::size(avenue_setbacks));
inline bool avenue_sector(uint32_t oba){
    switch(oba){
    case 0xa27001: case 0xa27de0: case 0xa29023: case 0xa291be:
    case 0xa2b8f2: case 0xa2fd32: case 0xa3391a: return true;
    default: return false;
    }
}
inline constexpr uint32_t sector=0xa291be;
inline int density(){
    static const int mode=[](){const char *v=std::getenv("M2_EXPERT_CHERRIES");
        if(v && std::strcmp(v,"dense")==0)return 2;
        return int(v && std::strcmp(v,"light")==0);
    }();
    return mode;
}
inline bool material(const uint16_t *h){
    return ((h[0]>>13)&3)==3 && h[2]==0x0b08 &&
        (h[3]==0xf840 || h[3]==0xf880 || h[3]==0xf8c0);
}
// Capture from the player's ROM before culling, once for this block. Shared by
// the board and its renderer on the game thread; reset on a course transition.
inline bool expert=false;
// A chassis held at the newest tick cannot be compared with an interpolated roadside tree.
inline std::array<bool,40> held_chassis{};
inline std::vector<Tree> trees;
inline double tick=0, presentation=0;
inline uint64_t epoch=0;
inline void board_tick(bool on,uint64_t next){
    if(on!=expert || double(next)<tick){
        trees.clear();
        ++epoch;
    }
    expert=on; tick=double(next);
}
template<class Vertex> void observe(const Vertex *v,const uint16_t *uv){
    int top=-1,bottom=-1;
    for(int k=0;k<4;++k){
        // Header family uses V across the branches, U down the trunk.
        if(uv[2*k]!=512)continue;
        if(uv[2*k+1]==0)top=k;
        if(uv[2*k+1]==1704)bottom=k;
    }
    if(top<0 || bottom<0)return;
    Point foot{v[bottom].ox,v[bottom].oy,v[bottom].oz};
    float height=v[top].oy-foot.y;
    if(!(height>1 && height<80))return;
    if(!trees.empty())return;
    // Only enable the surveyed avenue for a matching site in the loaded course.
    // All rows become available together, including trees around the next bend.
    for(const auto &site:avenue){
        if(dot(site.foot-foot,site.foot-foot)<0.01f && std::abs(site.height-height)<.1f){
            trees.assign(std::begin(avenue),std::end(avenue));
            for (size_t i = 0; i < trees.size(); ++i) {
                auto &tree = trees[i];
                tree.setback = avenue_setbacks[i];
                tree.unshifted_foot = tree.foot;
                tree.foot = tree.foot - tree.inward * tree.setback;
                tree.road_distance += tree.setback;
            }
            return;
        }
    }
}
}
