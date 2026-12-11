#pragma once
#include "nightona.h"

namespace nightona::canyon {
// Coordinates sampled on vertical scenery faces, including the bridge,
// ridge barriers and descent. No geometry is inserted in the driving area.
constexpr Pool lamps[] = {
    {-314.09f, 6.42f, -140.07f, 0},
    {-314.09f, 6.42f, -84.07f, 0},
    {-313.90f, 3.30f, -28.04f, 0},
    {-287.11f, 5.42f, 38.00f, 0},
    {-258.16f, 5.89f, 145.12f, 0},
    {-291.09f, 7.75f, 225.89f, 0},
    {-261.34f, 20.55f, 331.34f, 0},
    {-284.39f, 16.43f, 438.49f, 1},
    {-207.96f, 37.03f, 517.16f, 1},
    {-121.31f, 57.34f, 562.16f, 1},
    {-18.48f, 79.65f, 543.44f, 1},
    {55.90f, 97.49f, 474.08f, 1},
    {109.58f, 92.42f, 379.75f, 1},
    {71.34f, 101.15f, 266.00f, 1},
    {301.70f, 79.17f, -192.50f, 0},
    {331.24f, 64.88f, -323.97f, 0},
    {353.33f, 71.31f, -411.28f, 0},
    {317.87f, 86.17f, -495.23f, 0},
    {248.17f, 94.89f, -532.43f, 0},
    {186.03f, 104.74f, -572.44f, 0},
    {103.81f, 115.65f, -599.99f, 0},
    {8.17f, 129.91f, -559.25f, 1},
    {15.05f, 136.26f, -475.10f, 1},
    {89.95f, 144.30f, -444.60f, 1},
    {63.53f, 139.84f, -392.95f, 1},
    {91.24f, 131.24f, -339.79f, 1},
    {179.39f, 119.02f, -284.49f, 1},
    {120.91f, 95.13f, -197.53f, 1},
    {46.98f, 95.85f, -178.73f, 1},
    {-20.67f, 76.04f, -274.05f, 1},
    {7.70f, 51.74f, -375.23f, 1},
    {-34.71f, 30.44f, -439.73f, 0},
    {-87.16f, 9.94f, -521.28f, 0},
    {-186.83f, 1.14f, -549.47f, 0},
    {-306.38f, 2.77f, -589.93f, 0},
    {-269.44f, 5.57f, -484.43f, 0},
    {-275.50f, 5.19f, -435.57f, 0},
    {-313.90f, 6.42f, -280.04f, 0},
};
static_assert(std::size(lamps) <= max_sites);
constexpr float grid_x=-1200.f, grid_z=-720.f, stride=120.f, reach=85.f;
inline const Uniforms &layout() {
    static const Uniforms lights=[] {
        Uniforms u{};
        for (size_t i=0; i<std::size(lamps); ++i) {
            const auto &l=lamps[i];
            auto &p=u.pool[i];
            p[0]=l.x; p[1]=l.y; p[2]=l.z; p[3]=l.warm;
            for (int z=0; z<grid_h; ++z) for (int x=0; x<grid_w; ++x) {
                float left=grid_x+x*stride, bottom=grid_z+z*stride;
                float dx=l.x-std::clamp(l.x,left,left+stride);
                float dz=l.z-std::clamp(l.z,bottom,bottom+stride);
                if (dx*dx+dz*dz>=reach*reach) continue;
                auto &slots=u.grid[z*grid_w+x];
                for (unsigned n=0;n<16;++n) {
                    auto &word=slots[n/4];
                    unsigned shift=(n%4)*8;
                    if ((word>>shift)&255u) continue;
                    word |= uint32_t(i+1)<<shift;
                    break;
                }
            }
        }
        return u;
    }();
    return lights;
}
inline bool terrain(const rt::GeoPoly &p) {
    return p.window==1 && p.object_oba>=0x810000 && p.object_oba<0x840000;
}
inline const rt::GeoPoly *camera(const std::vector<rt::GeoPoly> &polys) {
    const rt::GeoPoly *fallback=nullptr;
    for (const auto &p : polys) {
        if (!terrain(p) || p.object_focus_x<=1 || p.object_focus_y<=1) continue;
        if (p.texheader[2]==0x1c00) return &p;
        if (!fallback) fallback=&p;
    }
    return fallback;
}
inline int material(const rt::GeoPoly &p) {
    if (p.window==1 && (p.object_oba==0x81f69f || p.object_oba==0xa02de9) && p.texheader[2]==0xa2c) return 51;
    if (!terrain(p)) return 0;
    const auto page=p.texheader[2];
    if (page==0xd1b || page==0xd1c || page==0xd1d) return 27; // tunnel vault
    if (page==0x1a1c && p.texheader[3]==0x8c40) return 28; // existing rail markers
    return 26;
}
// Moored boats at the start, on the right (Mel, 07/12): the group is one
// moving object whose address changes each frame. Its sails (0x0a30) find it;
// every face of that object is boat (hull, cabin, masts, sails).
inline bool sail(const rt::GeoPoly &p) {
    return p.window==1 && !terrain(p) && p.texheader[0]==0x6412 && p.texheader[2]==0x0a30 &&
           (p.texheader[3]==0x2800 || p.texheader[3]==0x43c0);
}
inline void boats(std::vector<uint32_t> &out,const std::vector<rt::GeoPoly> &polys) {
    out.clear();
    for (const auto &p : polys)
        if (sail(p) && std::find(out.begin(),out.end(),p.object_oba)==out.end()) out.push_back(p.object_oba);
}
// The boats' own textures (hull, cabin, masts, rails), in case the sails are
// out of view; the shader also keeps the light to the moorings.
inline bool boat_texture(const rt::GeoPoly &p) {
    switch (p.texheader[0]) {
    case 0x44c8: case 0x44c9: case 0x44d0: case 0x44d1: case 0x44d3: case 0x44db: case 0x64c0: case 0x64c2: break;
    default: return false;
    }
    switch (p.texheader[2]) {
    case 0x0b31: case 0x0b32: case 0x0b35: case 0x0b36: case 0x0b37: case 0x0bb2: case 0x0bb3: case 0x0bb4:
    case 0x0bb5: case 0x0bb6: case 0x0918: case 0x0934: case 0x0a18: case 0x0a36: case 0x0bf4: return true;
    default: return false;
    }
}
inline int boat(const rt::GeoPoly &p,const std::vector<uint32_t> &group) {
    if (p.window!=1 || terrain(p)) return 0;
    if (sail(p)) return 29;
    if (std::find(group.begin(),group.end(),p.object_oba)!=group.end() || boat_texture(p)) return 30;
    return 0;
}
} // namespace nightona::canyon
