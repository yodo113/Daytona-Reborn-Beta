#pragma once
#include "nightona.h"
#include "runtime/cherry_layout.h"

namespace nightona::expert {
// Fixtures mounted on native vertical roadside faces. Positions are in course space.
constexpr Pool lamps[]={
    {537.92f, 43.55f, -104.60f, 0},
    {464.08f, 50.40f, -88.33f, 0},
    {373.18f, 55.63f, 6.24f, 0},
    {232.28f, 54.73f, 97.73f, 0},
    {-167.76f, 49.20f, 254.38f, 0},
    {-527.08f, 39.64f, 126.05f, 1},
    {-621.16f, 40.62f, 119.68f, 1},
    {-709.72f, 36.17f, 204.27f, 1},
    {-805.96f, 37.03f, 274.08f, 1},
    {-905.71f, 36.25f, 352.77f, 1},
    {-879.38f, 28.54f, 441.63f, 1},
    {-813.22f, 25.69f, 567.16f, 1},
    {-861.44f, 50.38f, 715.24f, 0},
    {-1014.86f, 66.02f, 863.05f, 1},
    {-890.26f, 61.78f, 910.78f, 1},
    {-751.49f, 50.88f, 912.23f, 1},
    {-571.67f, 19.02f, 904.35f, 1},
    {-467.81f, 7.66f, 771.33f, 1},
    {-335.75f, 1.55f, 850.38f, 1},
    {-184.25f, 20.48f, 982.88f, 0},
    {-84.46f, 40.61f, 870.01f, 0},
    {-199.69f, 34.14f, 851.21f, 0},
    {-148.51f, 37.53f, 317.72f, 0},
    {-155.00f, 43.57f, 194.36f, 0},
    {152.65f, 50.46f, 78.14f, 0},
    {343.09f, 53.95f, -10.15f, 0},
    {702.21f, 26.06f, -355.61f, 0},
    {576.38f, 17.82f, -522.46f, 0},
    {410.23f, 17.25f, -618.87f, 0},
    {320.40f, 14.57f, -799.50f, 0},
    {414.14f, 15.37f, -962.88f, 0},
    {509.64f, 16.81f, -839.81f, 0},
    {603.36f, 24.63f, -824.63f, 0},
    {745.63f, 34.71f, -835.94f, 1},
    {832.65f, 36.66f, -668.02f, 1},
    {837.46f, 17.63f, -495.02f, 1},
    {870.23f, 14.16f, -282.60f, 0},
    {875.45f, 10.18f, -150.15f, 0},
};
static_assert(std::size(lamps)<=max_sites);
// Intersections on the native road mesh, including both sloping bridge approaches.
constexpr Pool road_hits[]={
#include "nightona_expert_ground.inc"
};
static_assert(std::size(road_hits)==std::size(lamps));
inline const Uniforms &layout() {
    static const Uniforms result=[] {
        Uniforms u{};
        for (size_t i=0;i<std::size(lamps);++i) {
            const auto &l=lamps[i];
            auto &target=u.ground_spots[i];
            const auto &hit=road_hits[i];
            target[0]=hit.x; target[1]=hit.y; target[2]=hit.z; target[3]=hit.warm;
            auto &v=u.pool[i]; v[0]=l.x; v[1]=l.y; v[2]=l.z; v[3]=l.warm;
            for (int z=0;z<grid_h;++z) for (int x=0;x<grid_w;++x) {
                float x0=-1280.f+x*128.f, z0=-1152.f+z*192.f;
                float dx=l.x-std::clamp(l.x,x0,x0+128.f);
                float dz=l.z-std::clamp(l.z,z0,z0+192.f);
                if (dx*dx+dz*dz>=112.f*112.f) continue;
                auto &cell=u.grid[z*grid_w+x];
                for (int k=0;k<16;++k) {
                    unsigned shift=(k%4)*8;
                    if ((cell[k/4]>>shift)&255u) continue;
                    cell[k/4]|=uint32_t(i+1)<<shift;
                    break;
                }
            }
        }
        // The fractional part encodes the mounting direction as 7/8 of a turn.
        constexpr Pool mounts[]={
#include "nightona_expert_mounts.inc"
#include "nightona_expert_gantries.inc"
#include "nightona_expert_tower_banks.inc"
#include "nightona_expert_palms.inc"
#include "nightona_expert_streetlamps.inc"
    {-841.690f, 70.430f, 917.380f, 8.21875f},
    {-841.760f, 70.620f, 945.140f, 8.65625f},
    {-793.810f, 63.510f, 917.380f, 8.21875f},
    {-794.025f, 63.560f, 945.130f, 8.65625f},
    {-745.650f, 51.780f, 917.380f, 8.21875f},
    {-746.300f, 51.900f, 945.130f, 8.65625f},
    {-697.250f, 39.630f, 917.380f, 8.21875f},
    {-697.630f, 39.660f, 945.140f, 8.65625f},
    {-650.110f, 29.310f, 945.130f, 8.65625f},
    {-625.420f, 26.210f, 917.380f, 8.21875f},
    {-626.240f, 25.390f, 945.140f, 8.65625f},


        };
        static_assert(std::size(mounts)+(std::size(rt::cherries::avenue)+2)/3<=std::size(u.decor));
        std::array<std::vector<uint8_t>,24*24> cells;
        size_t count=0;
        auto add=[&](Pool l,float reach){
            auto &v=u.decor[count++];
            v[0]=l.x; v[1]=l.y; v[2]=l.z; v[3]=l.warm;
            for(int z=0;z<24;++z) for(int x=0;x<24;++x){
                float x0=-1152.f+96*x,z0=-1152.f+96*z;
                float dx=l.x-std::clamp(l.x,x0,x0+96),dz=l.z-std::clamp(l.z,z0,z0+96);
                if(dx*dx+dz*dz>reach*reach) continue;
                cells[z*24+x].push_back(uint8_t(count-1));
            }
        };
        for(auto mount:mounts) {
            const int kind=int(mount.warm);
            add(mount,kind==6 ? 17.f : (kind>=3 ? 28.f : 10.f));
        }
        for(size_t i=0;i<std::size(rt::cherries::avenue);i+=3){
            const auto &tree=rt::cherries::avenue[i];
            auto root=tree.foot-tree.inward*rt::cherries::avenue_setbacks[i];
            float heading=std::atan2(tree.inward.z,tree.inward.x)/6.2831853f;
            if(heading<0.f) heading+=1.f;
            add({root.x+tree.inward.x*1.7f,root.y+.2f,root.z+tree.inward.z*1.7f,1.f+.875f*heading},26.f);
        }
        unsigned cursor=0;
        for(size_t i=0;i<cells.size();++i) {
            u.decor_grid[i]=cursor|(uint32_t(cells[i].size())<<16);
            for(auto id:cells[i]) {
                u.decor_refs[cursor/4]|=uint32_t(id)<<(8*(cursor%4));
                ++cursor;
            }
        }
        return u;
    }();
    return result;
}
inline const rt::GeoPoly *camera(const std::vector<rt::GeoPoly> &polys) {
    const rt::GeoPoly *fallback=nullptr;
    for (const auto &p:polys) {
        if (p.window!=1 || p.object_oba<0xa10000 || p.object_oba>=0xa70000 ||
            pit_equipment(p.object_oba) ||
            p.object_focus_x<=1 || p.object_focus_y<=1) continue;
        if (p.texheader[2]==0x1c00) return &p;
        if (!fallback) fallback=&p;
    }
    return fallback;
}
inline int material(const rt::GeoPoly &p) {
    if (p.window!=1) return 0;
    const auto ob=p.object_oba, page=unsigned(p.texheader[2]);
    if(ob==0xa61ca5 && ((page==0xa94 && p.texheader[3]==0xf0c0) ||
                           (page==0xc10 && p.texheader[3]==0xf040))) return 57;
    // Only the street-facing masonry sheets in the village. Keep the
    // original black panes as cutouts and leave distinct rooms unlit.
    if ((ob==0xa5fb6f || ob==0xa60d68 || ob==0xa61ca5 || ob==0xa5a3af ||
         ob==0xa5a8ec || ob==0xa5c319 || ob==0xa56e9e || ob==0xa5733b)) {
        switch((page<<16)|unsigned(p.texheader[3])) {
        case 0x0810e900: case 0x0910f380: case 0x0910af40: case 0x0b908bc0:
        case 0x0814e940: case 0x09148bc0: case 0x0a10ad80: return 58;
        case 0x0a14e940: case 0x0a90aec0: case 0x0b908b80: case 0x0b1095c0:
        case 0x0914b500: case 0x091098c0: case 0x08109800: return 59;
        case 0x09109140: case 0x0a14aec0: case 0x0914f180: case 0x0914f100:
        case 0x0814b0c0: case 0x0a14b640: case 0x0a10eac0: return 60;
        }
    }


    if(ob==0xa5fb6f && page==0xa20 && p.texheader[3]==0x9c00) return 50; // Virtua Inn artwork
    // Jeffry statue and its plinth, lit by ground floodlights (07/12).
    if(ob==0xa14c25 || (ob==0xa57f8a && page==0x1a08 && p.texheader[3]==0x9680)) return 52;
    if(ob==0xa035b6 && page==0xf0d && p.texheader[3]==0x4840) return 48;
    if(p.texheader[3]==0x9b40 &&
       ((page==0x9b7 && (ob==0xa49832 || ob==0xa4f9d7)) ||
        (page==0x934 && (ob==0xa4e518 || ob==0xa4f9d7)) ||
        (page==0xb23 && ob==0xa4b7e1))) return 49;
    if (ob>=0xa2587a && ob<=0xa2b512 && page==0xaaf && p.texheader[3]==0xc500) return 45;
    if ((ob==0xa42e69 || ob==0xa44008 || ob==0xa463b3 || ob==0xa4ca92) &&
        (page==0xa0e || page==0xa8e)) return 39;
    if(ob>=0xa51fd5 && ob<=0xa5fb6f) {
        if(page==0xa8c && p.texheader[3]==0xbf80) return 43;
        if(page==0xe14 || page==0xf14) return 44;
    }
    if (ob==0xa34d11) {
        switch(page) {
        case 0x92a: return 36; // squaresails
        case 0x1a5a: return 37; // staysails, spars and rigging
        case 0xe06: case 0xec0: case 0xa2f: case 0xd90: case 0xc10: return 38;
        }
    }
    if ((ob==0xa36f23 || ob==0xa3bb0d) && (page==0xe08 || page==0xf08)) return 35;
    if (ob>=0xa30000 && ob<0xa4a000 && page==0xf0c && p.texheader[3]==0xe180 && p.num_vertices>=3) {
        const auto &a=p.v[0], &b=p.v[1], &c=p.v[2];
        const float lateral=(a.ox-407.f)*.544639f+(a.oz+51.5f)*.838671f;
        const float up=(b.oz-a.oz)*(c.ox-a.ox)-(b.ox-a.ox)*(c.oz-a.oz);
        if(std::abs(std::abs(lateral)-30.f)<1.f && up>0.f) return 47;
    }
    if (ob==0xa3e94b && (page==0xa18 || page==0xe98)) return 31;
    if (ob==0xa654b7 && page==0xd56) return 32; // lantern above the red gallery
    if (ob==0xa2e639 && page==0xd56) return 31; // harbour control room
    // Animated spectator cards consist of several separately textured people.
    switch (ob) {
    case 0x94f7bc: case 0x94f8af: case 0x94fcf6: case 0x94fec8: case 0x94ff7f:
        if (page>=0x1800) return 33;
    }
    // Window-bearing pages from the two urban sections. Other courses reuse those pages.
    if ((ob>=0xa39000 && ob<=0xa41000) || (ob>=0xa59000 && ob<=0xa64000)) {
        switch (page) {
        case 0x814: case 0x910: case 0xa14: case 0xb14: case 0xe1a:
        case 0xe9a: case 0x818: case 0x918: case 0xa18: case 0xd16:
        case 0xf12: case 0xf18: case 0x828: return 30;
        }
    }
    if(ob>=0xa10000 && ob<0xa70000 && p.num_vertices>=3) {
        const auto &a=p.v[0],&b=p.v[1],&c=p.v[2];
        float bx=b.ox-a.ox,by=b.oy-a.oy,bz=b.oz-a.oz;
        float cx=c.ox-a.ox,cy=c.oy-a.oy,cz=c.oz-a.oz;
        float ny=bz*cx-bx*cz,nx=by*cz-bz*cy,nz=bx*cy-by*cx;
        if(ny*ny>1.5f*(nx*nx+nz*nz)) return 42;
    }
    return 0;
}
inline float crowd_phase(const rt::GeoPoly &p,const rt::GeoPoly &cam) {
    // Recover the card origin in world space; a person's timing stays fixed
    // when the camera moves or the game swaps the spectator animation frame.
    const float *m=cam.object_matrix,*s=p.object_matrix;
    float dx=s[9]-m[9],dy=s[10]-m[10],dz=s[11]-m[11];
    int x=int(std::lround(m[0]*dx+m[1]*dy+m[2]*dz));
    int z=int(std::lround(m[6]*dx+m[7]*dy+m[8]*dz));
    return float((uint32_t(x)*79u+uint32_t(z)*43u)%127u)/128.f;
}
constexpr uint16_t cable_lens=0x76e5;
// Read the lit ridge from the visible bridge faces in the player's scene.
inline void illuminate_cable(std::vector<rt::GeoPoly> &out,const rt::GeoPoly &cam,const rt::GeoPoly &p) {
    if (material(p)!=47) return;
    std::array<Point,2> edge{};
    unsigned count=0;
    for (unsigned i=0;i<p.num_vertices;++i) {
        const auto &v=p.v[i];
        if (std::abs(v.p[1])>.01f) continue;
        if (count==2) return;
        edge[count++]={v.ox,v.oy,v.oz};
    }
    if (count!=2) return;
    const auto before=out.size();
    quad(out,cam,{edge[0],edge[1],edge[1],edge[0]},cable_lens);
    if(out.size()==before) return;
    auto &face=out.back();
    const auto &a=face.v[0], &b=face.v[1];
    float dx=b.x/b.p[0]-a.x/a.p[0],dy=b.y/b.p[0]-a.y/a.p[0];
    const float length=std::max(.001f,std::hypot(dx,dy));
    for(int k=0;k<4;++k) {
        auto &v=face.v[k];
        float width=std::max(.46f*v.p[0],.21f*cam.object_focus_y)*(k<2?1.f:-1.f);
        v.x-=dy/length*width;
        v.y+=dx/length*width;
    }
}
inline void pad_fixtures(std::vector<rt::GeoPoly> &out,const rt::GeoPoly &cam,
                         const std::vector<rt::GeoPoly> &scene) {
    const float *m=cam.object_matrix;
    const float ex=-(m[0]*m[9]+m[1]*m[10]+m[2]*m[11]);
    const float ez=-(m[6]*m[9]+m[7]*m[10]+m[8]*m[11]);
    // Uplights just forward of the lower corners of the original billboard.
    if(std::hypot(ex+871.99f,ez-961.60f)<175.f) {
        auto mount=[](float across,float height,float forward)->Point {
            return {-871.99f+.7547f*across-.6560f*forward,height,
                     961.60f-.6560f*across-.7547f*forward};
        };
        for(float across:{-3.2f,3.2f}) {
            quad(out,cam,{mount(across-.50f,62.25f,1.8f),mount(across+.50f,62.25f,1.8f),
                          mount(across+.50f,62.87f,2.15f),mount(across-.50f,62.87f,2.15f)},0x318b);
            quad(out,cam,{mount(across-.39f,62.85f,2.17f),mount(across+.39f,62.85f,2.17f),
                          mount(across+.39f,62.65f,1.71f),mount(across-.39f,62.65f,1.71f)},0x76e1);
        }
    }
    for(const auto &p:scene)
        if (p.texheader[2]==0xf0c && p.texheader[3]==0xe180) illuminate_cable(out,cam,p);
    for(const auto &mount:layout().decor){
        const int kind=int(mount[3]);
        if(!kind || kind==3 || kind==5 || std::hypot(ex-mount[0],ez-mount[2])>(kind==7?285.f:190.f)) continue;
        float angle=(mount[3]-kind)*(6.2831853f/.875f);
        float x=std::cos(angle),z=std::sin(angle);
        if(kind==8) {
            // This bracket runs from the actual timber pole to a hood over the kerb.
            float dir=mount[2]<931.f?1.f:-1.f;
            auto arm=[&](float across,float up,float along)->Point {
                return {mount[0]+across,mount[1]+up,mount[2]+along*dir};
            };
            constexpr uint16_t metal=0x318b;
            quad(out,cam,{arm(0,-.24f,-3.85f),arm(0,-.065f,-3.85f),arm(0,.39f,0),arm(0,.215f,0)},metal);
            quad(out,cam,{arm(-.085f,-.24f,-3.85f),arm(.085f,-.24f,-3.85f),arm(.085f,.215f,0),arm(-.085f,.215f,0)},metal);
            quad(out,cam,{arm(0,-1.38f,-3.85f),arm(0,-1.18f,-3.85f),arm(0,.05f,-1.48f),arm(0,.05f,-1.24f)},metal);
            for(float side:{-.52f,.52f}) {
                quad(out,cam,{arm(side,.065f,-1.14f),arm(side,.065f,1.14f),arm(0,.39f,1.f),arm(0,.39f,-1.f)},metal);
                quad(out,cam,{arm(side,.068f,-1.10f),arm(side,.068f,1.10f),arm(0,-.38f,1.03f),arm(0,-.38f,-1.03f)},0x76e4);
            }
            continue;
        }


        if(kind==7) {
            // The old head is almost edge-on down the road. Model the two
            // sloped sides of its diffuser immediately below the metal hood.
            auto glass=[&](float along,float across,float below)->Point {
                return {mount[0]+along*x-across*z,mount[1]-below,mount[2]+along*z+across*x};
            };
            for(float side:{-.44f,.44f})
                quad(out,cam,{glass(-1.45f,side,.11f),glass(1.45f,side,.11f),
                              glass(1.45f,0.f,.47f),glass(-1.45f,0.f,.47f)},0x76e4);
            continue;
        }
        auto face=[&](float a,float b)->Point {
            if(kind==4) return {mount[0]-a*z+b*.83f*x,mount[1]+b*.55f,mount[2]+a*x+b*.83f*z};
            if(kind==3) return {mount[0]+a*x-b*z,mount[1],mount[2]+a*z+b*x};
            if(kind==2) return {mount[0]-a*z,mount[1]+b,mount[2]+a*x};
            return {mount[0]+a*x-b*z,mount[1]+.18f*a,mount[2]+a*z+b*x};
        };
        float half=kind==4?.89f:(kind==3?2.9f:.47f);
        float width=kind==4?.53f:(kind==3?.28f:.27f);
        quad(out,cam,{face(-half,-width),face(half,-width),face(half,width),face(-half,width)},
             uint16_t(0x76e0+(kind==6?1:kind)));
    }
    if (std::hypot(ex-523.f,ez+955.f)>480.f) return;
    // Two tilted four-lens floodlights, on short steel supports inside the pad.
    for (Point origin : {Point{500,22,-946},Point{548,24,-938}}) {
        float dx=522-origin.x, dz=-955-origin.z, length=std::hypot(dx,dz);
        dx/=length; dz/=length;
        auto panel=[&](float side,float height,float offset) -> Point {
            float forward=.71f*offset-.7f*height;
            return {origin.x-dz*side+dx*forward,origin.y+.71f*height+.7f*offset,
                    origin.z+dx*side+dz*forward};
        };
        quad(out,cam,{{{origin.x-.35f,origin.y-8,origin.z},{origin.x+.35f,origin.y-8,origin.z},
                       {origin.x+.35f,origin.y,origin.z},{origin.x-.35f,origin.y,origin.z}}},0x398c);
        quad(out,cam,{panel(-2.35f,-1.65f,0),panel(2.35f,-1.65f,0),
                      panel(2.35f,1.65f,0),panel(-2.35f,1.65f,0)},0x31ab);
        for(float x:{-1.85f,.25f}) for(float y:{-1.3f,.12f})
            quad(out,cam,{panel(x,y,.12f),panel(x+1.60f,y,.12f),
                          panel(x+1.60f,y+1.12f,.12f),panel(x,y+1.12f,.12f)},lamp_bulb);
    }
}
} // namespace nightona::expert
