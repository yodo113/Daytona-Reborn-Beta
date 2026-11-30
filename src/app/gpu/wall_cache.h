#pragma once
#include <array>
#include <cstring>
#include "panneaux.h"
namespace wall_mips {
constexpr unsigned width=64, height=256, levels=5;
using RgbSum=std::array<uint32_t,4>;
constexpr unsigned entries=4096+1024+256+64+16;
struct Material { unsigned page, palette, luma; };
constexpr Material additional[]={
    {0x820,0x9680,111},{0x820,0x9680,124},{0x820,0x9680,168},{0x820,0x9680,190},
    {0x820,0xa200,111},{0x820,0xa200,168},{0x820,0xa240,111},{0x820,0xa240,168}
};
constexpr unsigned count=walls::count+sizeof(additional)/sizeof(*additional);
constexpr unsigned bytes=count*entries*sizeof(RgbSum);
inline int extra_slot(const rt::GeoPoly& poly) {
    if(poly.window!=1 || poly.mobile_key.part || poly.local_texture || poly.local_solid_palette || poly.texheader[1])return -1;
    const unsigned header=poly.texheader[0], page=poly.texheader[2];
    if(page!=0x820 || header!=17625)return -1;
    for(unsigned j=0;j<count-walls::count;++j) {
        const auto& a=additional[j];
        if(a.page==page && a.palette==poly.texheader[3] && a.luma==poly.luma)return int(walls::count+j);
    }
    return -1;
}
inline unsigned base_index(const rt::VideoMem& mem,unsigned page,unsigned x,unsigned y,unsigned level=0){
    const unsigned bx=(((32u*(page&63))-2048u)>>level)&2047u;
    const unsigned by=(((32u*((page>>6)&31))-1024u)>>level)&1023u;
    unsigned xx=bx+x,yy=by+y;
    if(xx>=1024){xx-=1024;yy^=1024;}
    const unsigned off=(yy/2)*512+xx/2;
    const auto* sheet=(((page>>12)&1)^(level&1))?mem.tex1:mem.tex0;
    return (sheet[(off>>1)&0x7ffff]>>((off&1)*16+((y&1)?0:8)+((x&1)?0:4)))&15;
}
constexpr unsigned tile=0x0a08, palette_id=0x9640, header=17625, luma=188;
static SDL_GPUBuffer* buffer=nullptr;
static bool ready=false, needed_this_frame=false;
static uint64_t seen_generation=0, seen_instance=0, changed_ns=0;
static uint64_t generation=0, instance=0;
using Palette=std::array<RgbSum,16>;
using Colours=std::array<Palette,count>;
static Colours last_palette, seen_palette;

inline bool prepare(const rt::Video& video,const std::vector<uint32_t>& xlat,unsigned char* destination) {
    const auto& mem=video.gpu_mem();
    if(!buffer || !mem.tex0 || !mem.tex1 || !mem.palram || !mem.lumaram || !mem.tex_generation || xlat.empty())return false;
    Colours palette{};
    for(unsigned slot=0;slot<count;++slot) {
        unsigned key=slot<walls::count ? walls::palettes[slot] : (additional[slot-walls::count].palette<<8)|additional[slot-walls::count].luma;
        auto index=m2gpu::polygon_palette_index(key>>8)*2;
        unsigned color=mem.palram[index]|(unsigned(mem.palram[index+1])<<8);
        for(unsigned i=0;i<16;i++){
            unsigned light=std::min(63u,unsigned(mem.lumaram[(i*8)*4])*(key&255)/256u);
            palette[slot][i][3]=255;
            if(slot>=walls::count && additional[slot-walls::count].page==0x1a1c && i==15){palette[slot][i]={};continue;}
            for(unsigned c=0;c<3;c++)palette[slot][i][c]=xlat[c*8192+(((color>>(5*c))&31u)<<8)+light];
        }
    }
    if(ready && generation==mem.tex_generation && instance==video.instance() && palette==last_palette)return false;
    // The board streams the texture sheets during loading. Wait for the writes
    // to settle; a submitted face using the page always takes precedence.
    const uint64_t now=SDL_GetTicksNS();
    if(seen_generation!=mem.tex_generation || seen_instance!=video.instance() || seen_palette!=palette){
        seen_generation=mem.tex_generation;seen_instance=video.instance();seen_palette=palette;changed_ns=now;
    }
    if(!needed_this_frame && now-changed_ns<150000000ull)return false;
    std::array<unsigned char,width*height> indices;
    std::vector<RgbSum> atlas(entries);
    unsigned previous_page=~0u;
    for(unsigned slot=0;slot<count;++slot) {
        unsigned page=slot<walls::count ? tile : additional[slot-walls::count].page;
        if(previous_page!=page){
            for(unsigned y=0;y<height;++y)for(unsigned x=0;x<width;++x)
                indices[y*width+x]=base_index(mem,page,x,y);
            previous_page=page;
        }
        unsigned offset=0,previous=0;
        for(unsigned level=1;level<=levels;++level) {
            unsigned w=width>>level,h=height>>level;
            for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x) {
                RgbSum result{};
                for(unsigned j=0;j<2;j++)for(unsigned i=0;i<2;i++) {
                    unsigned sx=x*2+i,sy=y*2+j;
                    const auto& input=level==1 ? palette[slot][indices[sy*width+sx]] : atlas[previous+sy*(w*2)+sx];
                    for(unsigned c=0;c<4;c++)result[c]+=input[c];
                }
                atlas[offset+y*w+x]=result;
            }
            previous=offset;offset+=w*h;
        }
        std::memcpy(destination+slot*entries*sizeof(RgbSum),atlas.data(),entries*sizeof(RgbSum));
    }
    ready=true;generation=mem.tex_generation;instance=video.instance();last_palette=palette;
    return true;
}
}
