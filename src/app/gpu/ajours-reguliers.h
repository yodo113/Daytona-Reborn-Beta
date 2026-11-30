#pragma once
#include <array>
namespace openwork {
// Detect repeated internal openings in the coverage mask. The page is
// examined only once per set of texture writes and texture dimensions.
inline bool classify(const rt::VideoMem& mem, unsigned page,unsigned w,unsigned h){
    constexpr int cols=32,rows=64,N=cols*rows;
    std::array<uint8_t,N> open{};
    std::array<unsigned short,N> queue{};
    unsigned count=0;
    for(int y=0;y<rows;y++)for(int x=0;x<cols;x++){
        auto& cell=open[y*cols+x];
        cell=wall_mips::base_index(mem,page,((2*x+1)*w)/(2*cols),((2*y+1)*h)/(2*rows))==15;
        count+=cell;
    }
    if(count<N/4 || count>9*N/10)return false;
    std::array<int,64> areas{};int n=0;
    for(int i=0;i<N;i++){
        if(open[i]!=1)continue;
        int used=1;queue[0]=i;open[i]=2;bool boundary=false;
        for(int j=0;j<used;j++){int p=queue[j],x=p%cols,y=p/cols;boundary|=x==0||x+1==cols||y==0||y+1==rows;
            int neighbors[]={x?p-1:p,x+1<cols?p+1:p,y?p-cols:p,y+1<rows?p+cols:p};
            for(int v:neighbors)if(open[v]==1){open[v]=2;queue[used++]=static_cast<unsigned short>(v);}
        }
        if(boundary||used<N/32)continue;
        for(int j=0;j<n;j++)if(std::min(used,areas[j])*10>=std::max(used,areas[j])*9)return true;
        areas[n++]=used;
    }
    return false;
}
inline bool material(const rt::VideoMem& mem,uint64_t instance,unsigned page,unsigned flags){
    struct Entry{uint64_t generation{},instance{};unsigned shape{};bool valid{},open{};};
    static std::array<Entry,8192> entries{};
    if(!mem.tex0 || !mem.tex1 || page>=entries.size())return false;
    auto& e=entries[page];unsigned shape=(flags>>17)&63u;
    if(!e.valid || e.generation!=mem.tex_generation || e.instance!=instance || e.shape!=shape){
        e={mem.tex_generation,instance,shape,true,classify(mem,page,32u<<(shape&7u),32u<<(shape>>3))};
    }
    return e.open;
}
}
