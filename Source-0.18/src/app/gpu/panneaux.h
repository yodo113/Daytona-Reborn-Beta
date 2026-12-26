#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
namespace walls {
struct Face { uint64_t key; unsigned id; };
constexpr Face faces[] = {
    {0x002b60d67d92d618ull,85},
    {0x01ff6783961a9d4full,10},
    {0x03eabdb1212e35bfull,117},
    {0x0538b91dd38ebb63ull,89},
    {0x05f02b7a2a530e3cull,15},
    {0x083ab316f1d807c7ull,41},
    {0x0c3cafc396ddcaedull,101},
    {0x10b971ce3defea3dull,20},
    {0x11d9f7b09fead45full,121},
    {0x11f0f95c78fddf5aull,90},
    {0x139df9441319b593ull,111},
    {0x148fda60e19940e3ull,34},
    {0x149e6d86cdcba99full,114},
    {0x17a6486635025f05ull,104},
    {0x17dce2d0f3570a45ull,31},
    {0x17ddea3ed757b471ull,53},
    {0x1a2148b5989071eaull,93},
    {0x1f71ae17f6f209caull,54},
    {0x21e9eef5836beffdull,37},
    {0x23ca840fe6616b18ull,7},
    {0x2540b8ec6bc0b703ull,120},
    {0x2686282362f135b1ull,83},
    {0x2b3c85258179d247ull,8},
    {0x2c7540185fc5d81dull,95},
    {0x30660e55baf2ba0bull,61},
    {0x3145c5021dc361a4ull,75},
    {0x33050b2a5f742754ull,87},
    {0x390647e5874bca85ull,110},
    {0x3d2010141f139de7ull,11},
    {0x3f35ca4d420f9d9full,132},
    {0x444c66f7b07cc8a4ull,105},
    {0x471534400d6942f7ull,52},
    {0x48ca39bf33e08810ull,22},
    {0x494dec07359e84f0ull,50},
    {0x49bb4ec04a324208ull,140},
    {0x4a9fa43d573390f4ull,66},
    {0x4ab6aa4429550ba8ull,70},
    {0x4e499b4835733d1bull,55},
    {0x4e6882b2d896420eull,26},
    {0x4ff8d498211a0c00ull,6},
    {0x517b97acc580ccb3ull,102},
    {0x562c5c368846ecf3ull,118},
    {0x567f59284a27652bull,115},
    {0x5a9327d0621e690dull,57},
    {0x5ed9b93f5f86e1fdull,122},
    {0x60afb584fcb641abull,155},
    {0x62f9948dff18121bull,112},
    {0x62faf704aeb23dd2ull,69},
    {0x64d31d7862d04601ull,107},
    {0x657be4b419f3b6afull,96},
    {0x662752f595dca129ull,32},
    {0x6686eb5c81c8e605ull,27},
    {0x69cf03359abc2148ull,9},
    {0x6b76385b14829ab6ull,68},
    {0x6c975cb725072db5ull,116},
    {0x6f234d2c1c0cf921ull,135},
    {0x713a568899bfcea6ull,13},
    {0x71d8d4cd81262efcull,86},
    {0x78aca1e3e730fbb9ull,33},
    {0x7b726a3a541aff9cull,19},
    {0x7f9b20f6d3978ebeull,16},
    {0x81fd5a65d23445fcull,131},
    {0x8374fa57f9e0cd0full,56},
    {0x8d7dfeb4f6a60e3dull,39},
    {0x8ecf14666a77b789ull,84},
    {0x91eae24142c0f982ull,99},
    {0x922b98a12440fbb9ull,30},
    {0x9351c39632bac7e6ull,18},
    {0x93fe7496a75d0d62ull,72},
    {0x9bc9df1509b1fc36ull,28},
    {0x9f7d7c067777de76ull,103},
    {0xa021fbb13c1f8439ull,133},
    {0xa0a0acfb5aa51cb2ull,51},
    {0xa0b6f3f6e9194ed6ull,67},
    {0xa6269834fa713587ull,138},
    {0xacdbcea8c72b727bull,36},
    {0xb062b8f88f61b829ull,134},
    {0xb0dff1ad896d4ac8ull,91},
    {0xb133bae6bef2d08aull,71},
    {0xb1aaa707be95c64cull,17},
    {0xb35cf6b721d13fa4ull,49},
    {0xb38c4508a8d2f65cull,125},
    {0xb630e2467baea6baull,81},
    {0xbc8d66bba3fabd5eull,5},
    {0xbd77135d25261efeull,106},
    {0xc0b214c4806e474bull,108},
    {0xc21a2fc1ef93ea61ull,154},
    {0xc2372f96d8e64cabull,153},
    {0xcd155680ae7ceb30ull,137},
    {0xcde16622c64eccb5ull,94},
    {0xcfd52cba9ff52c3dull,109},
    {0xd07d87a8f160de0bull,25},
    {0xd1211c4fe9065de5ull,59},
    {0xd50aa47bdc7eafbeull,74},
    {0xd537fe7ce00d5311ull,88},
    {0xd602dca9c30267c1ull,156},
    {0xd90d05af9c4c0eefull,98},
    {0xdb6643b1550e6affull,12},
    {0xde0b93d1d362065full,100},
    {0xde8f632f13817956ull,82},
    {0xe0f6161279485495ull,97},
    {0xe2c3cf1904e84e31ull,60},
    {0xe52df4d76e06fa38ull,92},
    {0xebf9fb7f74ea78e8ull,136},
    {0xedb80b1aebb33905ull,157},
    {0xedcf7bb8030c81a1ull,113},
    {0xef3dbde086cba212ull,62},
    {0xef61d22ba4858853ull,40},
    {0xf212ee931651cdbfull,35},
    {0xf6dd4b7eff00581cull,152},
    {0xf7352022b97eb97bull,139},
    {0xf773242e75058056ull,63},
    {0xfa09604f9c180b61ull,14},
    {0xfcb5da9f585bbe41ull,119},
    {0xfcc06d41eb07b713ull,23},
    {0xff7ef63b657bccc7ull,58},
};
constexpr unsigned palettes[] = {9846895u,9846903u,9846942u,9846964u,9846966u,9846968u,9846971u,9846972u,9863279u,9863357u,10616943u,10617021u,10633405u,10649711u,10649719u,10649739u,10649758u,10649776u,10649778u,10649787u,10666095u,10666107u,10666113u,10666130u,10666132u,10666136u,10666168u,10666172u};
constexpr unsigned count=sizeof(palettes)/sizeof(palettes[0]);
inline int id(const rt::GeoPoly& poly) {
    if(poly.window!=1 || poly.mobile_key.part || poly.local_texture || poly.local_solid_palette ||
       poly.source_num_vertices!=4 || (poly.texheader[0]!=17625 && poly.texheader[0]!=17433) ||
       poly.texheader[1]!=0 || poly.texheader[2]!=0xa08) return -1;
    uint64_t key=(14695981039346656037ull^poly.object_oba)*1099511628211ull;
    for(int i=0;i<4;++i)for(int k=0;k<3;++k) {
        uint32_t word;std::memcpy(&word,&poly.source_v[i][k],4);
        key=(key^word)*1099511628211ull;
    }
    auto it=std::lower_bound(std::begin(faces),std::end(faces),key,
        [](const Face& face,uint64_t value){return face.key<value;});
    return it!=std::end(faces) && it->key==key ? int(it->id) : -1;
}
inline int slot(const rt::GeoPoly& poly) {
    unsigned key=(unsigned(poly.texheader[3])<<8)|poly.luma;
    auto first=std::begin(palettes),end=std::end(palettes);
    auto it=std::lower_bound(first,end,key);
    return it!=end && *it==key ? int(it-first):-1;
}
}
