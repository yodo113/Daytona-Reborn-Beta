#include "aretes.h"
#include "nightona.h"
#include "nightona_canyon.h"
#include "nightona_expert.h"
#include "approach_lenses.h"
#include "nightona_gen.h"
#include "glazing_gen.h"
#include "night_glow_mode.h"
#include "night_lamps_gen.h"
#include "app/choix.h"
#include "colour_chart.h"
#include "app/gpu/gpu_renderer.h"
#include "runtime/course_surface.h"

#include "app/gpu/m2_polygon_material.h"
#include "app/gpu/shaders_gen.h"
#include "app/gpu/dxr_shaders_gen.h"
#include "app/gpu/vraie_profondeur_gen.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdlib>
#include <limits>
#include <numeric>

#include "normales.h"
#include "masque.h"
#include "poster_bytecode.h"
#include "cache_blob.h"
#include "grid_dxil.h"
#include "grid_paint.h"
#include "wall_cache.h"
#include "app/rua.h"
#include <cstdio>
#include "couverture-memoire.h"
#include "magic_light.h"
#include "garage_paint.h"
#include "magic_shaders.h"
#include "night_detail_gen.h"

// Cerisiers en profondeur reelle (vraie_profondeur.hlsl) : profondeur inversee
// kTrueNear / z, la meme que ps_true_depth ; les cerisiers gagnent a egalite
// d'un cheveu (2e-4 relatif, 1 cm a 45 u), assez pour les touffes posees a
// 4 cm au-dessus de la route, trop peu pour passer devant la glissiere.
static constexpr float kTrueNear = 0.05f, kCherryBias = 1.0002f;
// The cars have overlapping paint, glass and decals authored in draw order.
// Undo Geo::z_sort_value for the entire face, preserving ties by submission
// order. A small forward bias keeps wheels from being cut by the road.
static float actor_depth(const rt::GeoPoly &poly) {
    const int exponent = poly.z >> 12;
    const int scale = ((unsigned(poly.object_z_adjust) >> 23) & 255) - 127;
    const float fraction = float(poly.z & 4095) / 4096.f;
    const float z = std::ldexp(exponent ? 1.f + fraction : fraction, scale + std::max(0, exponent - 1));
    return 1.f - 0.25f / std::max(0.27f, 0.8f * z);
}
// In a chase view the arcade contact solver can separate two cars a tick
// after their skins intersect. Keep the nearer car's own painter order
// as one layer while a rear quarter passes through the driver's glass.
static bool chase_contact(std::span<const rt::GeoPoly> polys) {
    const auto driver = std::find_if(polys.begin(), polys.end(), [](const auto &p) {
        return !p.mobile_key.slot && p.mobile_key.part == 0x7d68;
    });
    if (driver == polys.end()) return false;
    const float *m = driver->object_matrix;
    if (std::abs(m[9]) > .1f || m[11] < 3.f || m[11] > 9.f || m[8] < .8f) return false;
    // In chase view the player has a dedicated projection. Terrain in the
    // other projection must not clip its tyres on an imported downhill.
    // Reuse the contact layer for the whole shell, leaving the shadow on
    // the terrain. Keep geometry, view Z and the HUD independent.
    static const bool shield = !std::getenv("RUA_DC_OLD_DEPTH");
    if (shield) return true;
    return std::any_of(polys.begin(), polys.end(), [m](const auto &p) {
        if (!rt::is_opponent_body_part(p.mobile_key.part)) return false;
        const float *other = p.object_matrix;
        const float dz = other[11] - m[11];
        return dz >= -.3f && dz < 3.9f && std::abs(other[9] - m[9]) < 1.85f &&
               std::abs(other[10] - m[10]) < 1.5f;
    });
}
namespace {
// The Expert launch pad shares its texture page between the tank and boosters.
constexpr float tank_x = 523.1115f, tank_z = -959.0224f;
constexpr float tank_bottom = 31.401f, tank_top = 73.357f;
bool external_tank_face(const rt::GeoPoly &poly) {
    if (poly.object_oba != 0xa23436u || poly.source_num_vertices < 3 ||
        (poly.texheader[2] != 0x089eu && poly.texheader[2] != 0x1a9au)) return false;
    for (int i = 0; i < poly.source_num_vertices; ++i) {
        const auto &v = poly.source_v[i];
        const float dx = v[0] - tank_x, dz = v[2] - tank_z;
        if (v[1] < tank_bottom - 0.01f || v[1] > tank_top + 0.01f ||
            dx * dx + dz * dz > 4.22f * 4.22f) return false;
    }
    return true;
}
SDL_GPUBuffer *flower_buffer = nullptr;
bool avenue_atlas_ready=false;
bool load_flowers(SDL_GPUDevice *dev) {
    size_t size=0;
    const char* dir=SDL_GetBasePath();
    if(!dir)return false;
    void* bytes=SDL_LoadFile((std::string(dir)+"sakura-branches.bin").c_str(),&size);
    if(!bytes || size!=5u*87381u*4u){SDL_free(bytes);return false;}
    size_t far_size=0;
    void *far=rt::cherries::density()?SDL_LoadFile((std::string(dir)+"allee-lointaine.bin").c_str(),&far_size):nullptr;
    const bool have_far=far && far_size==std::size(rt::cherries::avenue)*4u*21845u*4u;
    SDL_GPUBufferCreateInfo desc{};desc.usage=SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;desc.size=Uint32(size+(have_far?far_size:0));
    auto* buffer=SDL_CreateGPUBuffer(dev,&desc);
    SDL_GPUTransferBufferCreateInfo stage_desc{};stage_desc.usage=SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;stage_desc.size=desc.size;
    auto* stage=buffer?SDL_CreateGPUTransferBuffer(dev,&stage_desc):nullptr;
    void* dst=stage?SDL_MapGPUTransferBuffer(dev,stage,false):nullptr;
    bool ok=false;
    if(dst){
        std::memcpy(dst,bytes,size);
        if(have_far)std::memcpy(static_cast<uint8_t*>(dst)+size,far,far_size);
        SDL_UnmapGPUTransferBuffer(dev,stage);
        if(auto* cmd=SDL_AcquireGPUCommandBuffer(dev)){
            auto* copy=SDL_BeginGPUCopyPass(cmd);
            SDL_GPUTransferBufferLocation from{stage,0};SDL_GPUBufferRegion to{buffer,0,desc.size};
            SDL_UploadToGPUBuffer(copy,&from,&to,false);SDL_EndGPUCopyPass(copy);
            ok=SDL_SubmitGPUCommandBuffer(cmd);
        }
    }
    SDL_free(far);SDL_free(bytes);
    avenue_atlas_ready=ok && have_far;
    if(stage)SDL_ReleaseGPUTransferBuffer(dev,stage);
    if(ok)flower_buffer=buffer;else if(buffer)SDL_ReleaseGPUBuffer(dev,buffer);
    if(ok)SDL_Log("Expert blossom branch and bark atlas ready (%u bytes)",unsigned(size));
    return ok;
}
SDL_GPUBuffer *poster_buffer = nullptr;
bool load_poster(SDL_GPUDevice *dev) {
    const char *dir = SDL_GetBasePath();
    if (!dir) return false;
    size_t size = 0;
    auto *bytes = SDL_LoadFile((std::string(dir) + "rua-96.bin").c_str(), &size);
    if (!bytes || size != 96u*87381u*4u) { SDL_free(bytes); return false; }
    SDL_GPUBufferCreateInfo bi{};
    bi.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
    bi.size = static_cast<Uint32>(size + chart::texels * sizeof(uint32_t));
    poster_buffer = SDL_CreateGPUBuffer(dev,&bi);
    SDL_GPUTransferBufferCreateInfo ti{};
    ti.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    ti.size = bi.size;
    auto *stage = SDL_CreateGPUTransferBuffer(dev,&ti);
    void *mapped = stage ? SDL_MapGPUTransferBuffer(dev,stage,false) : nullptr;
    bool ok = false;
    if (mapped) {
        std::memcpy(mapped,bytes,size);
        chart::make_texture(static_cast<uint32_t*>(mapped) + size/sizeof(uint32_t));
        SDL_UnmapGPUTransferBuffer(dev,stage);
        auto *cmd = poster_buffer ? SDL_AcquireGPUCommandBuffer(dev) : nullptr;
        if (cmd) {
            auto *cp = SDL_BeginGPUCopyPass(cmd);
            SDL_GPUTransferBufferLocation from{stage,0};
            SDL_GPUBufferRegion to{poster_buffer,0,bi.size};
            SDL_UploadToGPUBuffer(cp,&from,&to,false);
            SDL_EndGPUCopyPass(cp);
            ok = SDL_SubmitGPUCommandBuffer(cmd);
        }
    }
    if (stage) SDL_ReleaseGPUTransferBuffer(dev,stage);
    SDL_free(bytes);
    return ok;
}
}
static constexpr bool geometric_light(){return true;}
namespace app {

namespace {

inline uint16_t le16(const uint8_t *base, uint32_t index) { return uint16_t(base[index * 2] | base[index * 2 + 1] << 8); }

// The player's car: a keyed mobile part outside the opponents' slots
// (MobileIdentity: body 0x7d68, glass 0x7d94, wheels 0x78b4, 0x810c...), on
// Revision A. Its camera is no test: on Beginner the main one draws it.
inline bool player_car(const rt::GeoPoly &poly) { return poly.mobile_key.part && !poly.mobile_key.slot; }
inline bool road_decal(const rt::GeoPoly &poly) {
    static const bool on = [] { const char *v = std::getenv("M2_DXR_DECALS"); return !(v && v[0] == '0'); }();
    if (!on || poly.texheader[2] != 0x1a18 || poly.texheader[3] != 0x8f00) return false;
    if (poly.num_vertices < 3 || poly.object_focus_x <= 0.0f || poly.object_focus_y <= 0.0f) return false;
    float p[3][3];
    for (int k = 0; k < 3; ++k)
        p[k][0] = poly.v[k].x / poly.object_focus_x, p[k][1] = poly.v[k].y / poly.object_focus_y, p[k][2] = poly.v[k].p[0];
    const float a[3] = {p[1][0] - p[0][0], p[1][1] - p[0][1], p[1][2] - p[0][2]};
    const float b[3] = {p[2][0] - p[0][0], p[2][1] - p[0][1], p[2][2] - p[0][2]};
    const float n[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    const float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (!(len > 0.0f) || std::fabs(n[1]) <= 0.85f * len) return false;
    // the eye above its plane (normal turned up): a far mark can project
    // above the screen centre, so its corners' heights are no test
    const float up = n[1] > 0.0f ? 1.0f : -1.0f;
    return up * (n[0] * p[0][0] + n[1] * p[0][1] + n[2] * p[0][2]) < 0.0f;
}
inline bool keep_game_shadow() {
    static const bool keep = [] { const char *v = std::getenv("M2_DXR_KEEP_GAME_SHADOW"); return v && v[0] == '1'; }();
    return keep;
}
// Revision A draws separate flat shadow models for the player and the field.
// Body, wheel and cockpit solids can use the very same palette entry.
inline bool painted_vehicle_shadow(const rt::GeoPoly &poly) {
    constexpr uint32_t player_shadow = 0x8d7ab7u;
    constexpr uint32_t opponent_shadow = 0x8d9e42u;
    return (poly.object_oba == player_shadow || poly.object_oba == opponent_shadow) &&
           ((poly.texheader[0] >> 13) & 3) == 0 && poly.texheader[2] == 0 &&
           poly.texheader[3] == 0x0040 && !keep_game_shadow();
}
// M2_DXR_CAR_GLASS=0: the player's car's cut-outs (windows) stay holes for the sun.
inline bool car_glass_on() {
    static const bool on = [] { const char *v = std::getenv("M2_DXR_CAR_GLASS"); return !(v && v[0] == '0'); }();
    return on;
}

#include "glazing.h"

constexpr uint32_t kSheetWords = 0x80000;                 // one texture sheet (VideoMem tex0, tex1)
constexpr uint32_t kTexramBytes = kSheetWords * 4 * 2;    // both sheets
constexpr uint32_t kLumaBytes = 0x20000;                  // luma RAM (one entry per dword)
constexpr uint32_t kXlatEntries = 0x6000;                 // colour translation (0xc000 bytes of u16)
constexpr uint32_t kTilePixBytes = 4 * 512 * 512 * 2;     // the four tilemap pixmaps, a u16 per pixel
constexpr uint32_t kSkyBytes = uint32_t(rt::Video::kSkyW) * rt::Video::kSkyH * 2; // the sky panorama, after them
constexpr uint32_t kTileHeader = 16;                      // m2.hlsl tiledata: header, pens, tile words
constexpr uint32_t kTileDataWords = kTileHeader + rt::Video::kGpuPens + rt::Video::kGpuTileWords / 2;

} // namespace

SDL_GPUShader *GpuRenderer::shader(const unsigned char *spv, size_t spv_len, const unsigned char *dxil, size_t dxil_len,
                                   const char *msl, const char *dxil_entry, SDL_GPUShaderStage stage, int uniforms,
                                   int samplers, int storage_buffers) {
    SDL_GPUShaderCreateInfo si{};
    si.stage = stage;
    si.num_uniform_buffers = Uint32(uniforms);
    si.num_samplers = Uint32(samplers);
    si.num_storage_buffers = Uint32(storage_buffers);
    const SDL_GPUShaderFormat formats = SDL_GetGPUShaderFormats(dev_);
    if (formats & SDL_GPU_SHADERFORMAT_SPIRV) {
        si.format = SDL_GPU_SHADERFORMAT_SPIRV, si.code = spv, si.code_size = spv_len, si.entrypoint = "main";
    } else if (formats & SDL_GPU_SHADERFORMAT_DXIL) {
        si.format = SDL_GPU_SHADERFORMAT_DXIL, si.code = dxil, si.code_size = dxil_len, si.entrypoint = dxil_entry;
    } else if (formats & SDL_GPU_SHADERFORMAT_MSL) {
        si.format = SDL_GPU_SHADERFORMAT_MSL, si.code = reinterpret_cast<const Uint8 *>(msl),
        si.code_size = std::strlen(msl), si.entrypoint = "main0";
    } else {
        error_ = "no supported shader format (SPIR-V, DXIL or MSL)";
        return nullptr;
    }
    SDL_GPUShader *s = SDL_CreateGPUShader(dev_, &si);
    if (!s) error_ = std::string("SDL_CreateGPUShader: ") + SDL_GetError();
    return s;
}

void GpuRenderer::set_surface_sun(const std::array<float,3>& light, float diameter_degrees) {
    for (size_t axis = 0; axis < light.size(); ++axis)
        sun_direction_[axis] = -light[axis];
    sun_disc_limit_ = std::hypot(light[0],light[1],light[2]) * std::sin(diameter_degrees * 0.00872664626f);
}

// The pipelines that draw the scene: by day, or by night (Direct3D 12).
bool GpuRenderer::make_scene_pipes(bool night) {
    const SDL_GPUTextureFormat format = frame_format_;
    const auto formats = SDL_GetGPUShaderFormats(dev_);
    const bool use_dxil = (formats & SDL_GPU_SHADERFORMAT_DXIL) && !(formats & SDL_GPU_SHADERFORMAT_SPIRV);
    SDL_GPUShader *vs_poly = shader(k_vs_poly_spv, sizeof k_vs_poly_spv, (night && !glass_) ? k_vs_poly_dxil : paint_vs, (night && !glass_) ? sizeof k_vs_poly_dxil : sizeof paint_vs,
                                    k_vs_poly_msl, "vs_poly", SDL_GPU_SHADERSTAGE_VERTEX, 1, 0);
    auto polygon_shader = [&](const unsigned char *code, size_t bytes) {
        return shader(k_ps_poly_spv, sizeof k_ps_poly_spv, code, bytes, k_ps_poly_msl, "ps_poly",
                      SDL_GPU_SHADERSTAGE_FRAGMENT, night ? 1 : 0, 0, wall_mips::buffer ? 6 : 4);
    };
    SDL_GPUShader *ps_poly = nullptr;
    if (glass_ && use_dxil && wall_mips::buffer) {
        const bool lamps = night && app::night_glow_mode() == app::GlowMode::SoftHaloAndLamps;
        const auto *code = night ? (lamps ? mf_glass_lamps : mf_glass_night) : magic_day;
        const size_t bytes = night ? (lamps ? sizeof mf_glass_lamps : sizeof mf_glass_night) : sizeof magic_day;
        ps_poly = shader(nullptr, 0, code, bytes, nullptr, "ps_poly", SDL_GPU_SHADERSTAGE_FRAGMENT, night ? 2 : 1, 0, 6);
        if (!ps_poly) {
            if (vs_poly) SDL_ReleaseGPUShader(dev_,vs_poly);
            return false;
        }
    }
    if (!ps_poly && night && app::night_glow_mode() == app::GlowMode::SoftHaloAndLamps) {
        ps_poly = polygon_shader(mf_lamps, sizeof mf_lamps);
        std::printf("daytona: soft lamps %s\n", ps_poly ? "active" : "unavailable, using reference");
    }
    if (!ps_poly) {
        if (night) ps_poly = polygon_shader(mf_night, sizeof mf_night);
        else if (wall_mips::buffer) ps_poly = polygon_shader(magic_plain, sizeof magic_plain);
        else ps_poly = polygon_shader(filtered_dxil, sizeof filtered_dxil);
    }
    SDL_GPUShader *vs_quad = shader(k_vs_quad_spv, sizeof k_vs_quad_spv, k_vs_quad_dxil, sizeof k_vs_quad_dxil,
                                    k_vs_quad_msl, "vs_quad", SDL_GPU_SHADERSTAGE_VERTEX, 1, 0);
    SDL_GPUShader *ps_quad = shader(k_ps_quad_spv, sizeof k_ps_quad_spv, k_ps_quad_dxil, sizeof k_ps_quad_dxil,
                                    k_ps_quad_msl, "ps_quad", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);
    SDL_GPUShader *ps_back = shader(k_ps_tiles_back_spv, sizeof k_ps_tiles_back_spv, night ? night_ps_tiles_back : k_ps_tiles_back_dxil,
                                    night ? sizeof night_ps_tiles_back : sizeof k_ps_tiles_back_dxil, k_ps_tiles_back_msl, "ps_tiles_back",
                                    SDL_GPU_SHADERSTAGE_FRAGMENT, night ? 1 : 0, 0, 2);
    SDL_GPUShader *ps_front = shader(k_ps_tiles_front_spv, sizeof k_ps_tiles_front_spv, k_ps_tiles_front_dxil,
                                     sizeof k_ps_tiles_front_dxil, k_ps_tiles_front_msl, "ps_tiles_front",
                                     SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0, 2);
    if (!vs_poly || !ps_poly || !vs_quad || !ps_quad || !ps_back || !ps_front) {
        for (SDL_GPUShader *s : {vs_poly, ps_poly, vs_quad, ps_quad, ps_back, ps_front})
            if (s) SDL_ReleaseGPUShader(dev_, s);
        return false;
    }

    SDL_GPUColorTargetDescription color{};
    color.format = format;

    // Polygons: position, depth (draw order), 1/z u/z v/z, colour, texture state.
    SDL_GPUVertexBufferDescription pvb{};
    pvb.slot = 0;
    pvb.pitch = sizeof(PolyVertex);
    pvb.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
    SDL_GPUVertexAttribute pattr[6] = {
        {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, Uint32(offsetof(PolyVertex, x))},
        {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT, Uint32(offsetof(PolyVertex, depth))},
        {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, Uint32(offsetof(PolyVertex, ooz))},
        {3, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, Uint32(offsetof(PolyVertex, r))},
        {4, 0, SDL_GPU_VERTEXELEMENTFORMAT_UINT4, Uint32(offsetof(PolyVertex, info))},
        {5, 0, SDL_GPU_VERTEXELEMENTFORMAT_UINT2, Uint32(offsetof(PolyVertex, more))},
    };
    SDL_GPUGraphicsPipelineCreateInfo pi{};
    pi.vertex_shader = vs_poly;
    pi.fragment_shader = ps_poly;
    pi.vertex_input_state.vertex_buffer_descriptions = &pvb;
    pi.vertex_input_state.num_vertex_buffers = 1;
    pi.vertex_input_state.vertex_attributes = pattr;
    pi.vertex_input_state.num_vertex_attributes = 6;
    pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pi.depth_stencil_state.enable_depth_test = true;
    pi.depth_stencil_state.enable_depth_write = true;
    pi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS; // earlier in the order wins
    pi.target_info.color_target_descriptions = &color;
    pi.target_info.num_color_targets = 1;
#if defined(M2_EXTRA_COURSES)
    if (SDL_GPUTextureSupportsFormat(dev_, SDL_GPU_TEXTUREFORMAT_D32_FLOAT, SDL_GPU_TEXTURETYPE_2D,
                                     SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET))
        main_depth_format_ = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
#endif
    pi.target_info.depth_stencil_format = main_depth_format_;
    pi.target_info.has_depth_stencil_target = true;
    poly_pipe_ = SDL_CreateGPUGraphicsPipeline(dev_, &pi);
    if (use_dxil && SDL_GPUTextureSupportsFormat(dev_, SDL_GPU_TEXTUREFORMAT_D32_FLOAT, SDL_GPU_TEXTURETYPE_2D,
                                                 SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET)) {
        // Cerisiers en profondeur reelle : la meme couleur, contre le tampon D32 inverse.
        pi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_GREATER;
        pi.target_info.depth_stencil_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
        cherry_pipe_ = SDL_CreateGPUGraphicsPipeline(dev_, &pi);
        pi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS;
        pi.target_info.depth_stencil_format = main_depth_format_;
    }

    // Layers: a textured quad; no depth test.
    SDL_GPUVertexBufferDescription qvb{};
    qvb.slot = 0;
    qvb.pitch = sizeof(QuadVertex);
    qvb.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
    SDL_GPUVertexAttribute qattr[2] = {
        {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, Uint32(offsetof(QuadVertex, x))},
        {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, Uint32(offsetof(QuadVertex, u))},
    };
    SDL_GPUGraphicsPipelineCreateInfo qi{};
    qi.vertex_shader = vs_quad;
    qi.fragment_shader = ps_quad;
    qi.vertex_input_state.vertex_buffer_descriptions = &qvb;
    qi.vertex_input_state.num_vertex_buffers = 1;
    qi.vertex_input_state.vertex_attributes = qattr;
    qi.vertex_input_state.num_vertex_attributes = 2;
    qi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    qi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    qi.target_info.color_target_descriptions = &color;
    qi.target_info.num_color_targets = 1;
    qi.target_info.depth_stencil_format = main_depth_format_;
    qi.target_info.has_depth_stencil_target = true; // same pass as the polygons
    // De nuit, les couches avant (HUD) laissent alpha 0 sur l'image : les
    // halos (night_glow.h) ne naissent que du decor et des voitures. La passe
    // des halos remet l'alpha a 1. Le ciel et le decor gardent alpha 1.
    SDL_GPUColorTargetDescription hud_color = color;
    if (night) {
        hud_color.blend_state.enable_blend = true;
        hud_color.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        hud_color.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        hud_color.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
        hud_color.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        hud_color.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        hud_color.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    }
    qi.target_info.color_target_descriptions = &hud_color;
    quad_pipe_ = SDL_CreateGPUGraphicsPipeline(dev_, &qi);
    // Tilemap layers: the same quad, composed per pixel.
    qi.target_info.color_target_descriptions = &color;
    qi.fragment_shader = ps_back;
    back_pipe_ = SDL_CreateGPUGraphicsPipeline(dev_, &qi);
    qi.target_info.color_target_descriptions = &hud_color;
    qi.fragment_shader = ps_front;
    front_pipe_ = SDL_CreateGPUGraphicsPipeline(dev_, &qi);
    qi.target_info.color_target_descriptions = &color;

    for (SDL_GPUShader *s : {vs_poly, ps_poly, vs_quad, ps_quad, ps_back, ps_front}) SDL_ReleaseGPUShader(dev_, s);
    if (!poly_pipe_ || !quad_pipe_ || !back_pipe_ || !front_pipe_) {
        error_ = std::string("SDL_CreateGPUGraphicsPipeline: ") + SDL_GetError();
        return false;
    }
    return true;
}

void GpuRenderer::release(ScenePipes &pipes) {
    for (SDL_GPUGraphicsPipeline **p : {&pipes.poly, &pipes.quad, &pipes.back, &pipes.front, &pipes.cherry})
        if (*p) SDL_ReleaseGPUGraphicsPipeline(dev_, *p), *p = nullptr;
}

bool GpuRenderer::set_night(bool on) {
    if (on == night_) return true;
    if (!ok() || !wall_mips::buffer) return false; // the night's shaders are Direct3D 12's
    const ScenePipes now{poly_pipe_, quad_pipe_, back_pipe_, front_pipe_, cherry_pipe_};
    const auto use = [this](const ScenePipes &p) {
        poly_pipe_ = p.poly, quad_pipe_ = p.quad, back_pipe_ = p.back, front_pipe_ = p.front, cherry_pipe_ = p.cherry;
    };
    use(other_pipes_);
    if (!poly_pipe_ && !make_scene_pipes(on)) {
        ScenePipes partial{poly_pipe_, quad_pipe_, back_pipe_, front_pipe_, cherry_pipe_};
        release(partial);
        use(now);
        return false;
    }
    other_pipes_ = now;
    nightona::state() = night_ = on;
    return true;
}

bool GpuRenderer::init(SDL_GPUDevice *dev, SDL_GPUTextureFormat format) {
    dev_ = dev;
    frame_format_ = format;
    auto formats = SDL_GetGPUShaderFormats(dev_);
    const bool use_dxil = (formats & SDL_GPU_SHADERFORMAT_DXIL) && !(formats & SDL_GPU_SHADERFORMAT_SPIRV);
    const bool night = use_dxil && nightona::requested();
    if(use_dxil){
        SDL_GPUBufferCreateInfo ci{};ci.usage=SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;ci.size=wall_mips::bytes;
        wall_mips::buffer=SDL_CreateGPUBuffer(dev_,&ci);
        if(!wall_mips::buffer)return false;
    }
    if(use_dxil && rt::cherries::density() && !load_flowers(dev_))
        SDL_Log("Cherry branch atlas unavailable; using the course trees.");
    if (use_dxil && !load_poster(dev_)) {
        if (poster_buffer) SDL_ReleaseGPUBuffer(dev_,poster_buffer);
        poster_buffer = nullptr;
        SDL_Log("RUA artwork unavailable; displaying the original billboard.");
    }
    for (int i = 0; i < 256; i++) // the rasterizer's gamma (MAME video_start)
        gamma_[i] = uint8_t(std::max((double(i) - 64.0) * 255.0 / 191.0, 0.0));

    glass_ = glass_ && use_dxil && wall_mips::buffer;
    const auto glass_fallback = [&]() {
        if (!glass_) return false;
        ScenePipes incomplete{poly_pipe_,quad_pipe_,back_pipe_,front_pipe_,cherry_pipe_};
        release(incomplete);
        poly_pipe_=quad_pipe_=back_pipe_=front_pipe_=cherry_pipe_=nullptr;
        glass_=false;
        std::printf("Glass reflections unavailable. Retrying original surfaces. %s\n",error_.c_str());
        return make_scene_pipes(night);
    };
    if (!make_scene_pipes(night) && !glass_fallback()) {
        shutdown();
        return false;
    }
    night_ = night;
    if (glass_) std::printf("Rear glass pipeline ready (%s)\n", night ? "night" : "day");

    SDL_GPUSamplerCreateInfo smp{}; // layers are drawn 1:1: nearest
    smp.min_filter = smp.mag_filter = SDL_GPU_FILTER_NEAREST;
    smp.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    smp.address_mode_u = smp.address_mode_v = smp.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sampler_ = SDL_CreateGPUSampler(dev_, &smp);

    SDL_GPUBufferCreateInfo qb{};
    qb.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
    qb.size = sizeof(QuadVertex) * 6;
    qbuf_ = SDL_CreateGPUBuffer(dev_, &qb);
    SDL_GPUBufferCreateInfo sb{};
    sb.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
    sb.size = kTexramBytes;
    texram_ = SDL_CreateGPUBuffer(dev_, &sb);
    if (const char *directory = std::getenv("M2_OPPONENT_BODIES"); directory && *directory) {
        if (opponent_bodies_.load(directory)) {
            sb.size = OpponentBodies::atlas_bytes;
            opponent_atlas_ = SDL_CreateGPUBuffer(dev_, &sb);
        }
        std::fprintf(stderr, "daytona: local opponent bodies %s\n",
                     opponent_atlas_ ? "loaded" : "unavailable, keeping original bodies");
    }
    sb.size = kLumaBytes;
    luma_ = SDL_CreateGPUBuffer(dev_, &sb);
    sb.size = kXlatEntries * 4;
    xlat_ = SDL_CreateGPUBuffer(dev_, &sb);
    sb.size = kTilePixBytes + kSkyBytes;
    tilepix_ = SDL_CreateGPUBuffer(dev_, &sb);
    sb.size = kTileDataWords * 4;
    tiledata_ = SDL_CreateGPUBuffer(dev_, &sb);
    if (!sampler_ || !qbuf_ || !texram_ || !luma_ || !xlat_ || !tilepix_ || !tiledata_) {
        error_ = std::string("SDL_GPU setup: ") + SDL_GetError();
        shutdown();
        return false;
    }
    return true;
}

void GpuRenderer::shutdown() {
    if (!dev_) return;
    if(flower_buffer){SDL_ReleaseGPUBuffer(dev_,flower_buffer);flower_buffer=nullptr;}
    if(wall_mips::buffer){ 
        SDL_ReleaseGPUBuffer(dev_,wall_mips::buffer);wall_mips::buffer=nullptr;wall_mips::ready=false; }
    if (poster_buffer) { SDL_ReleaseGPUBuffer(dev_,poster_buffer); poster_buffer=nullptr; }
    release(other_pipes_);
    if (poly_pipe_) SDL_ReleaseGPUGraphicsPipeline(dev_, poly_pipe_), poly_pipe_ = nullptr;
    for (SDL_GPUGraphicsPipeline **p : {&quad_pipe_, &back_pipe_, &front_pipe_})
        if (*p) SDL_ReleaseGPUGraphicsPipeline(dev_, *p), *p = nullptr;
    if (sampler_) SDL_ReleaseGPUSampler(dev_, sampler_), sampler_ = nullptr;
    for (SDL_GPUGraphicsPipeline **p : {&z_pipe_, &z_front_pipe_, &z_quad_pipe_, &shade_pipe_, &car_z_pipe_,
                                        &cherry_pipe_, &cherry_z_pipe_, &true_depth_pipe_, &view_depth_pipe_})
        if (*p) SDL_ReleaseGPUGraphicsPipeline(dev_, *p), *p = nullptr;
    if (true_depth_) SDL_ReleaseGPUTexture(dev_, true_depth_), true_depth_ = nullptr;
    true_depth_w_ = true_depth_h_ = 0;
    if (view_z_) SDL_ReleaseGPUTexture(dev_, view_z_), view_z_ = nullptr;
    if (light_) SDL_ReleaseGPUTexture(dev_, light_), light_ = nullptr;
    shadows_ = shadow_ready_ = false;
    shadow_frame_ = ShadowFrame{};
    if (front_) SDL_ReleaseGPUTexture(dev_, front_), front_ = nullptr;
    if (depth_) SDL_ReleaseGPUTexture(dev_, depth_), depth_ = nullptr;
    if (vbuf_) SDL_ReleaseGPUBuffer(dev_, vbuf_), vbuf_ = nullptr;
    if (qbuf_) SDL_ReleaseGPUBuffer(dev_, qbuf_), qbuf_ = nullptr;
    for (SDL_GPUBuffer **b : {&texram_, &luma_, &xlat_, &tilepix_, &tiledata_, &opponent_atlas_})
        if (*b) SDL_ReleaseGPUBuffer(dev_, *b), *b = nullptr;
    texram_generation_ = ~0ull;
    opponent_atlas_uploaded_ = false;
    garage_shell_ = {};
    tile_instance_ = 0;
    if (upload_) SDL_ReleaseGPUTransferBuffer(dev_, upload_), upload_ = nullptr;
    vbuf_size_ = upload_size_ = 0;
    depth_w_ = depth_h_ = front_w_ = front_h_ = 0;
}

// Textures and buffers big enough for this frame.
bool GpuRenderer::ensure(int w, int h, int pixel_w, int pixel_h, uint32_t vert_bytes) {
    SDL_GPUTextureCreateInfo ti{};
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.layer_count_or_depth = 1;
    ti.num_levels = 1;
    if (w != front_w_ || h != front_h_) {
        if (front_) SDL_ReleaseGPUTexture(dev_, front_), front_ = nullptr;
        ti.width = Uint32(w);
        ti.height = Uint32(h);
        ti.format = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM; // the layers' 0xAARRGGBB words
        ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
        front_ = SDL_CreateGPUTexture(dev_, &ti);
        if (!front_) return false;
        front_w_ = w, front_h_ = h;
    }
    if (pixel_w != depth_w_ || pixel_h != depth_h_) {
        if (depth_) SDL_ReleaseGPUTexture(dev_, depth_), depth_ = nullptr;
        ti.width = Uint32(pixel_w);
        ti.height = Uint32(pixel_h);
        ti.format = main_depth_format_;
        ti.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
        depth_ = SDL_CreateGPUTexture(dev_, &ti);
        if (!depth_) return false;
        depth_w_ = pixel_w, depth_h_ = pixel_h;
    }
    if (vert_bytes > vbuf_size_) {
        if (vbuf_) SDL_ReleaseGPUBuffer(dev_, vbuf_);
        vbuf_size_ = std::max<uint32_t>(vert_bytes, 1u << 20) * 2;
        SDL_GPUBufferCreateInfo bi{};
        bi.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
        bi.size = vbuf_size_;
        vbuf_ = SDL_CreateGPUBuffer(dev_, &bi);
        if (!vbuf_) return false;
    }
    const uint32_t need = uint32_t(w) * uint32_t(h) * 4 + uint32_t(sizeof(QuadVertex) * 6) + vert_bytes +
                          kTexramBytes + kLumaBytes + kXlatEntries * 4 + kTilePixBytes + kSkyBytes + kTileDataWords * 4 + wall_mips::bytes + (opponent_atlas_ && !opponent_atlas_uploaded_ ? garage_shell_.bytes() : 0);
    if (need > upload_size_) {
        if (upload_) SDL_ReleaseGPUTransferBuffer(dev_, upload_);
        upload_size_ = need * 2;
        SDL_GPUTransferBufferCreateInfo tb{};
        tb.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        tb.size = upload_size_;
        upload_ = SDL_CreateGPUTransferBuffer(dev_, &tb);
        if (!upload_) return false;
    }
    return true;
}

// The polygons as triangles, in the rasterizer's order, batched by clip rectangle.
void GpuRenderer::build(const rt::Video &video, int w, int h, int scale, bool sharp_textures,
                        const std::vector<rt::GeoPoly> &polys) {
    if (triangles_) terrain_edge::observe(polys);
    verts_.clear();
    batches_.clear();
    fixed_opaque_begin_ = ~0u;
    std::vector<unsigned char> vehicle_by_source;
    std::vector<unsigned> vehicle_indices;
    if (triangles_) triangles_->clear();
    cameras_.clear();
    shadow_polys_.clear();
    z_draws_.clear();
    car_z_draws_.clear();
    overlay_draws_.clear();
    cherry_deferred_ = false;
    cherry_batch_begin_ = cherry_vert_begin_ = ~0u;
    cutout_xyz_.clear();
    cutout_records_.clear();
    main_camera_ = car_camera_ = ~0u;
    const rt::VideoMem &mem = video.gpu_mem();
    const int windows = video.gpu_windows();
    // widescreen: the screen is `margin` wider on each side; x shifts by it
    const int margin = (w - rt::Video::W) / 2;
    const int crtc_x = video.crtc_x() + margin, crtc_y = video.crtc_y(), render_x = video.render_x() + margin,
              render_y = video.render_y();
    // HUD at the edges: the condition panel's own quads (its z, inside its box) move
    const int hud_dx = video.gpu_hud_shift();
    const float *hud_box = video.raster().hud_box();
    const uint16_t hud_z = video.raster().hud_z();
    if (polys.empty() || !mem.palram || !mem.colorxlat) return;
    // internal resolution: the mip level the rasterizer picks from z, less
    // log2(scale) (its levels are 128 units of fast_log2)
    const int lod_bias = int(std::lround(128.0 * std::log2(double(scale))));

    // Raster::render: windows from the last down to 0, low z first, newest first within z.
    static const bool pool = [] {
        const char *v = std::getenv("M2_REUSE_FIXTURES");
        return v && std::strcmp(v, "1") == 0;
    }();
    static const char *mode = std::getenv("M2_PACKED_ORDER");
    static const bool packed = mode && std::strcmp(mode, "1") == 0;
    static const bool validate = mode && std::strcmp(mode, "check") == 0;
    std::vector<rt::GeoPoly> temp;
    auto &fixtures = (pool || (glass_ && nightona::requested())) ? night_fixtures_ : temp;
    fixtures.clear();
    const bool lit_course = nightona::requested() && rua::beginner;
    const bool lit_canyon = nightona::requested() && rt::Geo::scenery_course()==1;
    const bool lit_expert = nightona::requested() && rt::Geo::scenery_course()==2;
    const auto *expert_camera=lit_expert ? nightona::expert::camera(polys) : nullptr;
    static std::vector<uint32_t> canyon_boats;
    if (lit_canyon) nightona::canyon::boats(canyon_boats,polys); else canyon_boats.clear();
    if (lit_course)
        if (const auto *cam = nightona::course_camera(polys)) nightona::fixtures(fixtures, *cam);
    if (expert_camera) nightona::expert::pad_fixtures(fixtures,*expert_camera,polys);
    service_light_={};
    if(lit_course || lit_canyon || lit_expert) {
        const auto *cam=lit_expert?expert_camera:lit_canyon?nightona::canyon::camera(polys):nightona::course_camera(polys);
        if(cam){
            if(lit_expert)nightona::lit_approach(fixtures,*cam,service_light_,nightona::seaside_lane,.84f);
            else if(lit_canyon)nightona::lit_approach(fixtures,*cam,service_light_,nightona::canyon_lane,.38f);
            else nightona::lit_approach(fixtures,*cam,service_light_,nightona::speedway_lane,1.f);
            nightona::pit_fixtures(fixtures,*cam,nightona::service_bays[lit_expert?2:lit_canyon?1:0],polys,service_light_);
        }
    }
    const auto &blossoms = cherry_grove_.drawn();
    const size_t first_blossom=polys.size()+fixtures.size();
    // M2_EXPERT_PROFONDEUR_REELLE=1 : les faces des cerisiers (bois, bouquets,
    // petales en vol, touffes au sol) quittent l'ordre du peintre. Triees en
    // dernier, dans leurs propres lots, elles sont tracees apres le decor
    // contre sa profondeur reelle (render). Il faut les ombres DXR (la passe
    // de z de vue) ; sans elles, l'ordre du peintre reste.
    static const bool true_depth_wanted = [] {
        const char *v = std::getenv("M2_EXPERT_PROFONDEUR_REELLE");
        return v && v[0] == '1';
    }();
    cherry_deferred_ = true_depth_wanted && shadows_ && triangles_ && cherry_pipe_ && cherry_z_pipe_ &&
                       true_depth_pipe_ && view_depth_pipe_ && !blossoms.empty();
    const auto polygon = [&](size_t index) -> const rt::GeoPoly & {
        if(index<polys.size()) return polys[index];
        return index<first_blossom ? fixtures[index-polys.size()] : blossoms[index-first_blossom];
    };
    auto reference = [&] {
        order_.resize(first_blossom + blossoms.size());
        std::iota(order_.begin(), order_.end(), size_t(0));
        std::sort(order_.begin(), order_.end(), [&](size_t a, size_t b) {
            const auto &left = polygon(a), &right = polygon(b);
            if (cherry_deferred_) {
                const bool ca = a >= first_blossom, cb = b >= first_blossom;
                if (ca != cb) return cb;
            }
            if (left.window != right.window) return left.window > right.window;
            if (left.z != right.z) return left.z < right.z;
            return a > b;
        });
    };
    const size_t count = first_blossom + blossoms.size();
    if ((packed || validate) && count <= UINT32_MAX) {
        // Numeric order matches the painter: deferred group last, window
        // descending, depth ascending, then newest polygon first.
        packed_order_.resize(count);
        for (size_t i = 0; i < count; ++i) {
            const auto &poly = polygon(i);
            packed_order_[i] = (uint64_t(cherry_deferred_ && i >= first_blossom) << 56)
                | (uint64_t(255 - poly.window) << 48) | (uint64_t(poly.z) << 32)
                | uint32_t(~i);
        }
        std::sort(packed_order_.begin(), packed_order_.end());
        if (validate) reference();
        order_.resize(count);
        for (size_t i = 0; i < count; ++i) {
            const size_t index = uint32_t(~packed_order_[i]);
            if (validate && order_[i] != index) {
                SDL_LogError(SDL_LOG_CATEGORY_RENDER, "Painter order mismatch at %zu", i);
                std::abort();
            }
            order_[i] = index;
        }
    } else {
        reference();
    }
    const float depth_step = 1.0f / float(order_.size() + 2);
    const int course_id=rt::Geo::scenery_course();
    const bool imported = course_id >= 3;
    const bool paint_grid = imported && wall_mips::buffer && !nightona::requested();
    const bool protect_driver = imported && chase_contact(polys);
    // On the arcade tracks the painter ranks span the entire depth buffer.
    // A near garage car needs a reserved interval between the HUD and world.
    // Otherwise the road and even the car's own flat shadow can win the depth
    // test as the number of polygons in front of the camera changes.
    const bool arcade_close = !imported && garage_shell_.close_view;
    static auto *depth_report = []() -> std::FILE * {
        const auto path = std::getenv("RUA_DC_DEPTH_REPORT");
        return path && *path ? std::fopen(path, "w") : nullptr;
    }();
    if (depth_report && imported)
        std::fprintf(depth_report, "%d,%d,%d\n", course_id, int(protect_driver), int(fixed_scenery_ != nullptr));
    // Expert day, 21:9 / 32:9 / 48:9. A bridge face can sort ahead of the relocated HUD.
    // Reserve consecutive ranks for these widgets, preserving painter order
    // within both groups, also on D16. No extra draw or per-frame allocation.
    const bool edge_hud = (margin == 200 || margin == 435 || margin == 776) &&
                          hud_dx == margin &&
                          rt::Geo::scenery_course() == 2 && !nightona::requested();
    const bool edge_map = edge_hud && video.map_offset().x == margin;
    const auto widget = [edge_map](rt::Geo::HudObject id) {
        return id == rt::Geo::HudObject::Condition || (edge_map && id == rt::Geo::HudObject::Map);
    };
    uint32_t drawn = 0, widgets = 0;
    if (edge_hud)
        for (const auto &p : polys) drawn += widget(rt::Geo::hud_object(p.object_oba));
    for (size_t i : order_) {
        const rt::GeoPoly &poly = polygon(i);
        if (i < polys.size() && cherry_grove_.replaces(poly)) continue;
        if (poly.window > windows || poly.num_vertices < 3) continue;
        const int renderer = (poly.texheader[0] >> 13) & 3;
        if (renderer == 1) continue; // translucent solid: the rasterizer draws nothing
        // Leave the world visible through the race-condition display. The frame,
        // markers, text and all world geometry have independent draws.
        if (poly.object_oba==0x8d5f9cu && poly.texheader[0]==0x8000 &&
            poly.texheader[2]==0 && poly.texheader[3]==0x0040) continue;
        if (triangles_ && painted_vehicle_shadow(poly))
            continue;
        // Diagnostic (3D tree study): cut-out textured scenery polygons
        // (renderer 3, a ROM object, not a car part). M2_CUTOUT_TRACE=FILE logs
        // one line per such polygon (object, texture words, object-space
        // extent, view-space centre); M2_HIDE_CUTOUT=1 skips them, to see
        // what they are on screen.
        if (renderer == 3 && (poly.object_oba & 0x01800000u) == 0x00800000u && !poly.mobile_key.part) {
            static std::FILE *cut_trace = [] {
                const char *p = std::getenv("M2_CUTOUT_TRACE");
                return p && *p ? std::fopen(p, "w") : nullptr;
            }();
            static const bool hide_cut = [] {
                const char *v = std::getenv("M2_HIDE_CUTOUT");
                return v && v[0] == '1';
            }();
            if (cut_trace) {
                float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
                for (int k = 0; k < poly.source_num_vertices; ++k)
                    for (int a = 0; a < 3; ++a)
                        lo[a] = std::min(lo[a], poly.source_v[k][a]), hi[a] = std::max(hi[a], poly.source_v[k][a]);
                float cx = 0, cy = 0, cz = 0;
                for (int k = 0; k < poly.num_vertices; ++k) cx += poly.v[k].x, cy += poly.v[k].y, cz += poly.v[k].p[0];
                const float nv = float(std::max<int>(poly.num_vertices, 1));
                std::fprintf(cut_trace, "%x,%04x,%04x,%04x,%04x,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.3f,%.3f,%.5f\n",
                             poly.object_oba, poly.texheader[0], poly.texheader[1], poly.texheader[2], poly.texheader[3],
                             lo[0], lo[1], lo[2], hi[0], hi[1], hi[2], cx / nv, cy / nv, cz / nv);
            }
            if (hide_cut) continue;
            // M2_HIDE_CUTOUT_TEX="w2:w3,w2:w3" (hex texture header words 2 and 3):
            // skip only those textures, to tell which ones are the trees.
            static const std::vector<uint32_t> hide_tex = [] {
                std::vector<uint32_t> keys;
                if (const char *v = std::getenv("M2_HIDE_CUTOUT_TEX"))
                    for (const char *p = v; *p;) {
                        char *end = nullptr;
                        const unsigned long w2 = std::strtoul(p, &end, 16);
                        if (!end || *end != ':') break;
                        const unsigned long w3 = std::strtoul(end + 1, &end, 16);
                        keys.push_back(uint32_t(w2 << 16 | (w3 & 0xffff)));
                        p = (*end == ',') ? end + 1 : end;
                    }
                return keys;
            }();
            if (!hide_tex.empty() &&
                std::find(hide_tex.begin(), hide_tex.end(), uint32_t(poly.texheader[2]) << 16 | poly.texheader[3]) != hide_tex.end())
                continue;
        }

        // Moving a HUD object also moves every face crossing its widget bounds.
        int dx = 0, dy = 0;
        const auto hud_object = rt::Geo::hud_object(poly.object_oba);
        if (hud_object == rt::Geo::HudObject::Map) {
            const auto shift = video.map_offset();
            dx = shift.x;
            dy = shift.y;
        } else if (hud_object == rt::Geo::HudObject::Condition) {
            dx = hud_dx;
        } else if (hud_dx && poly.z == hud_z) {
            float bx0 = 1e9f, bx1 = -1e9f, by0 = 1e9f, by1 = -1e9f;
            for (int k = 0; k < poly.num_vertices; k++) {
                const rt::GeoVertex &g0 = poly.v[k];
                const float z = g0.p[0] + std::numeric_limits<float>::min();
                const float px = float(crtc_x + poly.center[0]) + g0.x / z - float(margin);
                const float py = float((384 - poly.center[1]) + crtc_y) - g0.y / z;
                bx0 = std::min(bx0, px), bx1 = std::max(bx1, px), by0 = std::min(by0, py), by1 = std::max(by1, py);
            }
            constexpr float kTol = 1.5f;
            if (bx0 >= hud_box[0] - kTol && bx1 <= hud_box[1] + kTol && by0 >= hud_box[2] - kTol && by1 <= hud_box[3] + kTol)
                dx = hud_dx;
        }
        // clip rectangle (Raster::render_one), in the renderer's offsets, within the screen;
        // a viewport spanning the screen extends into the widescreen margins
        const int wide = margin && poly.viewport[0] <= 0 && poly.viewport[2] >= 495 ? margin : 0;
        const int x0 = std::max(poly.viewport[0] - wide + render_x + dx, 0),
                  x1 = std::min(poly.viewport[2] + wide + render_x + dx, w - 1);
        const int y0 = std::max((384 - poly.viewport[3]) + render_y + dy, 0), y1 = std::min((384 - poly.viewport[1]) + render_y + dy, h - 1);
        if (x0 > x1 || y0 > y1) continue;
        const SDL_Rect clip{x0, y0, x1 - x0 + 1, y1 - y0 + 1};
        const bool first_cherry = cherry_deferred_ && i >= first_blossom && cherry_batch_begin_ == ~0u;
        if (batches_.empty() || first_cherry || std::memcmp(&batches_.back().clip, &clip, sizeof clip) != 0)
            batches_.push_back({uint32_t(verts_.size()), 0, clip});
        if (first_cherry) cherry_batch_begin_ = uint32_t(batches_.size() - 1), cherry_vert_begin_ = uint32_t(verts_.size());

        // colour: the solid renderer's (palette entry, luma translation, gamma)
        const uint32_t luma = poly.luma >> 2;
        const uint16_t color = poly.local_solid_palette ? poly.local_solid_palette :
            le16(mem.palram, m2gpu::polygon_palette_index(poly.texheader[3]));
        const float r = gamma_[le16(mem.colorxlat, 0x0000 / 2 + (((color >> 0) & 0x1f) << 8) + luma) & 0xff] / 255.0f;
        const float g = gamma_[le16(mem.colorxlat, 0x4000 / 2 + (((color >> 5) & 0x1f) << 8) + luma) & 0xff] / 255.0f;
        const float b = gamma_[le16(mem.colorxlat, 0x8000 / 2 + (((color >> 10) & 0x1f) << 8) + luma) & 0xff] / 255.0f;
        const bool front = edge_hud && i < polys.size() && widget(hud_object);
        const float depth = float(front ? ++widgets : ++drawn) * depth_step;

        // texture state, decoded as render_one (m2.hlsl PolyIn)
        auto material = m2gpu::pack_polygon_material(
            poly.texheader[0], poly.texheader[1], poly.texheader[2], poly.luma, poly.texlod, lod_bias, color);
        if (sharp_textures) material.info[0] |= 1u << 23;
        float texture_slot=1.0f;
        if (wall_mips::buffer && rua::beginner && walls::id(poly)>=0) {
            const int slot=walls::slot(poly);
            if(slot>=0) {
                wall_mips::needed_this_frame=true;
                material.info[0]|=1u<<29;
                texture_slot=float(slot); // more.y stores the packed DXR normal.

            }
        }

        if(wall_mips::buffer && rua::beginner) {
            const int slot=wall_mips::extra_slot(poly);
            if(slot>=0){wall_mips::needed_this_frame=true;material.info[0]|=1u<<29;texture_slot=float(slot);}
        }
        if (poly.local_texture) {
            material.info[0] = 1u << 24;
            material.info[1] = poly.local_texture==246 ? 245u+(poly.local_solid_palette&255u) : poly.local_texture-1u;
            material.info[2] = poly.luma;
            if (garage_paint::applies(garage_shell_,poly))
                material.info[3]=0x4d414743u; // Same directional paint shader day and night.
            if(poly.local_texture>=241) material.info[2] |= poly.local_solid_palette&0xff00u;
        }

        const auto oba = poly.object_oba;
        // Large imported terrain faces can cross the road in screen space.
        // Test their depth at the pixel instead of sorting a whole cliff by
        // its nearest corner. Preserve the arcade order in the HUD layer.
        const bool overlay = imported && (dx || dy || rt::Geo::hud_overlay_address(oba));
        const bool rival_glass = imported && rt::course_glint_body(poly);
        const bool actor = imported && !overlay && (poly.mobile_key.part || rival_glass || painted_vehicle_shadow(poly));
        const bool windshield_glint = poly.texheader[0] == 0x4409 && poly.texheader[2] == 0x1b98;
        const bool reflection = (oba == 4 && windshield_glint) || (glass_ && rear_material(poly));
        const bool foreground = protect_driver && (reflection || (player_car(poly) && !painted_vehicle_shadow(poly)));
        const bool arcade_hud = arcade_close &&
            (poly.window > 1 || dx || dy || rt::Geo::hud_overlay_address(oba));
        const float layer_depth = arcade_close
            ? (arcade_hud ? .04f * depth : .08f + .92f * depth)
            : (actor ? actor_depth(poly) : depth);
        // A crew member between the camera and the car must still occlude
        // the door. Do not lift the track or unrelated scenery with them.
        const bool pit_actor=garage_shell_.close_view && !poly.mobile_key.part &&
            (nightona::mechanic(oba) || nightona::pit_equipment(oba) ||
             (i>=polys.size() && i<first_blossom && poly.local_solid_palette==nightona::helmet_lens));
        const bool garage_surface = garage_shell_.close_view && poly.window == 1 &&
            (pit_actor || (player_car(poly) && !painted_vehicle_shadow(poly)));
        const bool paint = poly.local_texture >= 31 && poly.local_texture <= 94;
        const float paint_bias = reflection ? .003f :
            paint && poly.local_solid_palette == 1 + garage::Detail ? .0014f :
            paint && poly.local_solid_palette == 1 + garage::Inner ? -.004f : 0.f;
        const auto tex = poly.texheader[2];
        const bool poster = rua::beginner && poster_buffer && !poly.mobile_key.part &&
            poly.texheader[0]==0x4412 && poly.texheader[1]==0 && poly.texheader[3]==0x0b00 &&
            ((oba==0x8d5c9b && tex==0x0a18) || (oba==0x8d5cc4 && tex==0x0a1c) ||
             (oba==0x8d5ced && tex==0x0b18));
        if (poster && rua::pattern != rua::Pattern::Original) {
            material.info[0] |= 1u << 30;
            material.info[1] = rua::pattern == rua::Pattern::Chart ? 96u : rua::phase;
        }
        // model2_3d_project, then a fan from vertex 0 (the polygon is convex)
        PolyVertex v[8];
        for (int k = 0; k < poly.num_vertices; k++) {
            const rt::GeoVertex &g0 = poly.v[k];
            const float z = g0.p[0] + std::numeric_limits<float>::min();
            const float ooz = 1.0f / z; // render_one, textured: p[0] = 1/z, p[1..2] scaled by it / 8
            const float scene_depth = !imported || actor ? layer_depth : overlay ? 0.04f * depth
                : std::clamp(1.f - 0.25f * ooz, 0.05f, 0.99998f);
            // Below the nearest actor (1 - .25/.27), above the HUD. Preserve
            // relative depths, including the unkeyed glass reflection.
            float screen_depth = foreground ? .041f + .03f * scene_depth : scene_depth;
            // Keep the spinning arcade wheels and the selected body in the same
            // depth range. Sorting a whole face lets tyres pierce the roof and
            // slices decals as the camera travels along the doors.
            if (garage_surface) {
                const float factor = std::clamp(1.f - (.1f + paint_bias) * ooz, 0.f, 1.f);
                // Imported courses use a separate layer when the chase camera
                // protects the car. The crew must follow it into that layer.
                if (foreground || !imported || (pit_actor && protect_driver))
                    screen_depth = .041f + .03f * factor;
                else
                    screen_depth = std::clamp(1.f - (.3125f + paint_bias * 3.125f) * ooz, .05f, .99998f);
            }
            v[k] = {float(crtc_x + dx + poly.center[0]) + g0.x / z, float((384 - poly.center[1]) + crtc_y + dy) - g0.y / z, screen_depth,
                    ooz, g0.p[1] * ooz * (1.0f / 8.0f), g0.p[2] * ooz * (1.0f / 8.0f),
                    r, g, b, texture_slot, {material.info[0], material.info[1], material.info[2], material.info[3]},
                    {material.more[0], material.more[1]}};
        }
        if (glass_ && rear_material(poly))
            for (int k=0; k<poly.num_vertices; ++k) v[k].info[0] |= 1u<<31;
        if (paint_grid && !actor && !overlay && renderer>=2)
            grid_paint::bind(poly,v,course_id);
        const bool bulb=i>=polys.size() && i<first_blossom && poly.local_solid_palette==nightona::lamp_bulb;
        if(lit_expert && i>=polys.size() && i<first_blossom && poly.local_solid_palette==nightona::expert::cable_lens)
            for(int k=0;k<poly.num_vertices;++k) v[k].a=-46.f;
        if (lit_expert && i>=polys.size() && i<first_blossom &&
            poly.local_solid_palette>=0x76e1 && poly.local_solid_palette<=0x76e4)
            for(int k=0;k<poly.num_vertices;++k) v[k].a=-float(19+poly.local_solid_palette-0x76e1);
        // Le grand panneau d'affichage du depart de Beginner (07/12) :
        // de nuit il s'allume, comme un ecran a ampoules (nightona.hlsl, bit 11).
        const bool start_board =
            // Panneau a ampoules au-dessus du depart, ses cinq cases (1st a 5th) :
            // objets d'affichage 0x8d5xxx, texture 0x4409/0x49c0 (sonde image 1360).
            (rua::beginner && !poly.mobile_key.part && (oba >> 12) == 0x8d5 &&
             poly.texheader[0]==0x4409 && poly.texheader[3]==0x49c0) ||
            // Sa ligne du haut (message defilant) : objet 0x8d9xxx, texture 0x4419/0x49c0.
            (rua::beginner && !poly.mobile_key.part && (oba >> 12) == 0x8d9 &&
             poly.texheader[0]==0x4419 && poly.texheader[3]==0x49c0);
        if (lit_course && start_board)
            for (int k = 0; k < poly.num_vertices; ++k) v[k].info[0] |= 1u << 11;
        // De nuit, les voitures (carrosserie, vitres) n'emettent pas de halo :
        // nightona.hlsl leur laisse alpha 0, comme au HUD (night_glow.hlsl).
        // Reflets des pare-brises (polygones en RAM, texture 0x4409/0x1b98 : oba 4
        // pour le joueur, 0x91 et 0x10a pour les adversaires, geo.cpp) : idem.
        if ((lit_course || lit_canyon || lit_expert) &&
            ((poly.mobile_key.part && !painted_vehicle_shadow(poly)) || windshield_glint))
            for (int k = 0; k < poly.num_vertices; ++k) v[k].info[0] |= 1u << 26;
        if (bulb || (lit_course && rt::Geo::hud_overlay_address(poly.object_oba)))
            for (int k=0;k<poly.num_vertices;++k) v[k].a = bulb ? -18.f : -16.f;
        if (lit_course && texture_slot == 1.f && !(material.info[0] & ((1u<<29)|(1u<<30)))) {
            if (int accent=nightona::accent(poly))
                for (int k=0;k<poly.num_vertices;++k) v[k].a = -float(accent);
        }
        // Both layers of the three-level curved hospitality glazing.
        if(lit_course && poly.window==1 && !poly.mobile_key.part && (oba>>16)==0x92 &&
           ((poly.texheader[2]==0x0f12 && poly.texheader[3]==0xb00) ||
            (poly.texheader[2]==0x1b98 && poly.texheader[3]==0x2480))) {
            for(int k=0;k<poly.num_vertices;++k) v[k].a=-56.f;
        }
        if (lit_canyon || lit_expert) {
            const bool hud=rt::Geo::hud_overlay_address(poly.object_oba);
            int tag=hud ? 16 : 0;
            if (!hud && lit_expert && poly.mobile_key.part && !painted_vehicle_shadow(poly))
                tag=poly.mobile_key.part==0x7d94 ? 41 : 40;
            if (!tag && lit_canyon) tag=nightona::canyon::boat(poly,canyon_boats);
            if (!tag && texture_slot==1.f && !(material.info[0]&((1u<<29)|(1u<<30))))
                tag=lit_expert ? nightona::expert::material(poly) : nightona::canyon::material(poly);
            if(lit_canyon && tag==26 && poly.num_vertices>=3) {
                const auto &a=poly.v[0],&b=poly.v[1],&c=poly.v[2];
                const float bx=b.ox-a.ox,by=b.oy-a.oy,bz=b.oz-a.oz;
                const float cx=c.ox-a.ox,cy=c.oy-a.oy,cz=c.oz-a.oz;
                const float nx=by*cz-bz*cy,ny=bz*cx-bx*cz,nz=bx*cy-by*cx;
                // The track atlas includes steep and banked sections.
                if(poly.texheader[2]==0x1c00 || ny*ny>=nx*nx+nz*nz) tag=0;
            }
            if (tag) {
                float marker=float(tag);
                if (tag==33 && expert_camera) marker+=nightona::expert::crowd_phase(poly,*expert_camera);
                for (int k=0;k<poly.num_vertices;++k) v[k].a=-marker;
            }
        }
        if(i>=polys.size() && i<first_blossom &&
           (poly.local_solid_palette==nightona::pit_lens || poly.local_solid_palette==nightona::helmet_lens)){
            for(int k=0;k<poly.num_vertices;k++)v[k].a=poly.local_solid_palette==nightona::pit_lens?-54.f:-55.f;
        }
        if (wall_mips::buffer && external_tank_face(poly)) {
            const float first = std::atan2(poly.v[0].oz - tank_z, poly.v[0].ox - tank_x);
            constexpr float turns = 1.0f / 6.28318530718f;
            for (int k = 0; k < poly.num_vertices; ++k) {
                const auto &point = poly.v[k];
                const float angle = std::atan2(point.oz - tank_z, point.ox - tank_x);
                const float u = angle * turns - std::round((angle - first) * turns);
                v[k].uoz = u * v[k].ooz;
                v[k].voz = (tank_top - point.oy) / (tank_top - tank_bottom) * v[k].ooz;
                v[k].info[0] |= 1u << 27;
                v[k].a = float(poly.luma) / 127.0f;
            }
        }
        // Cerisier en profondeur reelle : kTrueNear / z sur les sommets, lineaire a
        // l'ecran comme 1 / z, donc la meme valeur par pixel que ps_true_depth.
        if (cherry_deferred_ && i >= first_blossom)
            for (int k = 0; k < poly.num_vertices; k++) {
                const float z = poly.v[k].p[0];
                v[k].depth = z > 0.0f ? std::min(kTrueNear * kCherryBias / z, 1.0f) : 1.0f;
            }
        if(renderer==3 && !poly.local_texture && !poly.mobile_key.part &&
           lattice_cache::material(mem,video.instance(),poly.texheader[2],material.info[0])) {
            // Raster receiver metadata only. The casting geometry and its UVs remain physical.
            for(int corner=0;corner<poly.num_vertices;++corner)v[corner].info[0]|=(1u<<28u);
        }
        if (triangles_) {
            // The shadows' camera is the most common one (window, centre,
            // focal length); polygons drawn through another (the 3D minimap
            // in its own window) neither cast nor receive shadows.
            bool in_front = true;
            for (int k = 0; k < poly.num_vertices; k++) in_front = in_front && poly.v[k].p[0] > 0.0f;
            uint32_t camera_index = ~0u;
            if (in_front && dx == 0 && !rt::Geo::hud_overlay_address(poly.object_oba)) {
                const std::array<float, 5> camera{float(crtc_x + poly.center[0]), float((384 - poly.center[1]) + crtc_y),
                                                  poly.object_focus_x, poly.object_focus_y, float(poly.window)};
                auto it = std::find_if(cameras_.begin(), cameras_.end(), [&](const auto &c) { return c.first == camera; });
                if (it == cameras_.end()) it = cameras_.insert(cameras_.end(), {camera, 0});
                ++it->second;
                camera_index = uint32_t(it - cameras_.begin());
            }
            const bool cutout = renderer == 3 && !poly.local_texture && !(player_car(poly) && car_glass_on());
            std::vector<float> &xyz = cutout ? cutout_xyz_ : *triangles_;
            const uint32_t tri_first = uint32_t(xyz.size() / 9);
            const bool decal = cutout && road_decal(poly);
            for (int k = 1; i < polys.size() && camera_index != ~0u && !reflection && !rival_glass && !decal && k + 1 < poly.num_vertices; k++) {
                if (cutout) {
                    cutout_records_.insert(cutout_records_.end(), {material.info[0] | (geometric_light() && poly.mobile_key.part ? 0x80000000u : 0u), material.info[1]});
                    for (int corner : {0, k, k + 1}) // u, v as m2.hlsl ps_poly reads them: p[1..2] / 8 * 256
                        for (float t : {poly.v[corner].p[1] * 32.0f, poly.v[corner].p[2] * 32.0f}) {
                            uint32_t bits;
                            std::memcpy(&bits, &t, 4);
                            cutout_records_.push_back(bits);
                        }
                }
                for (int corner : {0, k, k + 1}) {
                    const rt::GeoVertex &g = poly.v[corner];
                    xyz.insert(xyz.end(), {g.x, g.y, g.p[0]});
                }
            }
            const bool fixed = fixed_scenery_ && !(poly.texheader[2] == 0x1a18 && poly.texheader[3] == 0x8f00) && !poly.object_direct &&
                std::equal(fixed_view_.begin(), fixed_view_.end(), poly.object_matrix) &&
                std::binary_search(fixed_scenery_->objects.begin(), fixed_scenery_->objects.end(),
                                   rt::Geo::SceneryObject{poly.object_oba, 0, 0},
                                   [](const auto &a, const auto &b) { return a[0] < b[0]; });
            if (!cutout) vehicle_by_source.insert(vehicle_by_source.end(),xyz.size()/9-tri_first,poly.mobile_key.part != 0);
            shadow_polys_.push_back({uint32_t(verts_.size()), uint32_t(3 * (poly.num_vertices - 2)),
                                     uint32_t(batches_.size() - 1), camera_index, tri_first,
                                     uint32_t(xyz.size() / 9) - tri_first, cutout, decal, fixed});
            const bool player_glass = player_car(poly) && poly.mobile_key.part == 0x7d94;
            // The opaque body also frames the rear window. In a skid its
            // projected outline can extend beyond the separate glass mesh.
            const bool player_body = player_car(poly) && poly.mobile_key.part == 0x7d68 && renderer != 3;
            // The window and its reflection can have transparent texels in the
            // original colour pass. Cover their actual projected shape for the
            // cherry pass, including during pose interpolation and skids.
            shadow_polys_.back().overlay = dx != 0 || rt::Geo::hud_overlay_address(poly.object_oba)
                || player_body || player_glass || reflection;
        }
        for (int k = 1; k + 1 < poly.num_vertices; k++) {
            // Store the true view-space plane of each triangle in two octahedral coordinates.
            if(geometric_light() && triangles_ && poly.object_focus_x>0 && poly.object_focus_y>0){
                const auto pos=[&](int j){
                    const auto& q=poly.v[j];
                    return std::array<double,3>{q.x/poly.object_focus_x,q.y/poly.object_focus_y,q.p[0]};
                };
                auto point=pos(0),a=pos(k),b=pos(k+1);
                for(int j=0;j<3;++j){a[j]-=point[j];b[j]-=point[j];}
                double x=a[1]*b[2]-a[2]*b[1], y=a[2]*b[0]-a[0]*b[2], z=a[0]*b[1]-a[1]*b[0];
                double norm=std::abs(x)+std::abs(y)+std::abs(z);
                unsigned packed=0;
                bool away = false;
                if(std::isfinite(norm)&&norm>1e-12){
                    const double side = x*point[0]+y*point[1]+z*point[2] > 0 ? -1.0 : 1.0;
                    const double toward_sun = side * (x*sun_direction_[0]+y*sun_direction_[1]+z*sun_direction_[2]);
                    away = (renderer != 3 || poly.local_texture) && !rt::Geo::hud_overlay_address(poly.object_oba) &&
                           toward_sun < -sun_disc_limit_ * std::hypot(x,y,z);
                    if(x*point[0]+y*point[1]+z*point[2]>0)norm=-norm;
                    x/=norm;y/=norm;z/=norm;
                    if(z<0){double ox=x;x=std::copysign(1-std::abs(y),x);y=std::copysign(1-std::abs(ox),y);}
                    auto byte=[](double c){return unsigned(std::lround(std::clamp(c,-1.0,1.0)*127+127));};
                    packed=1+byte(x)+256*byte(y);
                }
                for (int j : {0,k,k+1}) {
                    v[j].more[1] = (v[j].more[1] & 65535u) | (packed << 16);
                    constexpr unsigned away_flag = 1u << 25;
                    v[j].info[0] = (v[j].info[0] & ~away_flag) | (away ? away_flag : 0u);
                }
            }
            verts_.push_back(v[0]);
            verts_.push_back(v[k]);
            verts_.push_back(v[k + 1]);
        }
        batches_.back().count = uint32_t(verts_.size()) - batches_.back().first;
    }
    if (!triangles_) return;
    // Keep the main camera's polygons: their triangles for the acceleration
    // structure, their vertex runs (per clip batch) for the view z pass.
    const auto main = std::max_element(cameras_.begin(), cameras_.end(),
                                       [](const auto &a, const auto &b) { return a.second < b.second; });
    main_camera_ = main == cameras_.end() ? ~0u : uint32_t(main - cameras_.begin());
    // Each camera's part: 1 the scenery's (the main camera, or one that only
    // differs from it by a hair of focal length: the zoom at the start of a
    // race splits the scenery between two, 242.71 and 243.04 on Expert, 23/11,
    // and up to 1200 polygons, the start gantry among them, had no shadow),
    // 2 the player's car, 0 none. The scale brings a camera's triangles to
    // the main focal length.
    std::vector<uint8_t> part(cameras_.size(), 0);
    std::vector<std::array<float, 2>> rescale(cameras_.size(), {1.0f, 1.0f});
    if (main_camera_ != ~0u) {
        const auto &m = cameras_[main_camera_].first;
        for (size_t c = 0; c < cameras_.size(); ++c) {
            const auto &k = cameras_[c].first;
            if (k[2] <= 0.0f || k[3] <= 0.0f) continue;
            rescale[c] = {m[2] / k[2], m[3] / k[3]};
            if (c == main_camera_ || (k[4] == m[4] && k[0] == m[0] && k[1] == m[1] &&
                                      std::fabs(rescale[c][0] - 1.0f) < 0.02f && std::fabs(rescale[c][1] - 1.0f) < 0.02f))
                part[c] = 1;
        }
    }
    // The player's car: the game draws it through its own camera, in the
    // same window but with another centre and focal length (Expert, 23/11:
    // centre y 196 against 242, focal length 280 against 210, 76 polygons).
    // The same eye, so its points are the same in the true camera space:
    // its triangles go into the structure rescaled to the main focal length
    // (it casts its shadow), its view z is drawn negated (it receives them).
    if (main_camera_ != ~0u) {
        const auto &m = cameras_[main_camera_];
        uint32_t best = 0;
        for (size_t c = 0; c < cameras_.size(); ++c)
            if (part[c] == 0 && cameras_[c].first[4] == m.first[4] && cameras_[c].first[0] == m.first[0] &&
                cameras_[c].first[2] > 0.0f && cameras_[c].first[3] > 0.0f && cameras_[c].second > best)
                best = cameras_[c].second, car_camera_ = uint32_t(c);
        if (car_camera_ != ~0u) part[car_camera_] = 2;
    }
    // Moved down in place (a triangle never moves up), rescaled to the main
    // focal length.
    auto keep = [](std::vector<float> &xyz, size_t to, uint32_t from, uint32_t count, std::array<float, 2> f) {
        for (uint32_t t = 0; t < 3 * count; ++t) {
            const float *v = xyz.data() + 3 * (from * 3 + t);
            float *d = xyz.data() + 3 * (to * 3 + t);
            d[0] = v[0] * f[0], d[1] = v[1] * f[1], d[2] = v[2];
        }
    };
    auto add_run = [](std::vector<ZDraw> &draws, const ShadowPoly &s) {
        if (!draws.empty() && draws.back().batch == s.batch && draws.back().first + draws.back().count == s.first)
            draws.back().count += s.count;
        else
            draws.push_back({s.first, s.count, s.batch});
    };
    size_t kept = 0, kept_cut = 0; // in triangles
    for (const ShadowPoly &s : shadow_polys_) {
        const uint8_t role = s.camera < part.size() ? part[s.camera] : 0;
        // Profondeur reelle : le HUD et les autres fenetres (minicarte) restent
        // devant les cerisiers ; le decor vient de la z de vue (render).
        if (cherry_deferred_ && s.first < cherry_vert_begin_) {
            const bool other_window = s.camera < cameras_.size() && main_camera_ != ~0u &&
                                      cameras_[s.camera].first[4] != cameras_[main_camera_].first[4];
            if (s.overlay || other_window) add_run(overlay_draws_, s); // le reste vient de la z de vue
        }
        if (role == 0 || (role == 2 && s.cutout)) continue;
        if (imported && role == 1 && s.fixed) {
            // Only the visible surface writes view Z. Its uncut world-space
            // copy below supplies its shadow, even after leaving the screen.
            if (!s.decal) add_run(z_draws_, s);
            continue;
        }
        if (s.cutout) {
            keep(cutout_xyz_, kept_cut, s.tri_first, s.tri_count, rescale[s.camera]);
            if (kept_cut != s.tri_first)
                std::copy_n(cutout_records_.begin() + 8 * s.tri_first, 8 * s.tri_count,
                            cutout_records_.begin() + 8 * kept_cut);
            kept_cut += s.tri_count;
        } else {
            if (s.tri_count && vehicle_by_source[s.tri_first])
                for(unsigned j=0;j<s.tri_count;++j) vehicle_indices.push_back(unsigned(kept+j));
            keep(*triangles_, kept, s.tri_first, s.tri_count, rescale[s.camera]);
            kept += s.tri_count;
        }
        // A road decal leaves the view z to the road under it: its own depth,
        // on or just under the asphalt, sent the sky light's rays into the
        // road (dark specks along the tyre marks, Canyon 0'30"07, 27/11).
        if (!s.decal && !(cherry_deferred_ && s.first >= cherry_vert_begin_)) add_run(role == 2 ? car_z_draws_ : z_draws_, s);
        if (role == 1 && s.fixed) continue;
    }
    triangles_->resize(9 * kept);
    cutout_xyz_.resize(9 * kept_cut);
    cutout_records_.resize(8 * kept_cut);
    // The shadow casters behind the camera, through the main camera only:
    // in the acceleration structure, not in the view z pass.
    if (main_camera_ != ~0u && cherry_grove_.active()) {
        const auto &camera = cameras_[main_camera_].first;
        constexpr float uv[4][2]={{0,0},{1,0},{1,1},{0,1}};
        for(const auto& flower:cherry_grove_.flowers()){
            for(int tri=0;tri<2;++tri){
                cutout_records_.insert(cutout_records_.end(),{0x75a800u,flower.tile});
                for(int corner:{0,tri+1,tri+2}){
                    const auto& v=flower.p[corner];
                    cutout_xyz_.insert(cutout_xyz_.end(),{v.x*camera[2],v.y*camera[3],v.z});
                    for(float value:uv[corner]){uint32_t bits;std::memcpy(&bits,&value,4);cutout_records_.push_back(bits);}
                }
            }
        }
        for (const auto &vertex : cherry_grove_.casters())
            triangles_->insert(triangles_->end(), {vertex.x * camera[2], vertex.y * camera[3], vertex.z});
    }
    if (casters_ && main_camera_ != ~0u) {
        const auto &main_key = cameras_[main_camera_].first;
        // The back-face stream still comes from the arcade board. When the
        // imported exterior has replaced that body the visible mesh already
        // supplies both sides to DXR. Never reinsert the invisible Hornet.
        const bool importedExterior = garage_shell_.current>0 && garage_shell_.car &&
            &polys == &garage_shell_.scene && std::any_of(polys.begin(),polys.end(),[](const auto& q) {
                return q.window==1 && !q.mobile_key.slot && q.mobile_key.part==0x7d68 &&
                  q.local_solid_palette==1+garage::Body && q.local_texture>=31 && q.local_texture<=94 && !garage::cockpit(q);
            });
        for (const rt::GeoPoly &poly : *casters_) {
            if (importedExterior && poly.window==1 && !poly.mobile_key.slot &&
                (poly.mobile_key.part==0x7d68 || poly.mobile_key.part==0x7d94)) {
                continue;
            }
            if (painted_vehicle_shadow(poly)) continue;
            if (cherry_grove_.replaces(poly)) continue;
            if (poly.num_vertices < 3) continue;
            if (fixed_scenery_ && !(poly.texheader[2] == 0x1a18 && poly.texheader[3] == 0x8f00) &&
                std::equal(fixed_view_.begin(), fixed_view_.end(), poly.object_matrix) &&
                std::binary_search(fixed_scenery_->objects.begin(), fixed_scenery_->objects.end(),
                                   rt::Geo::SceneryObject{poly.object_oba, 0, 0},
                                   [](const auto &a, const auto &b) { return a[0] < b[0]; }))
                continue;
            const int renderer = (poly.texheader[0] >> 13) & 3;
            if (renderer == 1) continue;
            const std::array<float, 5> camera{float(crtc_x + poly.center[0]), float((384 - poly.center[1]) + crtc_y),
                                              poly.object_focus_x, poly.object_focus_y, float(poly.window)};
            if (camera[2] <= 0.0f || camera[3] <= 0.0f || rt::Geo::hud_overlay_address(poly.object_oba)) continue;
            const float fx = main_key[2] / camera[2], fy = main_key[3] / camera[3];
            bool in_front = true;
            for (int k = 0; k < poly.num_vertices; k++) in_front = in_front && poly.v[k].p[0] > 0.0f;
            const bool player = player_car(poly);
            const bool outside_view = !player && poly.object_command != 0 && poly.source_num_vertices==0;
            if (in_front && !outside_view) {
                // a back face near the camera (Geo back_reach): the player's car's
                // only, whichever camera draws it, solid even where it is a window
                if (!player) continue;
            } else if (camera[0] != main_key[0] || camera[1] != main_key[1] || camera[4] != main_key[4] ||
                       std::fabs(fx - 1.0f) >= 0.02f || std::fabs(fy - 1.0f) >= 0.02f) {
                continue;
            }
            const bool cutout = renderer == 3 && !poly.local_texture && (!in_front || outside_view) && !(player && car_glass_on());
            if (cutout && road_decal(poly)) continue;
            std::vector<float> &xyz = cutout ? cutout_xyz_ : *triangles_;
            if (cutout) {
                const uint16_t color = le16(mem.palram, m2gpu::polygon_palette_index(poly.texheader[3]));
                const auto material = m2gpu::pack_polygon_material(
                    poly.texheader[0], poly.texheader[1], poly.texheader[2], poly.luma, poly.texlod, lod_bias, color);
                for (int k = 1; k + 1 < poly.num_vertices; k++) {
                    cutout_records_.insert(cutout_records_.end(), {material.info[0] | (geometric_light() && poly.mobile_key.part ? 0x80000000u : 0u), material.info[1]});
                    for (int corner : {0, k, k + 1})
                        for (float t : {poly.v[corner].p[1] * 32.0f, poly.v[corner].p[2] * 32.0f}) {
                            uint32_t bits;
                            std::memcpy(&bits, &t, 4);
                            cutout_records_.push_back(bits);
                        }
                }
            }
            for (int k = 1; k + 1 < poly.num_vertices; k++)
                for (int corner : {0, k, k + 1}) {
                    if (!cutout && corner==0 && poly.mobile_key.part) vehicle_indices.push_back(unsigned(xyz.size()/9));
                    const rt::GeoVertex &g = poly.v[corner];
                    xyz.insert(xyz.end(), {g.x * fx, g.y * fy, g.p[0]});
                }
        }
    }
    if (fixed_scenery_ && main_camera_ != ~0u) {
        fixed_opaque_begin_ = uint32_t(triangles_->size() / 9);
        const auto &camera = cameras_[main_camera_].first;
        const auto &m = fixed_view_;
        for (const rt::RomObjectPrimitive &face : fixed_scenery_->faces) {
            const auto &header = face.texture_header;
            const unsigned renderer = (header[0] >> 13) & 3;
            if (header[2] == 0x1a18 && header[3] == 0x8f00) continue; // Keep tyre marks on the normal decal path.
            if (renderer == 1) continue; // the normal DXR path skips these surfaces
            const bool cutout = renderer == 3;
            auto &xyz = cutout ? cutout_xyz_ : *triangles_;
            const uint16_t color = le16(mem.palram, m2gpu::polygon_palette_index(header[3]));
            const auto material = m2gpu::pack_polygon_material(header[0], header[1], header[2], 0, 0,
                                                                lod_bias, color);
            for (unsigned k = 1; k + 1 < face.vertex_count; ++k) {
                if (cutout) cutout_records_.insert(cutout_records_.end(), {material.info[0], material.info[1]});
                for (const unsigned corner : {0u, k, k + 1}) {
                    const auto &v = face.vertices[corner];
                    const auto &[x, y, z] = v.position;
                    xyz.insert(xyz.end(), {(x * m[0] + y * m[3] + z * m[6] + m[9]) * camera[2],
                                           (x * m[1] + y * m[4] + z * m[7] + m[10]) * camera[3],
                                           x * m[2] + y * m[5] + z * m[8] + m[11]});
                    if (cutout)
                        for (const float uv : {v.u * 32.0f, v.v * 32.0f}) {
                            uint32_t bits;
                            std::memcpy(&bits, &uv, sizeof(bits));
                            cutout_records_.push_back(bits);
                        }
                }
            }
        }
    }
    if(geometric_light() && main_camera_!=~0u){
        auto& records=cutout_records_;const auto& xyz=cutout_xyz_;
        const auto& camera=cameras_[main_camera_].first;
    for(size_t j=0;j<records.size()/8;++j){
        if(records[8*j]==0x75a800u)continue; // two-sided blossom coverage
        const size_t offset=9*j;
        const bool mobile=(records[8*j]&0x80000000u)!=0;
        records[8*j]&=0x007fffffu;
        records[8*j+1]&=0x07ff07ffu;
        if(mobile){ records[8*j+1] |= 0x80000000u; continue; }
        double a[3],b[3];for(int c=0;c<3;c++){
            const double scale=c<2?camera[c+2]:1;
            a[c]=(xyz[offset+3+c]-xyz[offset+c])/scale;b[c]=(xyz[offset+6+c]-xyz[offset+c])/scale;
        }
        double x=a[1]*b[2]-a[2]*b[1],y=a[2]*b[0]-a[0]*b[2],z=a[0]*b[1]-a[1]*b[0];
        const double norm=std::abs(x)+std::abs(y)+std::abs(z);
        if(!std::isfinite(norm)||norm<1e-10)continue;
        x/=norm;y/=norm;z/=norm;
        if(z<0){double ox=x;x=std::copysign(1-std::abs(y),x);y=std::copysign(1-std::abs(ox),y);}
        auto byte=[](double v){return unsigned(std::lround(std::clamp(v,-1.0,1.0)*127.0+127.0));};
        const unsigned iy=byte(y);
        records[8*j]|=0x80000000u|(byte(x)<<23);
        records[8*j+1]|=((iy&31u)<<11)|((iy>>5)<<27);
    }
        const size_t start=records.size();
        const size_t groups=(triangles_->size()/9+63)/64;
        records.resize(start+8*groups,0);
        for(unsigned index:vehicle_indices)
            records[start+8*(index/64)+(index%64)/32] |= 1u<<(index%32);

    }
}

bool GpuRenderer::render(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *target, int w, int h,
                         const rt::Video &video, int scale, int pixel_w, int pixel_h,
                         bool sharp_textures, const std::vector<rt::GeoPoly> *pose_polys, int canyon_lens) {
    if (!ok()) return false;
    scale = std::clamp(scale, 1, 4);
    if (pixel_w <= 0 || pixel_h <= 0) {
        pixel_w = w * scale;
        pixel_h = h * scale;
    }
    // The 2x buffer resolves to its first mip. Select texture LOD for the
    // output pixels, and use the finer buffer only for coverage.
    const int output_h = sharp_textures ? pixel_h / 2 : pixel_h;
    const int lod_scale = std::clamp(int(std::lround(double(output_h) / h)), 1, 4);
    wall_mips::needed_this_frame=false;
    const auto &original = pose_polys ? *pose_polys : video.gpu_polys();
    if(garage_shell_.current!=garage::chosen) {
        garage::Shell candidate;
        candidate.select(garage::chosen);
        garage_paint::prepare(candidate);
        if(candidate.car) {
            SDL_GPUBufferCreateInfo info{};
            info.usage=SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
            info.size=candidate.bytes();
            auto *storage=SDL_CreateGPUBuffer(dev_,&info);
            if(storage){
                if(opponent_atlas_)SDL_ReleaseGPUBuffer(dev_,opponent_atlas_);
                opponent_atlas_=storage;
                opponent_atlas_uploaded_=false;
            }else candidate.select(0);
        }
        if(garage::chosen && !candidate.car) {
            SDL_LogWarn(SDL_LOG_CATEGORY_RENDER,"Garage: local pack unavailable. Using original car.");
            candidate.current=garage::chosen;
        }
        garage_shell_=std::move(candidate);
    }
    const auto *replacement = opponent_atlas_ && !opponent_bodies_.atlas().empty() ? opponent_bodies_.replace(original) : nullptr;
    const auto &view=replacement?*replacement:original;
    const auto &shown=garage_shell_.draw(view,glass_,rear_material);
    if(&shown==&garage_shell_.scene && garage_shell_.current==21)
        magic_light::apply(garage_shell_,view);
    static auto *garage_trace=[]() -> std::FILE* {
        auto *name=std::getenv("M2_GARAGE_TRACE");
        return name && *name ? std::fopen(name,"w") : nullptr;
    }();
    if(garage_trace) {
        unsigned stock=0,local=0,clipped=0,pane=0,body=0; float z=0;
        for(auto &p:original)if(player_car(p) && p.mobile_key.part==0x7d68 && p.window==1){
            body++;z=p.object_matrix[11];
        }
        for(auto &p:shown)if(player_car(p) && p.window==1){
            if(p.mobile_key.part==0x7d68){
                if(p.local_texture)++local;else ++stock;
                for(int i=0;i<p.num_vertices;i++)if(p.v[i].p[0]==car_clip::near_z)++clipped;
            }
            if(rear_material(p))++pane;
        }
        std::fprintf(garage_trace,"%d,%.6f,%u,%u,%u,%u,%u\n",garage_shell_.current,z,body,stock,local,clipped,pane);
    }
    if(flower_buffer)cherry_grove_.prepare(original,casters_,cherry_interpolated_,{sun_direction_[0],sun_direction_[1],sun_direction_[2]},avenue_atlas_ready);
    build(video, w, h, lod_scale, sharp_textures, shown);
    static std::FILE *trace = [] {
        const char *file = std::getenv("M2_OPPONENT_PRESENT_TRACE");
        if (!file || !*file) return static_cast<std::FILE *>(nullptr);
        auto *output = std::fopen(file, "w");
        if (output) std::fputs("time_ns,original_faces,presented_faces,vertices,replaced\n", output);
        return output;
    }();
    if (trace) {
        std::fprintf(trace, "%llu,%zu,%zu,%zu,%d\n",
                     static_cast<unsigned long long>(SDL_GetTicksNS()), original.size(),
                     replacement ? replacement->size() : original.size(), verts_.size(), replacement != nullptr);
    }
    const uint32_t vert_bytes = uint32_t(verts_.size() * sizeof(PolyVertex));
    if (!ensure(w, h, pixel_w, pixel_h, vert_bytes)) return false;

    // The tilemap pixmaps' rows to upload, per layer: the span of the tile
    // rows changed since tilepix_ was filled (everything for a new Video).
    const uint64_t tile_generation = video.system24_texture_generation();
    const bool all_tiles = video.instance() != tile_instance_ || tile_generation < tile_generation_;
    for (int l = 0; l < 4; l++) {
        int first = 64, last = -1;
        for (unsigned r = 0; r < 64; r++) {
            bool changed = all_tiles;
            for (unsigned t = r * 64; !changed && t < r * 64 + 64; t++)
                changed = video.system24_tile_generation(l, t) > tile_generation_;
            if (changed) first = std::min(first, int(r)), last = int(r);
        }
        tile_rows_[l] = last < 0 ? Rows{0, 0} : Rows{uint32_t(first) * 8, uint32_t(last - first + 1) * 8};
    }
    tile_instance_ = video.instance();
    tile_generation_ = tile_generation;

    // upload: the CPU front layers (HUD at the edges only), the layer quad,
    // the polygon vertices, the storage data
    const bool cpu_front = video.cpu_front();
    const uint32_t layer_bytes = uint32_t(w) * uint32_t(h) * 4;
    auto *p = static_cast<uint8_t *>(SDL_MapGPUTransferBuffer(dev_, upload_, true));
    uint32_t at = 0;
    if (cpu_front) {
        const std::vector<uint32_t> &front = video.foreground_layer();
        std::memcpy(p, front.data(), std::min(front.size() * 4, size_t(layer_bytes)));
        at = layer_bytes;
    }
    const float fw = float(w), fh = float(h);
    // The centered tile shader samples floor(pixel * logical / raster).
    // Nearest sampling the relocated HUD at pixel + 0.5 instead can pick
    // the next texel. Aim halfway inside the smallest step of that grid.
    const auto phase = [](int logical, int raster) {
        return (float(std::gcd(logical, raster)) / logical - 1.f) * .5f / raster;
    };
    const float u = cpu_front ? phase(w, pixel_w) : 0.f;
    const float v = cpu_front ? phase(h, pixel_h) : 0.f;
    const QuadVertex quad[6] = {{0, 0, u, v}, {fw, 0, 1+u, v}, {0, fh, u, 1+v},
                                {fw, 0, 1+u, v}, {fw, fh, 1+u, 1+v}, {0, fh, u, 1+v}};
    const uint32_t quad_at = at;
    std::memcpy(p + quad_at, quad, sizeof quad);
    const uint32_t verts_at = quad_at + uint32_t(sizeof quad);
    if (vert_bytes) std::memcpy(p + verts_at, verts_.data(), vert_bytes);
    at = verts_at + vert_bytes;
    // luma RAM and the gamma'd colour translation every frame, texture RAM when it changed
    const rt::VideoMem &mem = video.gpu_mem();
    const uint32_t data_at = at;
    const bool have_mem = mem.lumaram && mem.colorxlat && mem.tex0 && mem.tex1;
    bool tex_changed = false;
    if (have_mem) {
        std::memcpy(p + data_at, mem.lumaram, kLumaBytes);
        xlat_table_.resize(kXlatEntries);
        for (uint32_t i = 0; i < kXlatEntries; i++) xlat_table_[i] = gamma_[le16(mem.colorxlat, i) & 0xff];
        std::memcpy(p + data_at + kLumaBytes, xlat_table_.data(), kXlatEntries * 4);
        at += kLumaBytes + kXlatEntries * 4;
        tex_changed = mem.tex_generation != texram_generation_; // the board counts texture RAM writes
        if (tex_changed) {
            texram_generation_ = mem.tex_generation;
            std::memcpy(p + at, mem.tex0, kSheetWords * 4);
            std::memcpy(p + at + kSheetWords * 4, mem.tex1, kSheetWords * 4);
            at += kTexramBytes;
        }
    }
    // tilemaps: the changed pixmap rows, packed as m2.hlsl reads them (pen, category in bit 15)
    uint32_t rows_at[4];
    for (int l = 0; l < 4; l++) {
        rows_at[l] = at;
        const uint32_t n = tile_rows_[l].count * 512;
        if (!n) continue;
        const uint16_t *pixels = video.system24_pixels(l) + size_t(tile_rows_[l].first) * 512;
        const uint8_t *flags = video.system24_flags(l) + size_t(tile_rows_[l].first) * 512;
        uint16_t *dst = reinterpret_cast<uint16_t *>(p + at);
        for (uint32_t i = 0; i < n; i++) dst[i] = uint16_t(pixels[i] | (flags[i] & 1) << 15);
        at += n * 2;
    }
    // the sky panorama, when the matched one changed (or for a new Video)
    const uint32_t sky_at = at;
    const uint16_t *sky = video.sky_panorama();
    const bool sky_upload = sky && (all_tiles || video.sky_generation() != sky_generation_);
    if (sky_upload) {
        std::memcpy(p + sky_at, sky, kSkyBytes);
        at += kSkyBytes;
        sky_generation_ = video.sky_generation();
    }
    // the header (widescreen margin and its fill), pens, tile words
    tiledata_words_.assign(kTileDataWords, 0);
    tiledata_words_[0] = uint32_t(video.margin());
    tiledata_words_[1] = uint32_t(video.backdrop()); // Edges 0, Sky 1, Stretch 2, as m2.hlsl
    tiledata_words_[2] = uint32_t(scale);
    tiledata_words_[3] = uint32_t(pixel_w);
    tiledata_words_[4] = uint32_t(pixel_h);
    tiledata_words_[5] = uint32_t(video.sky_origin());
    // Read the actual terrain viewport for this presentation, including
    // the transition between VR views. The HUD uses its own center.
    if (video.margin() == 200 && (canyon_lens == 95 || canyon_lens == 105)) {
        if (const auto *cam = nightona::canyon::camera(original)) {
            tiledata_words_[6] = uint32_t(canyon_lens);
            tiledata_words_[7] = uint32_t(video.crtc_x() + cam->center[0]);
            tiledata_words_[8] = uint32_t(384 + video.crtc_y() - cam->center[1]);
        }
    }
    std::memcpy(&tiledata_words_[kTileHeader], video.gpu_pens(), rt::Video::kGpuPens * 4);
    std::memcpy(&tiledata_words_[kTileHeader + rt::Video::kGpuPens], video.gpu_tile_words(), rt::Video::kGpuTileWords * 2);
    const uint32_t tiledata_at = at;
    std::memcpy(p + tiledata_at, tiledata_words_.data(), kTileDataWords * 4);
    const bool upload_opponents = opponent_atlas_ && !opponent_atlas_uploaded_;
    const uint32_t opponent_at = tiledata_at + kTileDataWords * 4;
    if (upload_opponents) {
        if(!opponent_bodies_.atlas().empty())
            std::memcpy(p + opponent_at, opponent_bodies_.atlas().data(), OpponentBodies::atlas_bytes);
        else std::memset(p+opponent_at,0,OpponentBodies::atlas_bytes);
        if(!garage_shell_.pixels.empty())
            std::memcpy(p+opponent_at+OpponentBodies::atlas_bytes,garage_shell_.pixels.data(),garage_shell_.pixels.size()*4);
    }
    const uint32_t panel_at=opponent_at+(upload_opponents?garage_shell_.bytes():0);
    const bool update_panel=have_mem && rua::beginner && wall_mips::prepare(video,xlat_table_,p+panel_at);
    SDL_UnmapGPUTransferBuffer(dev_, upload_);

    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
    // cycle: the whole buffer is replaced, so a buffer still in use may be swapped for a fresh one
    auto upload_buffer = [&](uint32_t from, SDL_GPUBuffer *buffer, uint32_t offset, uint32_t size, bool cycle = true) {
        SDL_GPUTransferBufferLocation src{upload_, from};
        SDL_GPUBufferRegion dst{buffer, offset, size};
        SDL_UploadToGPUBuffer(copy, &src, &dst, cycle);
    };
    if (cpu_front) {
        SDL_GPUTextureTransferInfo src{};
        src.transfer_buffer = upload_;
        src.pixels_per_row = Uint32(w);
        SDL_GPUTextureRegion dst{};
        dst.texture = front_;
        dst.w = Uint32(w);
        dst.h = Uint32(h);
        dst.d = 1;
        SDL_UploadToGPUTexture(copy, &src, &dst, true);
    }
    if(update_panel)upload_buffer(panel_at,wall_mips::buffer,0,wall_mips::bytes);
    upload_buffer(quad_at, qbuf_, 0, sizeof quad);
    if (vert_bytes) upload_buffer(verts_at, vbuf_, 0, vert_bytes);
    if (have_mem) {
        upload_buffer(data_at, luma_, 0, kLumaBytes);
        upload_buffer(data_at + kLumaBytes, xlat_, 0, kXlatEntries * 4);
        if (tex_changed) upload_buffer(data_at + kLumaBytes + kXlatEntries * 4, texram_, 0, kTexramBytes);
    }
    for (int l = 0; l < 4; l++)
        if (tile_rows_[l].count)
            upload_buffer(rows_at[l], tilepix_, (uint32_t(l) * 512 * 512 + tile_rows_[l].first * 512) * 2,
                          tile_rows_[l].count * 512 * 2, false); // rows: the rest must stay
    if (sky_upload) upload_buffer(sky_at, tilepix_, kTilePixBytes, kSkyBytes, false);
    upload_buffer(tiledata_at, tiledata_, 0, kTileDataWords * 4);
    if (upload_opponents) {
        upload_buffer(opponent_at, opponent_atlas_, 0, garage_shell_.bytes());
        opponent_atlas_uploaded_ = true;
    }
    SDL_EndGPUCopyPass(copy);

    SDL_GPUColorTargetInfo ct{};
    ct.texture = target;
    ct.load_op = SDL_GPU_LOADOP_CLEAR;
    ct.clear_color = SDL_FColor{0, 0, 0, 1};
    ct.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPUDepthStencilTargetInfo dt{};
    dt.texture = depth_;
    dt.clear_depth = 1.0f;
    dt.load_op = SDL_GPU_LOADOP_CLEAR;
    shadow_ready_ = false;
    const bool shadow_inputs = shadows_ && !verts_.empty() && ensure_shadow_targets(pixel_w, pixel_h);
    // Cerisiers en profondeur reelle : hors de la passe principale ; sans les
    // entrees d'ombre (cas rare : cibles non creees), ils manquent cette image.
    const bool deferred = cherry_deferred_ && cherry_batch_begin_ != ~0u && shadow_inputs;
    const size_t scene_batches = cherry_deferred_ && cherry_batch_begin_ != ~0u ? cherry_batch_begin_ : batches_.size();
    dt.store_op = shadow_inputs ? SDL_GPU_STOREOP_STORE : SDL_GPU_STOREOP_DONT_CARE; // the z pass reads it
    dt.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    dt.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(cmd, &ct, 1, &dt);
    if (!pass) return false;
    // the target may be bigger than this frame; positions are in original
    // pixels (screen), the viewport and clip rectangles in the target's
    const SDL_GPUViewport viewport{0, 0, float(pixel_w), float(pixel_h), 0, 1};
    SDL_SetGPUViewport(pass, &viewport);
    const float screen[4] = {fw, fh, 0, 0};
    SDL_PushGPUVertexUniformData(cmd, 0, screen, sizeof screen);
    const SDL_Rect full{0, 0, pixel_w, pixel_h};

    // a full-frame quad through `pipe`: the tilemap layers, or the CPU front layers
    auto draw_quad = [&](SDL_GPUGraphicsPipeline *pipe) {
        SDL_BindGPUGraphicsPipeline(pass, pipe);
        SDL_SetGPUScissor(pass, &full);
        SDL_GPUBufferBinding qb{qbuf_, 0};
        SDL_BindGPUVertexBuffers(pass, 0, &qb, 1);
        if (pipe == quad_pipe_) {
            SDL_GPUTextureSamplerBinding tsb{front_, sampler_};
            SDL_BindGPUFragmentSamplers(pass, 0, &tsb, 1);
        } else {
            SDL_GPUBuffer *storage[2] = {tilepix_, tiledata_};
            SDL_BindGPUFragmentStorageBuffers(pass, 0, storage, 2);
        }
        SDL_DrawGPUPrimitives(pass, 6, 1, 0, 0);
    };
    nightona::Uniforms night_uniforms;
    if (nightona::requested() && wall_mips::buffer) {
        const bool canyon=rt::Geo::scenery_course()==1;
        const bool expert=rt::Geo::scenery_course()==2;
        auto &lighting=night_uniforms;
        lighting = expert ? nightona::expert::layout() : (canyon ? nightona::canyon::layout() : nightona::fixed_lighting());
        lighting.time = replay_light_time_ >= 0.f ? replay_light_time_
            : float(SDL_GetTicksNS() % 60000000000ull) * 1e-9f;
        lighting.pad[0] = std::clamp(nightona::dim, 0.0f, 1.0f); // penombre (nightona.hlsl nightDim)
        if (rua::beginner || canyon || expert) {
            if (const auto *cam = expert ? nightona::expert::camera(original) :
                                  (canyon ? nightona::canyon::camera(original) : nightona::course_camera(original))) {
                const float ox = float(video.crtc_x()+(w-rt::Video::W)/2+cam->center[0]);
                const float oy = float(384-cam->center[1]+video.crtc_y());
                nightona::prepare_lights(lighting,*cam,ox,oy,float(w)/pixel_w,float(h)/pixel_h);
                lighting.active = expert ? 4.f : (canyon ? 3.f : 2.f);
                lighting.service=service_light_;
            }
        }
        SDL_PushGPUFragmentUniformData(cmd,0,&lighting,sizeof lighting);
    }
    draw_quad(back_pipe_);
    if (glass_) {
        GlassScene scene{};
        gather_glass(scene,garage_shell_.car?shown:original,video,w,h,pixel_w,pixel_h,cabin_amount_,night_fixtures_,garage_shell_.windows);
        // Zero means no valid pane. Encode 0..100 as 1..101 to preserve that sentinel.
        if (scene.region[3] > 0.f) scene.region[3] = 1.f + float(glass_opacity_);
        SDL_PushGPUFragmentUniformData(cmd, night_ ? 1 : 0, &scene, sizeof scene);
    }
    if (!verts_.empty()) {
        SDL_BindGPUGraphicsPipeline(pass, poly_pipe_);
        SDL_GPUBufferBinding vb{vbuf_, 0};
        SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
        SDL_GPUBuffer *storage[6] = {texram_, luma_, xlat_, opponent_atlas_ ? opponent_atlas_ : texram_, poster_buffer ? poster_buffer : texram_,(flower_buffer && rt::cherries::expert) ? flower_buffer : wall_mips::buffer};
        SDL_BindGPUFragmentStorageBuffers(pass, 0, storage, wall_mips::buffer ? 6 : 4);
        for (size_t batch = 0; batch < scene_batches; ++batch) {
            const Batch &b = batches_[batch];
            if (!b.count) continue;
            const int x0 = b.clip.x * pixel_w / w;
            const int y0 = b.clip.y * pixel_h / h;
            const int x1 = (b.clip.x + b.clip.w) * pixel_w / w;
            const int y1 = (b.clip.y + b.clip.h) * pixel_h / h;
            if (x1 <= x0 || y1 <= y0) continue;
            const SDL_Rect clip{x0, y0, x1 - x0, y1 - y0};
            SDL_SetGPUScissor(pass, &clip);
            SDL_DrawGPUPrimitives(pass, b.count, 1, b.first, 0);
        }
    }
    if (!deferred && !hide_front) draw_quad(cpu_front ? quad_pipe_ : front_pipe_); // apres les cerisiers sinon
    SDL_EndGPURenderPass(pass);
    if (!shadow_inputs) return true;

    // Shadow inputs (dxr.hlsl step 1): the view z of the polygon that won
    // each pixel, by the depth test EQUAL against the pass above; 0 where a
    // front layer covers the 3D, or where nothing was drawn.
    SDL_GPUColorTargetInfo zt{};
    zt.texture = view_z_;
    zt.load_op = SDL_GPU_LOADOP_CLEAR;
    zt.clear_color = SDL_FColor{0, 0, 0, 0};
    zt.store_op = SDL_GPU_STOREOP_STORE;
    dt.load_op = SDL_GPU_LOADOP_LOAD;
    dt.store_op = deferred ? SDL_GPU_STOREOP_STORE : SDL_GPU_STOREOP_DONT_CARE; // les couches avant le relisent
    pass = SDL_BeginGPURenderPass(cmd, &zt, 1, &dt);
    if (!pass) return true; // the frame itself is drawn
    SDL_SetGPUViewport(pass, &viewport);
    SDL_PushGPUVertexUniformData(cmd, 0, screen, sizeof screen);
    SDL_BindGPUGraphicsPipeline(pass, z_pipe_);
    SDL_GPUBufferBinding vb{vbuf_, 0};
    SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
    auto draw_z = [&](const std::vector<ZDraw> &draws) {
        for (const ZDraw &d : draws) {
            const Batch &b = batches_[d.batch];
            const int x0 = b.clip.x * pixel_w / w;
            const int y0 = b.clip.y * pixel_h / h;
            const int x1 = (b.clip.x + b.clip.w) * pixel_w / w;
            const int y1 = (b.clip.y + b.clip.h) * pixel_h / h;
            if (x1 <= x0 || y1 <= y0) continue;
            const SDL_Rect clip{x0, y0, x1 - x0, y1 - y0};
            SDL_SetGPUScissor(pass, &clip);
            SDL_DrawGPUPrimitives(pass, d.count, 1, d.first, 0);
        }
    };
    draw_z(z_draws_); // the main camera's polygons
    if (car_z_pipe_ && !car_z_draws_.empty()) { // the player's car: negative view z
        SDL_BindGPUGraphicsPipeline(pass, car_z_pipe_);
        draw_z(car_z_draws_);
    }
    // 0 dans la z de vue sous les couches avant (pas d'ombre sur le HUD)
    auto draw_front_z = [&] {
        if (cpu_front) {
            SDL_BindGPUGraphicsPipeline(pass, z_quad_pipe_);
            SDL_GPUTextureSamplerBinding tsb{front_, sampler_};
            SDL_BindGPUFragmentSamplers(pass, 0, &tsb, 1);
        } else {
            SDL_BindGPUGraphicsPipeline(pass, z_front_pipe_);
            SDL_GPUBuffer *storage[2] = {tilepix_, tiledata_};
            SDL_BindGPUFragmentStorageBuffers(pass, 0, storage, 2);
        }
        SDL_SetGPUScissor(pass, &full);
        SDL_GPUBufferBinding qb{qbuf_, 0};
        SDL_BindGPUVertexBuffers(pass, 0, &qb, 1);
        SDL_DrawGPUPrimitives(pass, 6, 1, 0, 0);
    };
    if (!deferred) draw_front_z();
    SDL_EndGPURenderPass(pass);

    if (deferred) {
        // Cerisiers en profondeur reelle (vraie_profondeur.hlsl), apres le decor :
        // 1. la profondeur reelle du decor dans true_depth_ (D32 inverse, 0 = loin),
        //    tiree de la z de vue : seulement les pixels que chaque polygone a
        //    gagnes, sans ses texels transparents (sinon un panneau ajoure du
        //    decor percait un tronc, controle 8512 du 01/12) ; HUD et autres
        //    fenetres a 1, devant tout ;
        // 2. les cerisiers en couleur contre elle (GREATER), entre eux aussi ;
        // 3. leur z de vue, par EQUAL sur ce meme tampon (ombres DXR sur eux) ;
        // 4. les couches avant (HUD) par-dessus, et leur 0 dans la z de vue.
        if (!true_depth_ || true_depth_w_ != pixel_w || true_depth_h_ != pixel_h) {
            if (true_depth_) SDL_ReleaseGPUTexture(dev_, true_depth_), true_depth_ = nullptr;
            SDL_GPUTextureCreateInfo ti{};
            ti.type = SDL_GPU_TEXTURETYPE_2D;
            ti.format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
            ti.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
            ti.width = Uint32(pixel_w);
            ti.height = Uint32(pixel_h);
            ti.layer_count_or_depth = 1;
            ti.num_levels = 1;
            true_depth_ = SDL_CreateGPUTexture(dev_, &ti);
            true_depth_w_ = true_depth_ ? pixel_w : 0;
            true_depth_h_ = true_depth_ ? pixel_h : 0;
        }
        auto draw_cherries = [&] {
            for (size_t batch = cherry_batch_begin_; batch < batches_.size(); ++batch) {
                const Batch &b = batches_[batch];
                if (!b.count) continue;
                const int x0 = b.clip.x * pixel_w / w;
                const int y0 = b.clip.y * pixel_h / h;
                const int x1 = (b.clip.x + b.clip.w) * pixel_w / w;
                const int y1 = (b.clip.y + b.clip.h) * pixel_h / h;
                if (x1 <= x0 || y1 <= y0) continue;
                const SDL_Rect clip{x0, y0, x1 - x0, y1 - y0};
                SDL_SetGPUScissor(pass, &clip);
                SDL_DrawGPUPrimitives(pass, b.count, 1, b.first, 0);
            }
        };
        SDL_GPUDepthStencilTargetInfo tdt{};
        tdt.texture = true_depth_;
        tdt.clear_depth = 0.0f;
        tdt.load_op = SDL_GPU_LOADOP_CLEAR;
        tdt.store_op = SDL_GPU_STOREOP_STORE;
        tdt.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
        tdt.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
        if (true_depth_ && (pass = SDL_BeginGPURenderPass(cmd, nullptr, 0, &tdt))) {
            SDL_SetGPUViewport(pass, &viewport);
            SDL_PushGPUVertexUniformData(cmd, 0, screen, sizeof screen);
            SDL_BindGPUGraphicsPipeline(pass, view_depth_pipe_);
            SDL_SetGPUScissor(pass, &full);
            SDL_GPUBufferBinding quad_vb{qbuf_, 0};
            SDL_BindGPUVertexBuffers(pass, 0, &quad_vb, 1);
            SDL_GPUTextureSamplerBinding view_z_binding{view_z_, sampler_};
            SDL_BindGPUFragmentSamplers(pass, 0, &view_z_binding, 1);
            SDL_DrawGPUPrimitives(pass, 6, 1, 0, 0);
            SDL_BindGPUGraphicsPipeline(pass, true_depth_pipe_);
            SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
            draw_z(overlay_draws_);
            SDL_EndGPURenderPass(pass);

            SDL_GPUColorTargetInfo cherry_ct{};
            cherry_ct.texture = target;
            cherry_ct.load_op = SDL_GPU_LOADOP_LOAD;
            cherry_ct.store_op = SDL_GPU_STOREOP_STORE;
            tdt.load_op = SDL_GPU_LOADOP_LOAD;
            if ((pass = SDL_BeginGPURenderPass(cmd, &cherry_ct, 1, &tdt))) {
                SDL_SetGPUViewport(pass, &viewport);
                SDL_PushGPUVertexUniformData(cmd, 0, screen, sizeof screen);
                SDL_BindGPUGraphicsPipeline(pass, cherry_pipe_);
                if (glass_) {
                    // Deferred foliage has no panes but uses the same layout.
                    static constexpr GlassScene no_glass{};
                    SDL_PushGPUFragmentUniformData(cmd,night_ ? 1 : 0,&no_glass,sizeof no_glass);
                }
                if (nightona::requested() && wall_mips::buffer)
                    SDL_PushGPUFragmentUniformData(cmd,0,&night_uniforms,sizeof night_uniforms);
                SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
                SDL_GPUBuffer *storage[6] = {texram_, luma_, xlat_, opponent_atlas_ ? opponent_atlas_ : texram_,
                                             poster_buffer ? poster_buffer : texram_,
                                             (flower_buffer && rt::cherries::expert) ? flower_buffer : wall_mips::buffer};
                SDL_BindGPUFragmentStorageBuffers(pass, 0, storage, wall_mips::buffer ? 6 : 4);
                draw_cherries();
                SDL_EndGPURenderPass(pass);
            }
            SDL_GPUColorTargetInfo cherry_zt{};
            cherry_zt.texture = view_z_;
            cherry_zt.load_op = SDL_GPU_LOADOP_LOAD;
            cherry_zt.store_op = SDL_GPU_STOREOP_STORE;
            tdt.store_op = SDL_GPU_STOREOP_DONT_CARE;
            if ((pass = SDL_BeginGPURenderPass(cmd, &cherry_zt, 1, &tdt))) {
                SDL_SetGPUViewport(pass, &viewport);
                SDL_PushGPUVertexUniformData(cmd, 0, screen, sizeof screen);
                SDL_BindGPUGraphicsPipeline(pass, cherry_z_pipe_);
                SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
                draw_cherries();
                SDL_EndGPURenderPass(pass);
            }
        }
        // les couches avant, sur l'image puis dans la z de vue (D16 : leurs pipelines l'attendent)
        dt.load_op = SDL_GPU_LOADOP_LOAD;
        dt.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPUColorTargetInfo front_ct{};
        front_ct.texture = target;
        front_ct.load_op = SDL_GPU_LOADOP_LOAD;
        front_ct.store_op = SDL_GPU_STOREOP_STORE;
        if ((pass = SDL_BeginGPURenderPass(cmd, &front_ct, 1, &dt))) {
            SDL_SetGPUViewport(pass, &viewport);
            SDL_PushGPUVertexUniformData(cmd, 0, screen, sizeof screen);
            if (!hide_front) draw_quad(cpu_front ? quad_pipe_ : front_pipe_);
            SDL_EndGPURenderPass(pass);
        }
        SDL_GPUColorTargetInfo front_zt{};
        front_zt.texture = view_z_;
        front_zt.load_op = SDL_GPU_LOADOP_LOAD;
        front_zt.store_op = SDL_GPU_STOREOP_STORE;
        dt.store_op = SDL_GPU_STOREOP_DONT_CARE;
        if ((pass = SDL_BeginGPURenderPass(cmd, &front_zt, 1, &dt))) {
            SDL_SetGPUViewport(pass, &viewport);
            SDL_PushGPUVertexUniformData(cmd, 0, screen, sizeof screen);
            draw_front_z();
            SDL_EndGPURenderPass(pass);
        }
    }

    shadow_frame_.width = pixel_w;
    shadow_frame_.height = pixel_h;
    shadow_frame_.to_screen[0] = float(w) / float(pixel_w);
    shadow_frame_.to_screen[1] = float(h) / float(pixel_h);
    if (main_camera_ >= cameras_.size()) return true;
    const auto camera = cameras_.begin() + main_camera_;
    shadow_frame_.origin[0] = camera->first[0];
    shadow_frame_.origin[1] = camera->first[1];
    shadow_frame_.focus[0] = camera->first[2];
    shadow_frame_.focus[1] = camera->first[3];
    const auto car = car_camera_ < cameras_.size() ? cameras_.begin() + car_camera_ : camera;
    shadow_frame_.origin2[0] = car->first[0];
    shadow_frame_.origin2[1] = car->first[1];
    shadow_frame_.focus2[0] = car->first[2];
    shadow_frame_.focus2[1] = car->first[3];
    shadow_frame_.cutout_xyz = &cutout_xyz_;
    shadow_frame_.cutout_records = &cutout_records_;
    shadow_frame_.tex0 = have_mem ? mem.tex0 : nullptr;
    shadow_frame_.tex1 = have_mem ? mem.tex1 : nullptr;
    shadow_frame_.tex_generation = mem.tex_generation;
    shadow_frame_.cherries = {};
    if (const auto *vertices = cherry_grove_.static_shadow_triangles()) {
        shadow_frame_.cherries.xyz = vertices;
        shadow_frame_.cherries.epoch = rt::cherries::epoch;
        shadow_frame_.cherries.transform = cherry_grove_.shadow_transform(camera->first[2], camera->first[3]);
    }
    frame_w_ = w, frame_h_ = h;
    shadow_ready_ = true;
    return true;
}

bool GpuRenderer::enable_shadows() {
    if (shadows_) return true;
    if (!ok() || !(SDL_GetGPUShaderFormats(dev_) & SDL_GPU_SHADERFORMAT_DXIL)) return false;
    auto dxil = [&](const unsigned char *code, size_t size, const char *entry, SDL_GPUShaderStage stage,
                    int uniforms, int samplers, int storage_buffers) {
        SDL_GPUShaderCreateInfo si{};
        si.stage = stage;
        si.format = SDL_GPU_SHADERFORMAT_DXIL;
        si.code = code;
        si.code_size = size;
        si.entrypoint = entry;
        si.num_uniform_buffers = Uint32(uniforms);
        si.num_samplers = Uint32(samplers);
        si.num_storage_buffers = Uint32(storage_buffers);
        return SDL_CreateGPUShader(dev_, &si);
    };
    SDL_GPUShader *vs_poly = dxil(k_vs_poly_dxil, sizeof k_vs_poly_dxil, "vs_poly", SDL_GPU_SHADERSTAGE_VERTEX, 1, 0, 0);
    SDL_GPUShader *vs_quad = dxil(k_vs_quad_dxil, sizeof k_vs_quad_dxil, "vs_quad", SDL_GPU_SHADERSTAGE_VERTEX, 1, 0, 0);
    SDL_GPUShader *ps_z = dxil(geometric_light()?fil_z0:k_ps_view_z_dxil, geometric_light()?sizeof fil_z0:sizeof k_ps_view_z_dxil, "ps_view_z", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0, 0);
    SDL_GPUShader *ps_z2 = dxil(geometric_light()?fil_z1:k_ps_view_z2_dxil, geometric_light()?sizeof fil_z1:sizeof k_ps_view_z2_dxil, "ps_view_z2", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0, 0);
    SDL_GPUShader *ps_front = dxil(k_ps_front_z_dxil, sizeof k_ps_front_z_dxil, "ps_front_z",
                                   SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0, 2);
    SDL_GPUShader *ps_quad = dxil(k_ps_quad_z_dxil, sizeof k_ps_quad_z_dxil, "ps_quad_z", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1, 0);
    SDL_GPUShader *ps_shade = dxil(k_ps_shade_dxil, sizeof k_ps_shade_dxil, "ps_shade", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1, 0);
    const bool shaders = vs_poly && vs_quad && ps_z && ps_front && ps_quad && ps_shade;

    SDL_GPUColorTargetDescription z_color{};
    z_color.format = geometric_light()?SDL_GPU_TEXTUREFORMAT_R32G32_FLOAT:SDL_GPU_TEXTUREFORMAT_R32_FLOAT;
    SDL_GPUVertexBufferDescription pvb{0, sizeof(PolyVertex), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
    SDL_GPUVertexAttribute pattr[6] = {
        {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, Uint32(offsetof(PolyVertex, x))},
        {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT, Uint32(offsetof(PolyVertex, depth))},
        {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, Uint32(offsetof(PolyVertex, ooz))},
        {3, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, Uint32(offsetof(PolyVertex, r))},
        {4, 0, SDL_GPU_VERTEXELEMENTFORMAT_UINT4, Uint32(offsetof(PolyVertex, info))},
        {5, 0, SDL_GPU_VERTEXELEMENTFORMAT_UINT2, Uint32(offsetof(PolyVertex, more))},
    };
    SDL_GPUGraphicsPipelineCreateInfo pi{};
    pi.vertex_shader = vs_poly;
    pi.fragment_shader = ps_z;
    pi.vertex_input_state.vertex_buffer_descriptions = &pvb;
    pi.vertex_input_state.num_vertex_buffers = 1;
    pi.vertex_input_state.vertex_attributes = pattr;
    pi.vertex_input_state.num_vertex_attributes = 6;
    pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pi.depth_stencil_state.enable_depth_test = true;
    pi.depth_stencil_state.enable_depth_write = false;
    pi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_EQUAL; // only the polygon that won the pixel
    pi.target_info.color_target_descriptions = &z_color;
    pi.target_info.num_color_targets = 1;
    pi.target_info.depth_stencil_format = main_depth_format_;
    pi.target_info.has_depth_stencil_target = true;
    if (shaders) z_pipe_ = SDL_CreateGPUGraphicsPipeline(dev_, &pi);
    if (shaders && ps_z2) { // optional: without it the car simply gets no shadow
        pi.fragment_shader = ps_z2;
        car_z_pipe_ = SDL_CreateGPUGraphicsPipeline(dev_, &pi);
    }
    if (shaders && cherry_pipe_) { // cerisiers en profondeur reelle (facultatif : sinon l'ordre du peintre)
        pi.fragment_shader = ps_z; // leur z de vue, EQUAL sur le tampon D32 inverse
        pi.target_info.depth_stencil_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
        cherry_z_pipe_ = SDL_CreateGPUGraphicsPipeline(dev_, &pi);
        if (SDL_GPUShader *ps_true = dxil(k_ps_true_depth_dxil, sizeof k_ps_true_depth_dxil, "ps_true_depth",
                                          SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0, 0)) {
            pi.fragment_shader = ps_true; // la profondeur reelle du decor, sans couleur
            pi.depth_stencil_state.enable_depth_write = true;
            pi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_GREATER;
            pi.target_info.color_target_descriptions = nullptr;
            pi.target_info.num_color_targets = 0;
            true_depth_pipe_ = SDL_CreateGPUGraphicsPipeline(dev_, &pi);
            SDL_ReleaseGPUShader(dev_, ps_true);
        }
        if (!cherry_z_pipe_ || !true_depth_pipe_)
            SDL_Log("Cerisiers en profondeur reelle indisponibles : %s", SDL_GetError());
    }

    SDL_GPUVertexBufferDescription qvb{0, sizeof(QuadVertex), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
    SDL_GPUVertexAttribute qattr[2] = {
        {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, Uint32(offsetof(QuadVertex, x))},
        {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, Uint32(offsetof(QuadVertex, u))},
    };
    SDL_GPUGraphicsPipelineCreateInfo qi{};
    qi.vertex_shader = vs_quad;
    qi.vertex_input_state.vertex_buffer_descriptions = &qvb;
    qi.vertex_input_state.num_vertex_buffers = 1;
    qi.vertex_input_state.vertex_attributes = qattr;
    qi.vertex_input_state.num_vertex_attributes = 2;
    qi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    qi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    qi.target_info.color_target_descriptions = &z_color;
    qi.target_info.num_color_targets = 1;
    qi.target_info.depth_stencil_format = main_depth_format_;
    qi.target_info.has_depth_stencil_target = true; // same pass as the z of the polygons
    if (shaders) {
        qi.fragment_shader = ps_front;
        z_front_pipe_ = SDL_CreateGPUGraphicsPipeline(dev_, &qi);
        qi.fragment_shader = ps_quad;
        z_quad_pipe_ = SDL_CreateGPUGraphicsPipeline(dev_, &qi);
    }
    // the frame times the light, plus the light shafts: src.rgb + dst * src.a
    // (dxr.hlsl ps_shade), its own pass (no depth); without shafts src.rgb
    // is 0 and this is dst * light as before
    SDL_GPUColorTargetDescription shade{};
    shade.format = frame_format_;
    shade.blend_state.enable_blend = true;
    shade.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    shade.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    shade.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
    shade.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
    shade.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    shade.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    qi.target_info.color_target_descriptions = &shade;
    qi.target_info.has_depth_stencil_target = false;
    qi.target_info.depth_stencil_format = SDL_GPU_TEXTUREFORMAT_INVALID;
    if (shaders) {
        qi.fragment_shader = ps_shade;
        shade_pipe_ = SDL_CreateGPUGraphicsPipeline(dev_, &qi);
    }
    if (shaders && cherry_pipe_) { // profondeur reelle du decor, depuis la z de vue (plein ecran, sans couleur)
        if (SDL_GPUShader *ps_view_depth = dxil(k_ps_depth_from_view_z_dxil, sizeof k_ps_depth_from_view_z_dxil,
                                                "ps_depth_from_view_z", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1, 0)) {
            qi.fragment_shader = ps_view_depth;
            qi.target_info.color_target_descriptions = nullptr;
            qi.target_info.num_color_targets = 0;
            qi.target_info.has_depth_stencil_target = true;
            qi.target_info.depth_stencil_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
            qi.depth_stencil_state.enable_depth_test = true;
            qi.depth_stencil_state.enable_depth_write = true;
            qi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_ALWAYS;
            view_depth_pipe_ = SDL_CreateGPUGraphicsPipeline(dev_, &qi);
            SDL_ReleaseGPUShader(dev_, ps_view_depth);
        }
        if (!view_depth_pipe_) SDL_Log("Cerisiers en profondeur reelle indisponibles : %s", SDL_GetError());
    }
    for (SDL_GPUShader *s : {vs_poly, vs_quad, ps_z, ps_z2, ps_front, ps_quad, ps_shade})
        if (s) SDL_ReleaseGPUShader(dev_, s);
    if (!z_pipe_ || !z_front_pipe_ || !z_quad_pipe_ || !shade_pipe_) {
        error_ = std::string("shadow pipelines: ") + SDL_GetError();
        for (SDL_GPUGraphicsPipeline **p : {&z_pipe_, &z_front_pipe_, &z_quad_pipe_, &shade_pipe_, &car_z_pipe_})
            if (*p) SDL_ReleaseGPUGraphicsPipeline(dev_, *p), *p = nullptr;
        return false;
    }
    shadows_ = true;
    return true;
}

// The view z and light textures, the target's size; their D3D12 resources
// come back through the creation properties (patch 0002).
bool GpuRenderer::ensure_shadow_targets(int pixel_w, int pixel_h) {
    if (view_z_ && pixel_w == shadow_frame_.width && pixel_h == shadow_frame_.height && shadow_frame_.view_z &&
        shadow_frame_.light)
        return true;
    if (view_z_) SDL_ReleaseGPUTexture(dev_, view_z_), view_z_ = nullptr;
    if (light_) SDL_ReleaseGPUTexture(dev_, light_), light_ = nullptr;
    shadow_frame_ = ShadowFrame{};
    auto make = [&](SDL_GPUTextureFormat format, SDL_GPUTextureUsageFlags usage, void *&resource) {
        SDL_GPUTextureCreateInfo ti{};
        ti.type = SDL_GPU_TEXTURETYPE_2D;
        ti.format = format;
        ti.usage = usage;
        ti.width = Uint32(pixel_w);
        ti.height = Uint32(pixel_h);
        ti.layer_count_or_depth = 1;
        ti.num_levels = 1;
        ti.props = SDL_CreateProperties();
        SDL_GPUTexture *texture = SDL_CreateGPUTexture(dev_, &ti);
        resource = SDL_GetPointerProperty(ti.props, "SDL.gpu.texture.d3d12.resource", nullptr);
        SDL_DestroyProperties(ti.props);
        return texture;
    };
    // both stay in SDL's default state for a sampled texture (all shader resource)
    view_z_ = make(geometric_light()?SDL_GPU_TEXTUREFORMAT_R32G32_FLOAT:SDL_GPU_TEXTUREFORMAT_R32_FLOAT, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER,
                   shadow_frame_.view_z);
    light_ = make(SDL_GPU_TEXTUREFORMAT_R8G8_UNORM, // light, light shafts
                  SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE, shadow_frame_.light);
    shadow_frame_.width = pixel_w;
    shadow_frame_.height = pixel_h;
    return view_z_ && light_ && shadow_frame_.view_z && shadow_frame_.light;
}

// dxr.hlsl step 3: the target times the light the DXR pass wrote.
bool GpuRenderer::apply_shadow(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *target) {
    if (!shadows_ || !light_ || !frame_w_) return false;
    SDL_GPUColorTargetInfo ct{};
    ct.texture = target;
    ct.load_op = SDL_GPU_LOADOP_LOAD;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(cmd, &ct, 1, nullptr);
    if (!pass) return false;
    const SDL_GPUViewport viewport{0, 0, float(shadow_frame_.width), float(shadow_frame_.height), 0, 1};
    SDL_SetGPUViewport(pass, &viewport);
    const SDL_Rect full{0, 0, shadow_frame_.width, shadow_frame_.height};
    SDL_SetGPUScissor(pass, &full);
    const float screen[4] = {float(frame_w_), float(frame_h_), 0, 0};
    SDL_PushGPUVertexUniformData(cmd, 0, screen, sizeof screen);
    SDL_BindGPUGraphicsPipeline(pass, shade_pipe_);
    SDL_GPUBufferBinding qb{qbuf_, 0};
    SDL_BindGPUVertexBuffers(pass, 0, &qb, 1);
    SDL_GPUTextureSamplerBinding tsb{light_, sampler_};
    SDL_BindGPUFragmentSamplers(pass, 0, &tsb, 1);
    SDL_DrawGPUPrimitives(pass, 6, 1, 0, 0);
    SDL_EndGPURenderPass(pass);
    return true;
}

} // namespace app
