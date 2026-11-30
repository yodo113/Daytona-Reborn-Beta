#pragma once
#include <array>
#include <cstdint>
namespace chart {
constexpr uint32_t rgb(int r,int g,int b) {return 0xff000000u | (b<<16) | (g<<8) | r;}
constexpr uint32_t gray(int n) {return rgb(n,n,n);}
constexpr std::array<uint32_t, 24> patches{
    gray(192),rgb(192,192,0),rgb(0,192,192),rgb(0,192,0),rgb(192,0,192),rgb(192,0,0),rgb(0,0,192),gray(0),
    rgb(255,220,190),rgb(198,134,94),rgb(140,186,224),rgb(168,215,161),rgb(67,134,78),rgb(218,91,72),rgb(113,82,160),gray(255),
    gray(0),gray(8),gray(16),gray(32),gray(64),gray(128),gray(192),gray(255)
};
constexpr unsigned texels = 87381;
inline void make_texture(uint32_t *pixels) {
    constexpr int width = 256;
    for(int y=0;y<width;++y)
        for(int x=0;x<width;++x)
            pixels[y*width+x]=patches[(y*3/width)*8+x*8/width];
    for(int size=width;size>1;size/=2) {
        auto *next=pixels+size*size;
        for(int y=0;y<size/2;++y) for(int x=0;x<size/2;++x) {
            auto *s=pixels+(2*y)*size+2*x;
            uint32_t colour=0xff000000;
            for(int shift: {0,8,16}) {
                unsigned sum=0;
                for(unsigned v:{s[0],s[1],s[size],s[size+1]}) sum+=(v>>shift)&255;
                colour|=((sum+2)/4)<<shift;
            }
            next[y*(size/2)+x]=colour;
        }
        pixels=next;
    }
}
}
