#pragma once

// Optional personal car packs. No display names or paths from disc metadata.
#include "app/car_model.h"
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_stdinc.h>
#include <filesystem>
#include <memory>

namespace app::garage {
inline constexpr int count = 25;
inline constexpr int first_cce = 16;
inline constexpr bool is_dc(int id) { return id>=11 && id<first_cce; }
inline constexpr int first_dc = 11;
inline int chosen = 0; // game/UI thread, independent of the course
inline constexpr const char* names[] = {
    "Hornet", "Gallop  AT", "Gallop  MT", "Gallop  03", "Gallop  04", "Gallop  05",
    "Gallop  06", "Gallop  07", "Gallop  08", "Gallop  09", "Gallop  10",
    "Hornet", "Grasshopper", "Falcon", "Lightning", "Unicorn",
    "Hornet", "Gallop", "Max", "Phoenix", "Oriole", "Magic", "Wolf", "Balance", "Super Car"
};
static_assert(sizeof(names)/sizeof(*names)==count);
inline int family(int i) { return i==0 ? 0 : i<first_dc ? 1 : i<first_cce ? 2 : 3; }
inline constexpr int starts[] = {0,1,first_dc,first_cce,count};
enum : uint8_t { Body, Detail, Pane, Wheel, Inner, Windscreen };
struct Vertex { float x,y,z,u,v; };
struct Face { uint8_t layer,tile,n,reserved; Vertex v[4]; };
struct Tile { uint16_t w,h; std::vector<uint32_t> pixels; };
struct Model {
    std::vector<Tile> tiles;
    std::vector<Face> faces;
    std::vector<Face> damage[3]; // CCE full, front -X, front +X
};

// Decode once, with a bounded little-endian reader. Do not trust a partially
// written cache (or an old copy). Missing packs always leave Arcade usable.
inline std::shared_ptr<const Model> load(int index) {
    if(index<=0 || index>=count) return {};
    const char* base=SDL_GetBasePath();
    if(!base) return {};
    std::ifstream file(std::filesystem::u8path(base)/"garage"/(std::to_string(index)+".car"),
                       std::ios::binary|std::ios::ate);
    auto bytes=file.tellg();
    if(bytes<24 || bytes>32*1024*1024) return {};
    std::vector<unsigned char> data(static_cast<size_t>(bytes));
    if(!file.seekg(0).read(reinterpret_cast<char*>(data.data()),data.size()))return {};
    size_t pos=0;
    const auto take=[&](void* dest,size_t n) {
        if(n>data.size()-pos)return false;
        std::memcpy(dest,data.data()+pos,n);pos+=n;return true;
    };
    uint32_t hdr[6];
    if(!take(hdr,sizeof hdr) || std::memcmp(hdr,"RUC1",4)!=0 || hdr[2]!=uint32_t(index) ||
       (hdr[5]!=1 && !(hdr[5]==2 && index>=first_cce)) || !hdr[3] || hdr[3]>64 || !hdr[4] || hdr[4]>6000 ||
       hdr[1]!=SDL_crc32(0,data.data()+8,data.size()-8)) return {};
    auto result=std::make_shared<Model>();
    result->tiles.resize(hdr[3]);
    for(auto& t: result->tiles) {
        if(!take(&t.w,2)||!take(&t.h,2)||!t.w||!t.h||t.w>1024||t.h>1024)return {};
        t.pixels.resize(size_t(t.w)*t.h);
        if(!take(t.pixels.data(),t.pixels.size()*4))return {};
    }
    auto mesh=[&](std::vector<Face>& faces, uint32_t count) {
        faces.resize(count);
        unsigned pane=0, shell=0;
        for(auto& f: faces) {
            if(!take(&f.layer,4)||f.tile>=hdr[3]||f.layer>Windscreen||f.n<3||f.n>4||f.reserved||
               !take(f.v,sizeof(Vertex)*f.n))return false;
            if(f.n==3)f.v[3]=f.v[2];
            for(auto v:f.v)
                if(!(std::abs(v.x)<2 && std::abs(v.y)<3 && std::abs(v.z)<4 &&
                     std::abs(v.u)<128 && std::abs(v.v)<128))return false;
            pane+=f.layer==Pane;
            shell+=f.layer==Body;
        }
        return shell>0 && pane>0;
    };
    if(!mesh(result->faces,hdr[4]))return {};
    if(hdr[5]==2)for(auto& part:result->damage){
        uint32_t n=0;
        if(!take(&n,sizeof n) || !n || n>512 || !mesh(part,n))return {};
        if(index!=count-1){
            if(n>result->faces.size() || n!=result->damage[0].size())return {};
            for(size_t i=0;i<n;++i)
                if(part[i].n!=result->faces[i].n || part[i].layer!=result->faces[i].layer)return {};
        }
    }
    if(pos!=data.size())return {};
    return result;
}
inline CarModel preview(const Model &model) {
    CarModel out;
    for(auto& tile:model.tiles){
        auto& t=out.tiles.emplace_back();
        t.w=tile.w;t.h=tile.h;t.pixels=tile.pixels;
        for(int i=0;i<=16;i++)for(float& c:t.ramp[i]) c=.67f+.33f*i/16.f;
    }
    for(const auto& src:model.faces) {
        auto& dst=out.faces.emplace_back();
        dst.tile=src.tile;
        dst.both_sides=dst.shown=1; dst.sorted=4;
        for(int i=0;i<4;i++){
            dst.beside[i]=int(out.faces.size()-1);
            const auto& v=src.v[i];
            dst.p[i][0]=v.x;dst.p[i][1]=v.y;dst.p[i][2]=v.z;
            auto& tile=out.tiles[dst.tile];
            dst.uv[i][0]=.5f+std::clamp(v.u,0.f,1.f)*(tile.w-1);
            dst.uv[i][1]=.5f+std::clamp(v.v,0.f,1.f)*(tile.h-1);
        }
        float len=0;
        for(int i=0;i<3;i++){
            int j=(i+1)%3,k=(i+2)%3;
            float n=(dst.p[1][j]-dst.p[0][j])*(dst.p[2][k]-dst.p[0][k])
                   -(dst.p[1][k]-dst.p[0][k])*(dst.p[2][j]-dst.p[0][j]);
            dst.n[i]=n;len+=n*n;
        }
        if(len>1.e-12f)for(auto& n:dst.n)n/=std::sqrt(len);
    }
    out.parts[CarModel::BodyAutomatic]={0,int32_t(out.faces.size())};
    return out;
}
} // namespace app::garage
