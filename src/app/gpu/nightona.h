#pragma once
#include "runtime/geo.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace nightona {
// Night or day at the process's start; behind the home the demo follows the
// chosen light at once (GpuRenderer::set_night, the only writer).
inline bool &state() {
    static bool on = [] { const char *v = std::getenv("M2_NIGHTONA"); return v && *v == '1'; }();
    return on;
}
inline bool requested() { return state(); }
// Penombre de Beginner, 0..1 (nightona.hlsl nightDim) : 0 = l'eclairage
// d'origine. Le jeu la tient a jour depuis le reglage night_dim.
inline float dim = 0.5f;
struct Pool { float x, y, z, warm; };
// Lighting coverage is independent of whether the course needs an extra mast.
constexpr Pool sites[] = {
    {124,8,-176,1}, {161,8,-168,0}, {196,6,-153,0}, {229,5,-124,1},
    {251,4,-92,0}, {272,3,-56,0}, {288,4,-18,1}, {304,7,17,0},
    {303,8,52,0}, {288,8,85,1}, {269,9,112,0}, {239,8,132,0},
    {203,6,141,1}, {162,6,143,0}, {124,0,144,0.72f}, {88,0,144,0.72f},
    {52,0,144,0.72f}, {16,0,144,0.72f}, {-20,0,144,0.72f}, {-56,0,144,0.72f},
    {-92,0,144,0.72f}, {-128,0,144,0.72f}, {-164,0,144,0.72f}, {-201,0,144,0.72f},
    {-237,0,144,0.72f}, {-273,1,139,0.72f}, {-298,3,120,0.72f}, {-312,3,81,0.72f},
    {-306,3,42,0.72f}, {-279,1,13,0.72f}, {-254,0,-3,0.72f}, {-212,0,-26,0},
    {-180,0,-43,0}, {-145,0,-63,1}, {-110,0,-84,0}, {-74,0,-105,0},
    {-38,0,-126,1}, {-2,0,-146,0}, {33,0,-166,0}, {68,1,-179,1},
    {96,2,-182,0}
};
struct Mast { float x, y, z; unsigned pool; };
// Surveyed outer barrier of the banked turn, with an eight-unit setback.
// All other sections use the existing course furniture.
constexpr Mast masts[] = {
    {120,8,-220,0}, {169,8,-211,1}, {217,6,-186,2},
    {250,5,-151,3}, {279,4,-106,4}, {301,3,-68,5}
};
// Each 40-unit square lists every lamp whose pool can reach it.
constexpr int grid_w=20, grid_h=12;
constexpr float cell_size=40.f, radius=44.f;
constexpr size_t max_sites=48;
static_assert(std::size(sites)<=max_sites);
struct Uniforms {
    float axis[3][4]{};
    float projection[4]{};
    float pool[max_sites][4]{};
    uint32_t grid[grid_h*grid_w][4]{};
    float active{}, time{}, pad[2]{};
    float decor[224][4]{};
    uint32_t decor_grid[24*24]{};
    uint32_t decor_refs[224]{}; // Four byte indices per word, at most four cells per fixture.
    float ground_spots[max_sites][4]{};
};
inline const Uniforms &fixed_lighting() {
    static const Uniforms layout = [] {
        Uniforms u{};
        for (size_t i=0;i<std::size(sites);++i) {
            const Pool &s=sites[i];
            u.pool[i][0]=s.x; u.pool[i][1]=s.y; u.pool[i][2]=s.z;
            u.pool[i][3]=s.warm;
        }
        for (int z=0;z<grid_h;++z) for (int x=0;x<grid_w;++x) {
            const float x0=x*cell_size-400, z0=z*cell_size-240;
            size_t count=0;
            auto &cell=u.grid[z*grid_w+x];
            for (size_t i=0;i<std::size(sites);++i) {
                const auto &s=sites[i];
                float dx=s.x-std::clamp(s.x,x0,x0+cell_size);
                float dz=s.z-std::clamp(s.z,z0,z0+cell_size);
                if (dx*dx+dz*dz>=radius*radius) continue;
                if (count<16) cell[count/4] |= uint32_t(i+1) << ((count%4)*8);
                ++count;
            }
        }
        return u;
    }();
    return layout;
}
inline const rt::GeoPoly *course_camera(const std::vector<rt::GeoPoly> &polys) {
    const rt::GeoPoly *scenery=nullptr;
    for (const auto &p : polys) {
        if (p.window!=1 || p.object_oba<0x800000 || p.object_oba>=0x818000 ||
            p.object_focus_x<=1 || p.object_focus_y<=1) continue;
        if (p.texheader[2]==0x1c00) return &p;
        scenery=&p;
    }
    return scenery;
}
inline void prepare_lights(Uniforms &u, const rt::GeoPoly &cam, float ox, float oy,
                           float sx, float sy) {
    const float *m = cam.object_matrix;
    for (int a = 0; a < 3; ++a) {
        const float *row = m + 3*a;
        std::copy_n(row, 3, u.axis[a]);
        u.axis[a][3] = -(row[0]*m[9] + row[1]*m[10] + row[2]*m[11]);
    }
    u.projection[0] = sx / cam.object_focus_x;
    u.projection[1] = -sy / cam.object_focus_y;
    u.projection[2] = -ox / cam.object_focus_x;
    u.projection[3] = oy / cam.object_focus_y;
}
struct Point { float x,y,z; };
inline void quad(std::vector<rt::GeoPoly> &out, const rt::GeoPoly &camera,
                 const std::array<Point,4> &corners, uint16_t surface) {
    const float *m = camera.object_matrix;
    auto &p = out.emplace_back();
    p.window = camera.window;
    std::copy_n(camera.center,2,p.center);
    std::copy_n(camera.viewport,4,p.viewport);
    p.object_focus_x = camera.object_focus_x;
    p.object_focus_y = camera.object_focus_y;
    p.num_vertices = 4;
    p.local_solid_palette = surface;
    p.luma = 255;
    float distance = 0;
    for (int i=0; i<4; ++i) {
        auto q = corners[i];
        auto &v = p.v[i];
        v = {};
        v.p[1] = (i == 1 || i == 2) ? 8.f : 0.f;
        v.p[2] = i >= 2 ? 8.f : 0.f;
        v.p[0] = m[11]+m[2]*q.x+m[5]*q.y+m[8]*q.z;
        if (v.p[0] <= .15f) { out.pop_back(); return; }
        distance += v.p[0];
        v.x = (m[9]+m[0]*q.x+m[3]*q.y+m[6]*q.z)*camera.object_focus_x;
        v.y = (m[10]+m[1]*q.x+m[4]*q.y+m[7]*q.z)*camera.object_focus_y;
    }
    p.z = rt::Geo::z_sort_value(distance*.25f,camera.object_z_adjust);
}
constexpr uint16_t lamp_bulb = 0x77ff;
// Only the real scenery meshes get accent lighting. The same texture pages
// also appear on unrelated objects and on the cars.
inline int accent(const rt::GeoPoly &p) {
    const auto ob=p.object_oba;
    if (p.window==1 && ob>=0x800000 && ob<0x818000 &&
        p.texheader[2]==0x1a1c && p.texheader[3]==0x8c40) return 24; // amber rail lenses
    if (p.window==1 && p.mobile_key.part &&
        (p.mobile_key.slot ? rt::is_opponent_body_part(p.mobile_key.part) : p.mobile_key.part==0x7d68))
        return 25;
    // The lamp faces and the grandstand share a scenery object on the straight.
    if ((ob==0x801648 || ob==0x80458e) && p.texheader[2]==0x0c97 &&
        p.texheader[3]==0x9580) return 17;
    if (ob==0x8d5bb3) return 20; // rotating die
    if (ob==0x8d5d16 || ob==0x8d5d53 || ob==0x8d5bfa) return 21; // signs
    if (ob==0x80933d || ob==0x80e45b) return 22; // Sonic cliff
    if (ob==0x804a5e || ob==0x805ae5 || ob==0x801648 || ob==0x800d4b)
        return 23; // stadium, garages and pit apron
    return 0;
}
inline void fixtures(std::vector<rt::GeoPoly> &out, const rt::GeoPoly &cam) {
    // Narrow lighting bar on the carrousel support, clear of the moving sign.
    quad(out,cam,{{{304.1f,26.5f,99.f},{323.9f,26.5f,99.f},
                   {323.9f,27.f,99.f},{304.1f,27.f,99.f}}},0x318b);
    for (float x : {305.f,323.f}) {
        quad(out,cam,{{{x-.8f,27.f,98.9f},{x+.8f,27.f,98.9f},
                       {x+1.f,28.25f,98.75f},{x-1.f,28.25f,98.75f}}},0x318b);
        quad(out,cam,{{{x-.82f,28.05f,98.7f},{x+.82f,28.05f,98.7f},
                       {x+.82f,28.4f,99.6f},{x-.82f,28.4f,99.6f}}},lamp_bulb);
    }
    for (const auto &s : masts) {
        const Pool &target = sites[s.pool];
        float dx=target.x-s.x, dz=target.z-s.z, length=std::hypot(dx,dz);
        dx/=length; dz/=length;
        constexpr float top = 18.f;
        auto at=[&](float across,float up,float forward) -> Point {
            return {s.x-dz*across+dx*forward,s.y+up,s.z+dx*across+dz*forward};
        };
        quad(out,cam,{at(-.22f,-4,0),at(.22f,-4,0),at(.16f,top,0),at(-.16f,top,0)},0x39cc);
        quad(out,cam,{at(0,-4,-.22f),at(0,-4,.22f),at(0,top,.16f),at(0,top,-.16f)},0x39cc);
        quad(out,cam,{at(-2.8f,top,0),at(2.8f,top,0),at(2.8f,top+1.8f,.5f),at(-2.8f,top+1.8f,.5f)},0x318b);
        // Experimental shallow housing behind the three existing lamps.
        // Keep the original luminous face, mast, aim and lighting footprint.
        static const bool housings = [] {
            const char *v = std::getenv("M2_LIGHT_HOUSINGS");
            return v && std::strcmp(v, "1") == 0;
        }();
        if (housings) {
            auto housing = [&](float x, float h, float depth) {
                return at(x, top+h, h*(.5f/1.8f)-depth);
            };
            const auto a=housing(-2.8f,0,0), b=housing(2.8f,0,0);
            const auto c=housing(2.8f,1.8f,0), d=housing(-2.8f,1.8f,0);
            const auto e=housing(-2.8f,0,.65f), f=housing(2.8f,0,.65f);
            const auto g=housing(2.8f,1.8f,.65f), h=housing(-2.8f,1.8f,.65f);
            quad(out,cam,{a,e,f,b},0x2108);
            quad(out,cam,{b,f,g,c},0x294a);
            quad(out,cam,{c,g,h,d},0x39cc);
            quad(out,cam,{d,h,e,a},0x294a);
            quad(out,cam,{e,h,g,f},0x2108);
        }
        for (int k=0;k<3;++k) {
            const float x=-2.55f+1.78f*k;
            quad(out,cam,{at(x,top+.26f,.18f),at(x+1.52f,top+.26f,.18f),
                          at(x+1.52f,top+1.52f,.59f),at(x,top+1.52f,.59f)},lamp_bulb);
        }
    }
}
} // namespace nightona
