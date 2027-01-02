#pragma once
#include "magic_decal.h"

// Imported D3D12 liveries. Route only exterior paint, attached
// decals and the projected hood through the same material in both passes.
namespace garage_paint {
using namespace app::garage;
using magic_paint::C;
using magic_paint::mix;
using magic_paint::pack;
using magic_paint::unpack;
inline bool enabled(){return magic_paint::enabled();}
inline bool valid(const Shell& s){
    return s.current>0 && s.current<count && s.car && !s.car->tiles.empty() &&
        s.car->tiles.size()<=64 && s.pixels.size()==(1+s.car->tiles.size())*Shell::stride;
}
inline bool painted(int layer){return layer==Body || layer==Detail;}
inline bool applies(const Shell& s,const rt::GeoPoly& p) {
    if(!enabled() || !valid(s) || p.window!=1 || p.mobile_key.slot || p.mobile_key.part!=0x7d68 ||
       !painted(int(p.local_solid_palette)-1) || p.local_texture<31) return false;
    unsigned t=p.local_texture-31;
    return t<=s.car->tiles.size();
}
// Smooth small stairs in the source art without a sharpening halo. Separable
// monotone Hermite interpolation never overshoots the two central samples.
inline float slope(float a,float b) {
    return a*b>0 ? 2.f*a*b/(a+b) : 0.f;
}
inline float channel(float a,float b,float c,float d,float x) {
    float l=slope(b-a,c-b),r=slope(c-b,d-c);
    return b+x*(l+x*(3.f*(c-b)-2.f*l-r+x*(l+r+2.f*(b-c))));
}
inline C interpolate(C a,C b,C c,C d,float t) {
    return {channel(a.r,b.r,c.r,d.r,t),channel(a.g,b.g,c.g,d.g,t),channel(a.b,b.b,c.b,d.b,t)};
}
struct Sample {int i[4];float x;};
inline Sample coord(int k,int out,int src){
    float v=(k+.5f)*src/out-.5f;
    int a=int(std::floor(v));
    return {{std::clamp(a-1,0,src-1),std::clamp(a,0,src-1),
             std::clamp(a+1,0,src-1),std::clamp(a+2,0,src-1)},v-a};
}
inline void resample(const Tile& tile,uint32_t* p,std::vector<C>& temp) {
    int w=tile.w,h=tile.h;
    // Read the already composited texels, including Dreamcast's undercoat.
    // Retain the load-time reduction on larger, custom user packs.
    if(w>256||h>128){magic_paint::mips(p);return;}
    temp.resize(256*h);
    Sample sx[256];
    for(int x=0;x<256;x++)sx[x]=coord(x,256,w);
    for(int y=0;y<h;y++){
        C row[256];
        auto line=p+256*((2*y+1)*128/(2*h));
        for(int x=0;x<w;x++)row[x]=unpack(line[(2*x+1)*256/(2*w)]);
        for(int x=0;x<256;x++){
            auto& a=sx[x];auto* k=a.i;
            temp[256*y+x]=interpolate(row[k[0]],row[k[1]],row[k[2]],row[k[3]],a.x);
        }
    }
    for(int y=0;y<128;y++){
        auto a=coord(y,128,h);const auto* z=a.i;
        for(int x=0;x<256;x++){
            auto* r=temp.data()+x;
            auto& dest=p[256*y+x];
            auto rgb=interpolate(r[256*z[0]],r[256*z[1]],r[256*z[2]],r[256*z[3]],a.x);
            dest=(pack(rgb)&0xffffffu)|(dest&0xff000000u);
        }
    }
    magic_paint::mips(p);
}
inline bool prepare(Shell& s){
    if(!enabled() || !valid(s))return false;
    const auto& car=*s.car;
    bool paint[64]{},keep[64]{};
    auto scan=[&](const auto& faces){
        for(auto& f:faces) (painted(f.layer)?paint:keep)[f.tile]=true;
    };
    scan(car.faces);
    for(const auto& d:car.damage)scan(d);
    const bool magic=magic_paint::compatible(s);
    std::vector<C> temp;
    for(unsigned t=0;t<car.tiles.size();++t){
        // Shared tiles retain the original samples for the glass/inside.
        // The exterior still gets the directional sampler in the shader.
        if(!paint[t]||keep[t]||(magic && (magic_paint::painted&(uint64_t(1)<<t))))continue;
        resample(car.tiles[t],s.pixels.data()+Shell::stride*t,temp);
    }
    if(magic)return magic_paint::rebuild(s);
    auto b=s.bonnet();
    auto dest=s.pixels.data()+car.tiles.size()*Shell::stride;
    std::copy(b.pixels.begin(),b.pixels.end(),dest);
    magic_paint::mips(dest);
    return true;
}
}
