// Halos et eclats en etoile des lumieres de nuit (Nightona). Voir
// night_glow.hlsl pour les quatre passes. S'applique a l'image du jeu juste
// apres son rendu (et ses ombres), avant sa mise a l'ecran et le menu : le
// HUD, marque alpha 0 par gpu_renderer.cpp de nuit, n'emet rien.
// Cout : trois petites passes au quart de la resolution, une passe d'ajout.
#pragma once

#include <SDL3/SDL_gpu.h>
#include <algorithm>
#include <cmath>
#include "app/gpu/night_glow_gen.h"
#include "app/gpu/night_msl.h"
#include <cstring>

namespace app {

class NightGlow {
public:
    NightGlow() = default;
    NightGlow(const NightGlow &) = delete;
    NightGlow &operator=(const NightGlow &) = delete;
    ~NightGlow() { reset(); }

    // target_format : celui de l'image du jeu (B8G8R8A8_UNORM).
    bool init(SDL_GPUDevice *device, SDL_GPUTextureFormat target_format) {
        device_ = device;
        SDL_GPUShaderCreateInfo info{};
        info.format = SDL_GPU_SHADERFORMAT_DXIL;
        info.stage = SDL_GPU_SHADERSTAGE_VERTEX;
        info.entrypoint = "vs_glow";
        info.code = k_vs_glow_dxil;
        info.code_size = sizeof k_vs_glow_dxil;
#if defined(__APPLE__) && !defined(M2_MOBILE)
        const bool metal = (SDL_GetGPUShaderFormats(device_) & SDL_GPU_SHADERFORMAT_MSL) != 0;
        if (metal) {
            info.format = SDL_GPU_SHADERFORMAT_MSL;
            info.entrypoint = "main0";
            info.code = reinterpret_cast<const Uint8 *>(k_night_vs_glow_msl);
            info.code_size = std::strlen(k_night_vs_glow_msl);
        }
#endif
        SDL_GPUShader *vs = SDL_CreateGPUShader(device_, &info);
        if (!vs) return false;
        auto pipeline = [&](const char *entry, const unsigned char *code, size_t size, bool add) {
            SDL_GPUShaderCreateInfo ps{};
            ps.format = SDL_GPU_SHADERFORMAT_DXIL;
            ps.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
            ps.entrypoint = entry;
            ps.code = code;
            ps.code_size = size;
            ps.num_samplers = 1;
            ps.num_uniform_buffers = 1;
#if defined(__APPLE__) && !defined(M2_MOBILE)
            if (metal) {
                const char *source = add ? k_night_ps_glow_add_msl :
                    code == k_ps_glow_gather_dxil ? k_night_ps_glow_gather_msl :
                    code == k_ps_glow_emit_dxil ? k_night_ps_glow_emit_msl : k_night_ps_glow_flare_msl;
                ps.format = SDL_GPU_SHADERFORMAT_MSL;
                ps.entrypoint = "main0";
                ps.code = reinterpret_cast<const Uint8 *>(source);
                ps.code_size = std::strlen(source);
                ps.num_uniform_buffers = add ? 0 : 1;
            }
#endif
            SDL_GPUShader *shader = SDL_CreateGPUShader(device_, &ps);
            if (!shader) return static_cast<SDL_GPUGraphicsPipeline *>(nullptr);
            SDL_GPUColorTargetDescription color{};
            color.format = add ? target_format : kGlowFormat;
            if (add) { // ecran : c = s + d (1 - s), jamais au-dela du blanc ; alpha remis a 1
                color.blend_state.enable_blend = true;
                color.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
                color.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_COLOR;
                color.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
                color.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
                color.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
                color.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
            }
            SDL_GPUGraphicsPipelineCreateInfo pi{};
            pi.vertex_shader = vs;
            pi.fragment_shader = shader;
            pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
            pi.target_info.color_target_descriptions = &color;
            pi.target_info.num_color_targets = 1;
            SDL_GPUGraphicsPipeline *p = SDL_CreateGPUGraphicsPipeline(device_, &pi);
            SDL_ReleaseGPUShader(device_, shader);
            return p;
        };
        gather_ = pipeline("ps_glow_gather", k_ps_glow_gather_dxil, sizeof k_ps_glow_gather_dxil, false);
        emit_ = pipeline("ps_glow_emit", k_ps_glow_emit_dxil, sizeof k_ps_glow_emit_dxil, false);
        flare_ = pipeline("ps_glow_flare", k_ps_glow_flare_dxil, sizeof k_ps_glow_flare_dxil, false);
        add_ = pipeline("ps_glow_add", k_ps_glow_add_dxil, sizeof k_ps_glow_add_dxil, true);
        SDL_ReleaseGPUShader(device_, vs);
        SDL_GPUSamplerCreateInfo s{};
        s.min_filter = s.mag_filter = SDL_GPU_FILTER_LINEAR;
        s.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
        s.address_mode_u = s.address_mode_v = s.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        s.max_lod = 16.0f;
        sampler_ = SDL_CreateGPUSampler(device_, &s);
        if (!gather_ || !emit_ || !flare_ || !add_ || !sampler_) {
            reset();
            return false;
        }
        return true;
    }
    bool ok() const { return add_ != nullptr; }

    // image : l'image du jeu (niveau 0), pixel_w x pixel_h pixels, dont
    // supersample x supersample par pixel affiche. halo, star : 0..100 (%).
    void apply(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *image, Uint32 pixel_w, Uint32 pixel_h,
               Uint32 supersample, int halo, int star) {
        if (!ok() || (halo <= 0 && star <= 0) || !pixel_w || !pixel_h) return;
        const Uint32 block = 4 * std::max(1u, supersample);
        const Uint32 w = std::max(1u, (pixel_w + block - 1) / block), h = std::max(1u, (pixel_h + block - 1) / block);
        if (!ensure(w, h)) return;
        Settings u{};
        // 1. le bloc sous chaque texel du quart : sa lumiere la plus vive
        u.source_texel[0] = 1.0f / float(pixel_w);
        u.source_texel[1] = 1.0f / float(pixel_h);
        u.taps = float(std::min(4u, block / 2));
        draw(cmd, gather_, image, small_, u);
        SDL_GenerateMipmapsForGPUTexture(cmd, small_);
        // 2. ce qui domine ses alentours (environ 32 pixels affiches)
        u.source_texel[0] = 1.0f / float(w);
        u.source_texel[1] = 1.0f / float(h);
        u.surround_lod = float(std::min<Uint32>(3, levels_ - 1));
        draw(cmd, emit_, small_, emit_tex_, u);
        SDL_GenerateMipmapsForGPUTexture(cmd, emit_tex_); // niveau 1 : le halo
        // 3. halo et etoile ; tailles proportionnelles a la hauteur de l'image
        u.halo_radius = std::max(2.0f, float(h) * 0.028f);
        u.star_length = std::max(4.0f, float(h) * 0.075f);
        u.halo_gain = float(std::clamp(halo, 0, 100)) * 0.014f;
        u.star_gain = float(std::clamp(star, 0, 100)) * 0.012f;
        draw(cmd, flare_, emit_tex_, flare_tex_, u);
        // 4. ajout sur l'image
        draw(cmd, add_, flare_tex_, image, u, true);
    }

    void reset() {
        if (!device_) return;
        for (SDL_GPUTexture **t : {&small_, &emit_tex_, &flare_tex_})
            if (*t) SDL_ReleaseGPUTexture(device_, *t), *t = nullptr;
        for (SDL_GPUGraphicsPipeline **p : {&gather_, &emit_, &flare_, &add_})
            if (*p) SDL_ReleaseGPUGraphicsPipeline(device_, *p), *p = nullptr;
        if (sampler_) SDL_ReleaseGPUSampler(device_, sampler_), sampler_ = nullptr;
        width_ = height_ = 0;
    }

private:
    static constexpr auto kGlowFormat = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
    struct Settings { // night_glow.hlsl GlowSettings
        float source_texel[2];
        float taps, halo_radius, star_length, halo_gain, star_gain, surround_lod;
    };

    bool ensure(Uint32 w, Uint32 h) {
        if (small_ && w == width_ && h == height_) return true;
        for (SDL_GPUTexture **t : {&small_, &emit_tex_, &flare_tex_})
            if (*t) SDL_ReleaseGPUTexture(device_, *t), *t = nullptr;
        Uint32 levels = 1;
        while (levels < 4 && (std::min(w, h) >> levels) >= 1) ++levels;
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = kGlowFormat;
        info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        info.width = w;
        info.height = h;
        info.layer_count_or_depth = 1;
        info.num_levels = levels;
        small_ = SDL_CreateGPUTexture(device_, &info);
        info.num_levels = std::min<Uint32>(2, levels);
        emit_tex_ = SDL_CreateGPUTexture(device_, &info);
        info.num_levels = 1;
        flare_tex_ = SDL_CreateGPUTexture(device_, &info);
        if (!small_ || !emit_tex_ || !flare_tex_) {
            for (SDL_GPUTexture **t : {&small_, &emit_tex_, &flare_tex_})
                if (*t) SDL_ReleaseGPUTexture(device_, *t), *t = nullptr;
            width_ = height_ = 0;
            return false;
        }
        width_ = w;
        height_ = h;
        levels_ = levels;
        return true;
    }

    void draw(SDL_GPUCommandBuffer *cmd, SDL_GPUGraphicsPipeline *pipe, SDL_GPUTexture *from,
              SDL_GPUTexture *to, const Settings &u, bool keep = false) {
        SDL_GPUColorTargetInfo ct{};
        ct.texture = to;
        ct.load_op = keep ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_DONT_CARE;
        ct.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(cmd, &ct, 1, nullptr);
        if (!pass) return;
        SDL_BindGPUGraphicsPipeline(pass, pipe);
        const SDL_GPUTextureSamplerBinding b{from, sampler_};
        SDL_BindGPUFragmentSamplers(pass, 0, &b, 1);
        SDL_PushGPUFragmentUniformData(cmd, 0, &u, sizeof u);
        SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
        SDL_EndGPURenderPass(pass);
    }

    SDL_GPUDevice *device_ = nullptr;
    SDL_GPUGraphicsPipeline *gather_ = nullptr, *emit_ = nullptr, *flare_ = nullptr, *add_ = nullptr;
    SDL_GPUSampler *sampler_ = nullptr;
    SDL_GPUTexture *small_ = nullptr, *emit_tex_ = nullptr, *flare_tex_ = nullptr;
    Uint32 width_ = 0, height_ = 0, levels_ = 1;
};

} // namespace app
