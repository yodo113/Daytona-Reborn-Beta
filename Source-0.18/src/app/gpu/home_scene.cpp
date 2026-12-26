#include "app/gpu/home_scene.h"

#include "app/gpu/home_shaders_gen.h"

#include <SDL3/SDL_log.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <numbers>
#include <vector>

namespace app {
namespace {

constexpr float tau = 2 * std::numbers::pi_v<float>;
constexpr auto color_format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
constexpr auto depth_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;

struct Vec {
    float x, y, z;
    Vec operator+(Vec b) const { return {x + b.x, y + b.y, z + b.z}; }
    Vec operator-(Vec b) const { return {x - b.x, y - b.y, z - b.z}; }
    Vec operator*(float s) const { return {x * s, y * s, z * s}; }
};

float dot(Vec a, Vec b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
Vec cross(Vec a, Vec b) { return {a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x}; }
Vec unit(Vec v) { return v * (1 / std::sqrt(dot(v, v))); }
struct Vec4 { float x, y, z, w; };
Vec4 pack(Vec v, float w) { return {v.x, v.y, v.z, w}; }

struct Vertex { Vec pos, normal; Vec4 color; };
using Mesh = std::vector<Vertex>;

Vec4 pigment(unsigned rgb, float paint = 0) {
    return {float((rgb >> 16) & 255) / 255, float((rgb >> 8) & 255) / 255, float(rgb & 255) / 255, paint};
}

void tri(Mesh &m, Vec a, Vec b, Vec c, Vec4 color, Vec n) {
    m.insert(m.end(), {{a, n, color}, {b, n, color}, {c, n, color}});
}

void face(Mesh &m, Vec a, Vec b, Vec c, Vec d, Vec4 color) {
    const Vec n = unit(cross(b - a, c - a));
    tri(m, a, b, c, color, n);
    tri(m, a, c, d, color, n);
}

void block(Mesh &m, Vec a, Vec b, Vec4 c) {
    const Vec p{a.x, b.y, a.z}, q{a.x, b.y, b.z}, r{b.x, b.y, a.z};
    const Vec s{a.x, a.y, b.z}, t{b.x, a.y, b.z}, u{b.x, a.y, a.z};
    face(m, p, q, b, r, c);
    face(m, a, s, q, p, c);
    face(m, t, u, r, b, c);
    face(m, s, t, b, q, c);
    face(m, u, a, p, r, c);
}

Vec track(float a) {
    return {32 * std::cos(a) + 2.5f * std::cos(2*a), 0, 19 * std::sin(a) - 2.8f * std::sin(2*a)};
}

Vec tangent(float a) { return unit(track(a + 0.001f) - track(a - 0.001f)); }
Vec lane(float a, float offset, float height) {
    const Vec t = tangent(a);
    return track(a) + Vec{-t.z * offset, height, t.x * offset};
}

void strip(Mesh &m, float a, float b, float lo, float hi, float y, unsigned color) {
    face(m, lane(a, hi, y), lane(b, hi, y), lane(b, lo, y), lane(a, lo, y), pigment(color));
}

void tree(Mesh &m, float x, float z, float h, unsigned tint) {
    block(m, {x - 0.13f, 0, z - 0.13f}, {x + 0.13f, h * 0.6f, z + 0.13f}, pigment(0x82594a));
    for (int layer = 0; layer < 3; ++layer) {
        const float base = h * (0.26f + layer * 0.21f);
        const float radius = h * (0.28f - layer * 0.054f);
        for (int i = 0; i < 6; ++i) {
            const float a = i * tau / 6, b = (i + 1) * tau / 6;
            const Vec p{x + radius * std::cos(a), base, z + radius * std::sin(a)};
            const Vec q{x + radius * std::cos(b), base, z + radius * std::sin(b)};
            const Vec tip{x, base + h * 0.34f, z};
            tri(m, p, tip, q, pigment(tint), unit(cross(tip - p, q - p)));
        }
    }
}

void build_track(Mesh &m) {
    face(m, {-230,-0.06f,-200}, {-230,-0.06f,160}, {230,-0.06f,160}, {230,-0.06f,-200}, pigment(0x85be76));
    for (int i = -14; i < 14; ++i) {
        const float x = i * 6.f;
        face(m, {x,-0.04f,-100}, {x,-0.04f,95}, {x+2.6f,-0.04f,95}, {x+2.6f,-0.04f,-100}, pigment(0x8cc37a));
    }
    constexpr int pieces = 160;
    for (int i = 0; i < pieces; ++i) {
        const float a = i * tau / pieces, b = (i+1) * tau / pieces;
        strip(m, a, b, -6.0f, 6.0f, 0.015f, i % 3 ? 0x666b78 : 0x686e7a);
        strip(m, a, b, -6.55f, -6.0f, 0.065f, (i / 2) % 2 ? 0xf4f5f0 : 0xe9584e);
        strip(m, a, b, 6.0f, 6.55f, 0.065f, (i / 2) % 2 ? 0xf4f5f0 : 0xe9584e);
        if (i % 4 < 2) strip(m, a, b, -0.055f, 0.055f, 0.034f, 0xc9ccd3);
        strip(m, a, b, -5.67f, -5.56f, 0.032f, 0xe7e9ef);
        strip(m, a, b, 5.56f, 5.67f, 0.032f, 0xe7e9ef);
        const float rail = -7.03f;
        face(m, lane(a, rail, 0.28f), lane(b, rail, 0.28f),
             lane(b, rail, 0.89f), lane(a, rail, 0.89f), pigment(0xb8c4cf));
        strip(m, a, b, rail - 0.12f, rail + 0.12f, 0.89f, 0xe9edf6);
        if (i % 4 == 0) {
            const Vec p = lane(a, rail, 0);
            block(m, p + Vec{-0.12f,0,-0.12f}, p + Vec{0.12f,1.02f,0.12f}, pigment(0x9eabb4));
        }
    }
    for (int row = 0; row < 2; ++row)
        for (int i = 0; i < 16; ++i) {
            const float a = 1.80f + row * 0.025f, s = -5.52f + i * 0.69f;
            strip(m, a, a + 0.025f, s, s + 0.69f, 0.041f, (row+i) % 2 ? 0x262c39 : 0xf4f5ed);
        }
    // Grandstand and pit building overlook the back straight.
    for (int i = 0; i < 7; ++i) {
        const float z = -8.8f + i * 0.73f;
        block(m, {-19,0,z}, {12,3.8f - i * 0.45f,z+0.73f}, pigment(i % 2 ? 0xe2eaf1 : 0x87aeda));
    }
    for (int i = 0; i < 7; ++i) {
        const float x = -18.5f + i*5;
        block(m, {x,0,-9.1f}, {x+0.16f,5.5f,-8.94f}, pigment(0xdee6ef));
    }
    block(m, {-20,5.2f,-10}, {13,5.54f,-5}, pigment(0x4571b4));
    block(m, {-20,5.08f,-5.04f}, {13,5.55f,-4.84f}, pigment(0xd95048));
    block(m, {15,0,-7.4f}, {22,2.7f,-2.7f}, pigment(0xefdfc4));
    block(m, {14.7f,2.7f,-7.7f}, {22.3f,2.96f,-2.4f}, pigment(0xeb6c57));
    for (int i = 0; i < 4; ++i)
        block(m, {15.6f+i*1.6f,1.1f,-2.72f}, {16.7f+i*1.6f,2.1f,-2.66f}, pigment(0x4679a1));

    const unsigned greens[] = {0x328c64, 0x4b9f66, 0x63ab67, 0x26745b};
    for (int i = 0; i < 180; ++i) {
        const float a = float((i * 173) % 181) * tau / 181;
        const float offset = -10.5f - float((i * 113) % 89) * 0.17f;
        const Vec p = lane(a, offset, 0);
        if (p.z > 13 && std::abs(p.x) < 26 && i % 5 != 0) continue;
        tree(m, p.x, p.z, 2.5f + float(i % 7)*0.43f, greens[i % 4]);
    }
    for (int i = 0; i < 15; ++i)
        tree(m, -21.f + i * 2.7f, -0.8f + std::sin(float(i)) * 2.4f,
             1.8f + float(i % 4)*0.46f, greens[i % 4]);
}

// A stock car of the early nineties: long flat hood, sloping nose, set-back
// cabin, short deck and lip spoiler. Every shape and number is drawn here;
// nothing comes from the arcade's own data.
constexpr float car_scale = 1.3f; // a little large for the track: the cars are seen from far
struct Livery {
    unsigned number;
    unsigned lower, upper, deck, trim, digits; // sill, flanks, hood and roof, stripe, numbers
};

// A number of thick strokes on the plane (o, right, down): one digit is 0.6 wide, 1 high.
void digits(Mesh &m, unsigned number, Vec o, Vec right, Vec down, Vec4 color) {
    // strokes: top, top left, top right, middle, bottom left, bottom right, bottom
    constexpr unsigned strokes[] = {0x77,0x24,0x5d,0x6d,0x2e,0x6b,0x7b,0x25,0x7f,0x6f};
    constexpr float t = 0.19f, w = 0.6f;
    constexpr float box[7][4] = {{0,0,w,t},{0,0,t,0.5f},{w-t,0,w,0.5f},{0,0.5f-t/2,w,0.5f+t/2},
                                 {0,0.5f,t,1},{w-t,0.5f,w,1},{0,1-t,w,1}};
    const bool two = number > 9;
    for (int k = 0; k < (two ? 2 : 1); ++k) {
        const unsigned mask = strokes[two && k == 0 ? number / 10 : number % 10];
        const float shift = two ? (k == 0 ? -0.68f : 0.08f) : -0.3f;
        for (int i = 0; i < 7; ++i) {
            if (!(mask >> i & 1)) continue;
            const auto at = [&](float x, float y) { return o + right * (x + shift) + down * (y - 0.5f); };
            face(m, at(box[i][0],box[i][3]), at(box[i][2],box[i][3]), at(box[i][2],box[i][1]), at(box[i][0],box[i][1]), color);
        }
    }
}

void build_car(Mesh &m, const Livery &paint) {
    const size_t first = m.size();
    const Vec4 lower = pigment(paint.lower), upper = pigment(paint.upper), deck = pigment(paint.deck);
    const Vec4 trim = pigment(paint.trim), ink = pigment(paint.digits);
    const Vec4 glass = pigment(0x1d2c3d), dark = pigment(0x1b1e26);
    block(m, {-1.13f,0.015f,-2.28f}, {1.13f,0.027f,2.30f}, pigment(0x454853)); // its shadow

    // The body, lofted along its length: sill, flank and deck edges.
    struct Section { float z, sill, sill_y, flank, flank_y, edge, edge_y; };
    constexpr Section body[] = {
        {-2.22f, 0.84f,0.36f, 0.88f,0.66f, 0.80f,0.90f},
        {-1.80f, 0.95f,0.22f, 0.98f,0.68f, 0.84f,0.95f},
        {-0.95f, 0.97f,0.20f, 1.00f,0.66f, 0.86f,0.94f},
        { 0.65f, 0.97f,0.20f, 1.00f,0.63f, 0.86f,0.86f},
        { 1.55f, 0.95f,0.20f, 0.97f,0.62f, 0.82f,0.73f},
        { 2.05f, 0.88f,0.20f, 0.90f,0.45f, 0.72f,0.55f},
        { 2.24f, 0.78f,0.24f, 0.80f,0.36f, 0.64f,0.44f},
    };
    for (size_t i = 0; i + 1 < std::size(body); ++i) {
        const auto &a = body[i], &b = body[i + 1];
        for (float s : {-1.f, 1.f}) {
            const Vec p{s*a.sill,a.sill_y,a.z}, q{s*b.sill,b.sill_y,b.z}, r{s*b.flank,b.flank_y,b.z}, t{s*a.flank,a.flank_y,a.z};
            const Vec u{s*b.edge,b.edge_y,b.z}, v{s*a.edge,a.edge_y,a.z};
            if (s < 0) face(m,p,q,r,t,lower), face(m,t,r,u,v,upper);
            else face(m,q,p,t,r,lower), face(m,r,t,v,u,upper);
        }
        face(m, {-a.edge,a.edge_y,a.z}, {-b.edge,b.edge_y,b.z}, {b.edge,b.edge_y,b.z}, {a.edge,a.edge_y,a.z}, deck);
    }
    const auto &tail = body[0], &nose = body[std::size(body) - 1];
    face(m, {tail.sill,tail.sill_y,tail.z}, {-tail.sill,tail.sill_y,tail.z}, {-tail.flank,tail.flank_y,tail.z}, {tail.flank,tail.flank_y,tail.z}, lower);
    face(m, {tail.flank,tail.flank_y,tail.z}, {-tail.flank,tail.flank_y,tail.z}, {-tail.edge,tail.edge_y,tail.z}, {tail.edge,tail.edge_y,tail.z}, upper);
    face(m, {-nose.sill,nose.sill_y,nose.z}, {nose.sill,nose.sill_y,nose.z}, {nose.flank,nose.flank_y,nose.z}, {-nose.flank,nose.flank_y,nose.z}, dark);
    face(m, {-nose.flank,nose.flank_y,nose.z}, {nose.flank,nose.flank_y,nose.z}, {nose.edge,nose.edge_y,nose.z}, {-nose.edge,nose.edge_y,nose.z}, lower);

    // The cabin: glass all round, body-coloured pillars and roof.
    const Vec a{-0.80f,0.93f,-1.42f}, b{-0.80f,0.85f,0.78f}, c{0.80f,0.85f,0.78f}, d{0.80f,0.93f,-1.42f};
    const Vec A{-0.60f,1.36f,-0.80f}, B{-0.60f,1.36f,0.06f}, C{0.60f,1.36f,0.06f}, D{0.60f,1.36f,-0.80f};
    face(m, A,B,C,D, deck);
    face(m, b,c,C,B, glass);
    face(m, d,a,A,D, glass);
    face(m, a,b,B,A, upper);
    face(m, c,d,D,C, upper);
    for (float s : {-1.f, 1.f}) { // side windows, inside their pillars
        const auto side = [&](float z, float y) { // on the leaning side, just proud of it
            return Vec{s * (0.80f - 0.20f * (y - 0.89f) / 0.47f + 0.012f), y, z};
        };
        const Vec p = side(-1.02f,0.99f), q = side(0.46f,0.96f), r = side(0.02f,1.29f), t = side(-0.74f,1.29f);
        if (s < 0) face(m,p,q,r,t,glass);
        else face(m,q,p,t,r,glass);
    }
    // Pillars at the corners of the windscreen and rear window.
    const auto pillar = [&](Vec from, Vec to, float in) {
        const Vec lift{0,0.012f,from.z > 0 ? 0.012f : -0.012f}, step{in,0,0};
        if ((from.z > 0) == (in > 0)) face(m,from+lift,from+step+lift,to+step+lift,to+lift,upper);
        else face(m,from+step+lift,from+lift,to+lift,to+step+lift,upper);
    };
    pillar(b,B,0.09f), pillar(c,C,-0.09f), pillar(a,A,0.12f), pillar(d,D,-0.12f);

    // Hood stripe, lip spoiler, lamps.
    const auto hood = [](float z) { return z < 1.55f ? 0.86f - (z-0.65f)*0.1444f : 0.73f - (z-1.55f)*0.36f; };
    for (float x : {-0.52f, 0.34f})
        for (int i = 0; i < 2; ++i) {
            const float z0 = i ? 1.55f : 0.82f, z1 = i ? 2.04f : 1.55f;
            face(m, {x,hood(z0)+0.012f,z0}, {x,hood(z1)+0.012f,z1}, {x+0.18f,hood(z1)+0.012f,z1}, {x+0.18f,hood(z0)+0.012f,z0}, trim);
        }
    face(m, {-0.84f,0.94f,-2.06f}, {0.84f,0.94f,-2.06f}, {0.84f,1.14f,-2.24f}, {-0.84f,1.14f,-2.24f}, trim);
    face(m, {0.84f,0.94f,-2.07f}, {-0.84f,0.94f,-2.07f}, {-0.84f,1.14f,-2.25f}, {0.84f,1.14f,-2.25f}, trim);
    for (float x : {-0.76f, 0.44f}) {
        block(m, {x,0.70f,-2.26f}, {x+0.32f,0.82f,-2.14f}, pigment(0xd8302c));
        block(m, {x+0.02f,0.37f,2.20f}, {x+0.30f,0.43f,2.255f}, pigment(0xffffdb));
    }
    // Numbers on the roof and both doors.
    digits(m, paint.number, {0,1.375f,-0.37f}, {-0.62f,0,0}, {0,0,-0.74f}, ink);
    digits(m, paint.number, {-1.012f,0.50f,-0.10f}, {0,0,0.50f}, {0,-0.50f,0}, ink);
    digits(m, paint.number, {1.012f,0.50f,-0.10f}, {0,0,-0.50f}, {0,-0.50f,0}, ink);

    // Wide slicks under dark arches.
    for (float s : {-1.f, 1.f})
        for (float z : {-1.38f, 1.32f}) {
            const auto disc = [&](float x, float y, float radius, unsigned color, float from, float to) {
                for (int i = 0; i < 14; ++i) {
                    const float a0 = from + (to-from) * i / 14, a1 = from + (to-from) * (i+1) / 14;
                    tri(m, {s*x,y,z}, {s*x,y+radius*std::cos(a0),z+radius*std::sin(a0)},
                        {s*x,y+radius*std::cos(a1),z+radius*std::sin(a1)}, pigment(color), {s,0,0});
                }
            };
            disc(1.004f, 0.32f, 0.37f, 0x14161c, -tau/4, tau/4);
            disc(1.030f, 0.32f, 0.32f, 0x262932, 0, tau);
            disc(1.040f, 0.32f, 0.19f, 0xd9b53c, 0, tau);
            disc(1.046f, 0.32f, 0.08f, 0x2b2e36, 0, tau);
            for (int i = 0; i < 14; ++i) { // the tread
                const float a0 = i * tau / 14, a1 = (i+1) * tau / 14;
                const Vec p{s*1.03f,0.32f+0.32f*std::cos(a0),z+0.32f*std::sin(a0)}, q{s*1.03f,0.32f+0.32f*std::cos(a1),z+0.32f*std::sin(a1)};
                const Vec in{-s*0.34f,0,0}, n{0,std::cos((a0+a1)/2),std::sin((a0+a1)/2)};
                tri(m,p,q,q+in,pigment(0x1d2027),n);
                tri(m,p,q+in,p+in,pigment(0x1d2027),n);
            }
        }
    for (size_t i = first; i < m.size(); ++i) m[i].pos = m[i].pos * car_scale;
}

constexpr Livery liveries[] = {
    {41, 0xd8322c, 0xd8322c, 0x2456c4, 0xf5cf2a, 0xf5cf2a}, // red and blue, yellow number
    {77, 0x1f8f5f, 0xf4f1e6, 0x1f8f5f, 0xf4f1e6, 0xf4f1e6},
    {12, 0xf2b01e, 0xf2b01e, 0x23262f, 0xf2b01e, 0xf6f6f0},
    {28, 0xf4f1e6, 0xe2572f, 0xf4f1e6, 0xe2572f, 0x23262f},
    {33, 0x5a3fae, 0xf28bb0, 0x5a3fae, 0xf28bb0, 0xf6f6f0},
    {90, 0x23262f, 0xd8322c, 0xd8322c, 0xf6f6f0, 0xf6f6f0},
    {54, 0x2a9fd6, 0xf6f6f0, 0x2a9fd6, 0xf2b01e, 0xf6f6f0},
    {16, 0x2456c4, 0xf5cf2a, 0xf5cf2a, 0x2456c4, 0x2456c4},
};

template<size_t S, size_t D>
SDL_GPUShader *shader(SDL_GPUDevice *dev, SDL_GPUShaderStage stage, Uint32 uniforms, Uint32 samplers,
                      const unsigned char (&spv)[S], const unsigned char (&dxil)[D], const char *entry) {
    SDL_GPUShaderCreateInfo info{};
    info.stage = stage;
    info.num_uniform_buffers = uniforms;
    info.num_samplers = samplers;
    const auto formats = SDL_GetGPUShaderFormats(dev);
    if (formats & SDL_GPU_SHADERFORMAT_SPIRV) {
        info.format = SDL_GPU_SHADERFORMAT_SPIRV;
        info.code = spv;
        info.code_size = S;
        info.entrypoint = "main";
    } else if (formats & SDL_GPU_SHADERFORMAT_DXIL) {
        info.format = SDL_GPU_SHADERFORMAT_DXIL;
        info.code = dxil;
        info.code_size = D;
        info.entrypoint = entry;
    } else {
        return nullptr;
    }
    return SDL_CreateGPUShader(dev, &info);
}

SDL_GPUGraphicsPipeline *pipeline(SDL_GPUDevice *dev, SDL_GPUShader *vs, SDL_GPUShader *ps,
                                  SDL_GPUTextureFormat format, bool geometry) {
    if (!vs || !ps) return nullptr;
    SDL_GPUVertexBufferDescription stream{0, sizeof(Vertex), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
    SDL_GPUVertexAttribute attrs[] = {
        {0,0,SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3,offsetof(Vertex,pos)},
        {1,0,SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3,offsetof(Vertex,normal)},
        {2,0,SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4,offsetof(Vertex,color)},
    };
    SDL_GPUColorTargetDescription color{};
    color.format = format;
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vs;
    info.fragment_shader = ps;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.target_info.color_target_descriptions = &color;
    info.target_info.num_color_targets = 1;
    if (geometry) {
        info.vertex_input_state = {&stream, 1, attrs, 3};
        info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS;
        info.depth_stencil_state.enable_depth_test = info.depth_stencil_state.enable_depth_write = true;
        info.target_info.depth_stencil_format = depth_format;
        info.target_info.has_depth_stencil_target = true;
    }
    return SDL_CreateGPUGraphicsPipeline(dev, &info);
}

} // namespace

bool HomeScene::init(SDL_GPUDevice *dev, SDL_GPUTextureFormat swap_format) {
    dev_ = dev;
    auto *vs = shader(dev, SDL_GPU_SHADERSTAGE_VERTEX, 2, 0, k_vs_home_spv, k_vs_home_dxil, "vs_home");
    auto *ps = shader(dev, SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0, k_ps_home_spv, k_ps_home_dxil, "ps_home");
    auto *lens_vs = shader(dev, SDL_GPU_SHADERSTAGE_VERTEX, 0, 0, k_vs_lens_spv, k_vs_lens_dxil, "vs_lens");
    auto *lens_ps = shader(dev, SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1, k_ps_lens_spv, k_ps_lens_dxil, "ps_lens");
    world_ = pipeline(dev, vs, ps, color_format, true);
    lens_ = pipeline(dev, lens_vs, lens_ps, swap_format, false);
    for (auto *s : {vs, ps, lens_vs, lens_ps}) if (s) SDL_ReleaseGPUShader(dev, s);
    if (!world_ || !lens_) return false;

    SDL_GPUSamplerCreateInfo sampler{};
    sampler.min_filter = sampler.mag_filter = SDL_GPU_FILTER_LINEAR;
    sampler.address_mode_u = sampler.address_mode_v = sampler.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sampler_ = SDL_CreateGPUSampler(dev, &sampler);
    Mesh mesh;
    build_track(mesh);
    track_vertices_ = Uint32(mesh.size());
    static_assert(std::size(liveries) == cars);
    for (unsigned i = 0; i < cars; ++i) { // the numbers' strokes differ, so do the sizes
        car_first_[i] = Uint32(mesh.size());
        build_car(mesh, liveries[i]);
    }
    car_first_[cars] = Uint32(mesh.size());
    const Uint32 bytes = Uint32(mesh.size() * sizeof(Vertex));
    SDL_GPUBufferCreateInfo vertex_info{SDL_GPU_BUFFERUSAGE_VERTEX, bytes, 0};
    vertices_ = SDL_CreateGPUBuffer(dev, &vertex_info);
    SDL_GPUTransferBufferCreateInfo transfer_info{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, bytes, 0};
    auto *transfer = SDL_CreateGPUTransferBuffer(dev, &transfer_info);
    bool uploaded = false;
    if (sampler_ && vertices_ && transfer) {
        if (void *p = SDL_MapGPUTransferBuffer(dev, transfer, false)) {
            std::memcpy(p, mesh.data(), bytes);
            SDL_UnmapGPUTransferBuffer(dev, transfer);
            if (auto *cmd = SDL_AcquireGPUCommandBuffer(dev)) {
                auto *copy = SDL_BeginGPUCopyPass(cmd);
                SDL_GPUTransferBufferLocation from{transfer,0};
                SDL_GPUBufferRegion to{vertices_,0,bytes};
                SDL_UploadToGPUBuffer(copy, &from, &to, false);
                SDL_EndGPUCopyPass(copy);
                uploaded = SDL_SubmitGPUCommandBuffer(cmd);
            }
        }
    }
    if (transfer) SDL_ReleaseGPUTransferBuffer(dev, transfer);
    return uploaded;
}

bool HomeScene::resize(Uint32 w, Uint32 h) {
    if (w == w_ && h == h_) return color_ && depth_;
    w_ = w;
    h_ = h;
    if (color_) SDL_ReleaseGPUTexture(dev_, color_);
    if (depth_) SDL_ReleaseGPUTexture(dev_, depth_);
    SDL_GPUTextureCreateInfo info{SDL_GPU_TEXTURETYPE_2D, color_format,
        SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, w, h, 1, 1, SDL_GPU_SAMPLECOUNT_1, 0};
    color_ = SDL_CreateGPUTexture(dev_, &info);
    info.format = depth_format;
    info.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
    depth_ = SDL_CreateGPUTexture(dev_, &info);
    if (!color_ || !depth_) SDL_Log("Home scene targets: %s", SDL_GetError());
    return color_ && depth_;
}

bool HomeScene::render(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *swap, Uint32 w, Uint32 h,
                       double seconds, float visibility) {
    if (!resize(w, h)) return false;
    const float t = float(seconds);
    const float drift = std::sin(t * tau / 32);
    const Vec eye{12.f + 13.f * drift, 29.f + 3.f * std::cos(t * tau / 40), 51.f};
    const Vec look{0.f,0.f,8.3f};
    const Vec forward = unit(look - eye), right = unit(cross(forward, {0,1,0})), up = cross(right,forward);
    const float aspect = float(w) / float(h);
    const float shift = std::clamp((aspect - 0.85f) * 0.33f, 0.0f, 0.41f);
    const Vec4 camera[] = {pack(eye,0),pack(right,2.04f/aspect),pack(up,2.04f),pack(forward,shift),
                           {-0.16f,0.67f,0.72f,12.2f}};
    SDL_GPUColorTargetInfo ct{};
    ct.texture = color_;
    ct.clear_color = {0.52f,0.75f,0.84f,1};
    ct.load_op = SDL_GPU_LOADOP_CLEAR;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPUDepthStencilTargetInfo dt{};
    dt.texture = depth_;
    dt.clear_depth = 1;
    dt.load_op = SDL_GPU_LOADOP_CLEAR;
    dt.store_op = SDL_GPU_STOREOP_DONT_CARE;
    auto *pass = SDL_BeginGPURenderPass(cmd, &ct, 1, &dt);
    SDL_BindGPUGraphicsPipeline(pass, world_);
    SDL_GPUBufferBinding binding{vertices_,0};
    SDL_BindGPUVertexBuffers(pass, 0, &binding, 1);
    SDL_PushGPUVertexUniformData(cmd, 0, camera, sizeof camera);
    const Vec4 track_pose[] = {{0,0,0,1},{0,0,0,0}};
    SDL_PushGPUVertexUniformData(cmd, 1, track_pose, sizeof track_pose);
    SDL_DrawGPUPrimitives(pass, track_vertices_, 1, 0, 0);
    for (unsigned i = 0; i < cars; ++i) {
        const float lap = i % 2 ? 16.f : 15.f;
        const float phase = 0.96f + float(i) * 0.77f + float(std::fmod(seconds, lap)) * tau / lap;
        const Vec direction = tangent(phase);
        const Vec4 paint{0, 0, 0, direction.x}; // the paint is in the mesh
        const Vec4 pose[] = {pack(lane(phase, i % 2 ? -2.8f : 2.8f, 0.02f),direction.z),paint};
        SDL_PushGPUVertexUniformData(cmd, 1, pose, sizeof pose);
        SDL_DrawGPUPrimitives(pass, car_first_[i + 1] - car_first_[i], 1, car_first_[i], 0);
    }
    SDL_EndGPURenderPass(pass);
    ct.texture = swap;
    ct.load_op = SDL_GPU_LOADOP_DONT_CARE;
    pass = SDL_BeginGPURenderPass(cmd, &ct, 1, nullptr);
    SDL_BindGPUGraphicsPipeline(pass, lens_);
    const SDL_GPUTextureSamplerBinding sampler{color_,sampler_};
    SDL_BindGPUFragmentSamplers(pass, 0, &sampler, 1);
    const Vec4 lens{aspect,visibility,0,0};
    SDL_PushGPUFragmentUniformData(cmd, 0, &lens, sizeof lens);
    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    SDL_EndGPURenderPass(pass);
    return true;
}

void HomeScene::shutdown() {
    if (!dev_) return;
    if (world_) SDL_ReleaseGPUGraphicsPipeline(dev_, world_);
    if (lens_) SDL_ReleaseGPUGraphicsPipeline(dev_, lens_);
    if (color_) SDL_ReleaseGPUTexture(dev_, color_);
    if (depth_) SDL_ReleaseGPUTexture(dev_, depth_);
    if (sampler_) SDL_ReleaseGPUSampler(dev_, sampler_);
    if (vertices_) SDL_ReleaseGPUBuffer(dev_, vertices_);
    dev_ = nullptr;
}

} // namespace app
