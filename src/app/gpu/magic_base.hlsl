// Shaders for the hardware (SDL_GPU) renderer: one source for every backend.
// scripts/build_shaders.py compiles it with DXC to SPIR-V (Vulkan) and DXIL
// (Direct3D 12), and SPIRV-Cross turns the SPIR-V into MSL (Metal); the result
// is src/app/gpu/shaders_gen.h. Resource spaces follow SDL_GPU: vertex
// uniforms space1; fragment textures and samplers space2.

struct Screen { float2 size; float2 pad; }; // the render target, in pixels
[[vk::binding(0, 1)]] cbuffer ScreenUBO : register(b0, space1) { Screen screen; };

// Model 2 polygons, already projected to screen pixels (model2_3d_project).
// depth: the polygon's place in the hardware's draw order; the depth test keeps
// the earlier one, as the rasterizer's "first to fill a pixel wins". oz: 1/z,
// u/z, v/z at the vertex (render_one's p[0..2]), interpolated linearly in
// screen space as the rasterizer's plane equations are. The rest is the
// polygon's texture state, decoded on the CPU as render_one does:
//   info.x: renderer (bits 0-1), checker 2, wrap x 3, wrap y 4, mirror x 5,
//           mirror y 6, microtexture 7, its min LOD 8-9, sheets swapped 10,
//           max mip level 12-16, log2(width / 32) 17-19, log2(height / 32) 20-22
//   info.y: texx | texy << 16      info.z: utexx | utexy << 16
//   info.w: lumabase | luma << 16  more.x: texlod (int)  more.y: palette colour (RGB555)
struct PolyIn {
    float2 pos : TEXCOORD0;
    float depth : TEXCOORD1;
    float3 oz : TEXCOORD2;
    float4 color : TEXCOORD3;
    uint4 info : TEXCOORD4;
    uint2 more : TEXCOORD5;
};
struct PolyOut {
    float4 pos : SV_Position;
    noperspective float3 oz : TEXCOORD0;
    nointerpolation float4 color : TEXCOORD1;
    nointerpolation uint4 info : TEXCOORD2;
    nointerpolation uint2 more : TEXCOORD3;
    noperspective float2 road : TEXCOORD4;
};

PolyOut vs_poly(PolyIn i) {
    PolyOut o;
    o.pos = float4(i.pos.x / screen.size.x * 2.0 - 1.0, 1.0 - i.pos.y / screen.size.y * 2.0, i.depth, 1.0);
    o.oz = i.oz;
    o.color = i.color;
    o.road = i.color.rg;
    o.info = i.info;
    o.more = i.more;
    return o;
}

// Fragment data (read-only storage buffers, space2, as SDL_GPU orders them):
// texture RAM (sheet 0 then sheet 1, 0x80000 dwords each, as the rasterizer
// reads them), the luma RAM (one entry per dword, low byte), and the colour
// translation table with the rasterizer's gamma already applied.
[[vk::binding(0, 2)]] StructuredBuffer<uint> texram : register(t0, space2);
[[vk::binding(1, 2)]] StructuredBuffer<uint> lumaram : register(t1, space2);
[[vk::binding(2, 2)]] StructuredBuffer<uint> xlat : register(t2, space2);

[[vk::binding(3, 2)]] StructuredBuffer<uint> opponent_atlas : register(t3, space2);

float3 opponent_texel(uint offset, uint width, int2 p, int2 limit) {
    const uint c = opponent_atlas[offset + dot(uint2(clamp(p, 0, limit)), uint2(1, width))];
    return float3(c & 255u, (c >> 8u) & 255u, (c >> 16u) & 255u) / 255.0;
}

// Anisotropic filtering of the atlas on Magic painted panels.
// The projector narrows the roof along Y much more than X in chase view.
// Approximate a screen pixel with one to eight samples along its major axis.
float3 magicLevel(float2 uv, uint surface, uint level) {
    uint2 dims=uint2(256,128)>>level;
    uint offset=surface*43520u + 43690u-(43690u>>(level*2u));
    float2 xy=saturate(uv)*dims-.5;
    int2 p=int2(floor(xy)), lim=int2(dims)-1;
    float2 w=frac(xy);
    return lerp(lerp(opponent_texel(offset,dims.x,p,lim),opponent_texel(offset,dims.x,p+int2(1,0),lim),w.x),
                lerp(opponent_texel(offset,dims.x,p+int2(0,1),lim),opponent_texel(offset,dims.x,p+int2(1,1),lim),w.x),w.y);
}
float4 magicPaint(float2 uv, float2 dx, float2 dy, uint surface,uint shade){
    float2 size=float2(256.,128.);
    float2 gx=dx*size,gy=dy*size;
    float a=gx.x*gx.x+gy.x*gy.x,b=gx.x*gx.y+gy.x*gy.y,d=gx.y*gx.y+gy.y*gy.y;
    float delta=sqrt(max(0.,(a-d)*(a-d)+4.*b*b));
    float big2=max(0.,.5*(a+d+delta));
    float major=sqrt(big2);
    float2 axis=a>=d?float2(big2-d,b):float2(b,big2-a);
    float n=dot(axis,axis);
    axis=n<1e-10?float2(1,0):axis*rsqrt(n);
    float minor=max(1.,max(major*.125,sqrt(max(0.,.5*(a+d-delta)))));
    float lod=clamp(log2(minor)-.28,0.,3.);
    uint mip=(uint)lod;
    int taps=clamp(int(ceil(major/minor)),1,8);
    float2 step=axis*(major/float(taps))/size;
    float3 acc=0.;
    [loop] for(int j=0;j<taps;j++) {
        float2 q=uv+step*(float(j)-.5*(taps-1));
        float3 s=magicLevel(q,surface,mip);
        if(frac(lod)>.001)s=lerp(s,magicLevel(q,surface,min(mip+1u,3u)),frac(lod));
        acc+=s;
    }
    return float4(saturate(acc*(float(shade)/127./float(taps))),1.);
}

float4 opponent_paint(float2 uv, float2 footprint, uint surface, uint shade) {
    const uint2 base = uint2(256u, 128u);
    const float2 projected = footprint * float2(base);
    const uint level = uint(clamp(floor(log2(max(1.0, max(projected.x, projected.y)))), 0.0, 3.0));
    const uint2 dims = base >> level;
    const uint offset = surface * 43520u + 43690u - (43690u >> (level * 2u));
    const float2 xy = saturate(uv) * float2(dims) - 0.5;
    const int2 start = int2(floor(xy));
    const float2 weight = frac(xy);
    const int2 limit = int2(dims) - 1;
    const float3 a = lerp(opponent_texel(offset, dims.x, start, limit),
                          opponent_texel(offset, dims.x, start + int2(1, 0), limit), weight.x);
    const float3 b = lerp(opponent_texel(offset, dims.x, start + int2(0, 1), limit),
                          opponent_texel(offset, dims.x, start + int2(1, 1), limit), weight.x);
    return float4(saturate(lerp(a, b, weight.y) * (float(shade) / 127.0)), 1.0);
}

static const uint log2_table[128] = {0, 2, 5, 8, 11, 14, 16, 19, 22, 25, 27, 30, 33, 35, 38, 40, 43, 46, 48, 51, 53, 56, 58, 61, 63, 65, 68, 70, 73, 75, 77, 80, 82, 84, 87, 89, 91, 93, 96, 98, 100, 102, 104, 106, 109, 111, 113, 115, 117, 119, 121, 123, 125, 127, 129, 132, 134, 136, 138, 140, 141, 143, 145, 147, 149, 151, 153, 155, 157, 159, 161, 162, 164, 166, 168, 170, 172, 173, 175, 177, 179, 181, 182, 184, 186, 188, 189, 191, 193, 194, 196, 198, 200, 201, 203, 205, 206, 208, 209, 211, 213, 214, 216, 218, 219, 221, 222, 224, 225, 227, 229, 230, 232, 233, 235, 236, 238, 239, 241, 242, 244, 245, 247, 248, 250, 251, 253, 254};

// raster.cpp fast_log2
int fast_log2(float value) {
    if (value < 0.0) return 0;
    const uint ival = asuint(value) >> 16;
    const int e = int(ival >> 7) - 127;
    return (e << 8) | int(log2_table[ival & 127u]);
}

// x86 cvttss2si: NaN and out of range give INT32_MIN (raster.cpp to_s32)
int to_s32(float f) {
    if (!(f >= -2147483648.0 && f < 2147483648.0)) return int(0x80000000u);
    return int(f);
}

uint lerp8(uint x, uint y, uint a) { return (x + (((y - x) * a) >> 8)) & 0x00ff00ffu; } // raster.cpp LERP

// raster.cpp get_texel
uint get_texel(uint base_x, uint base_y, int x, int y, uint sheet) {
    int x2 = int(base_x) + x;
    int y2 = int(base_y) + y;
    if (x2 >= 1024) { // sheets are mapped 2048x1024, stored 1024x2048
        x2 -= 1024;
        y2 ^= 1024;
    }
    const uint offset = uint((y2 / 2) * 512 + (x2 / 2));
    uint texel = texram[sheet * 0x80000u + ((offset >> 1) & 0x7ffffu)];
    if (offset & 1u) texel >>= 16;
    if ((y & 1) == 0) texel >>= 8;
    if ((x & 1) == 0) texel >>= 4;
    return texel & 0x0fu;
}

// raster.cpp fetch_bilinear_texel; level -1 is the microtexture
uint fetch_texel(uint4 info, int level, int u, int v, bool translucent, float2 footprint) {
    const uint flags = info.x;
    const bool swap = (flags >> 10) & 1u;
    uint tex_width, tex_height, tex_x, tex_y, sheet;
    if (level == -1) {
        tex_width = 128u;
        tex_height = 128u;
        tex_x = info.z & 0xffffu;
        tex_y = info.z >> 16;
        sheet = swap ? 0u : 1u; // texsheet[1]
        const uint sh = 1u << ((flags >> 8) & 3u);
        u <<= sh;
        v <<= sh;
        footprint *= float(1u << sh);
    } else {
        const uint texx = info.y & 0xffffu, texy = info.y >> 16;
        tex_width = (32u << ((flags >> 17) & 7u)) >> uint(level);
        tex_height = (32u << ((flags >> 20) & 7u)) >> uint(level);
        tex_x = ((texx - 2048u) >> uint(level)) & 2047u;
        tex_y = ((texy - 1024u) >> uint(level)) & 1023u;
        sheet = ((level & 1) != 0) != swap ? 1u : 0u; // texsheet[level & 1]
        u >>= level;
        v >>= level;
        footprint *= 1.0 / float(1u << level);
    }
    if (((flags >> 5) & 1u) && (u & int(tex_width << 8)) != 0) u = ~u;
    if (((flags >> 6) & 1u) && (v & int(tex_height << 8)) != 0) v = ~v;
    u -= 0x80;
    v -= 0x80;
    uint ufrac = uint(u) & 0xffu;
    uint vfrac = uint(v) & 0xffu;
    int u0 = int(uint(u >> 8) & (tex_width - 1u));
    int u1 = int(uint(u0 + 1) & (tex_width - 1u));
    int v0 = int(uint(v >> 8) & (tex_height - 1u));
    int v1 = int(uint(v0 + 1) & (tex_height - 1u));
    if (!((flags >> 3) & 1u) && u1 == 0) {
        if (ufrac >= 0x80u) { u0 = u1; u1++; ufrac = 0u; }
        else { u1 = u0; u0--; ufrac = 0x100u; }
    }
    if (!((flags >> 4) & 1u) && v1 == 0) {
        if (vfrac >= 0x80u) { v0 = 0; v1++; vfrac = 0u; }
        else { v1 = v0; v0--; vfrac = 0x100u; }
    }
    // Native mode uses screen-space derivatives to keep the blend
    // centered on the texel edge within one output pixel.
    if ((flags & (1u << 23)) != 0u) {
        const float2 blend = saturate((float2(ufrac, vfrac) - 128.0) /
                                      (256.0 * clamp(footprint, 1.0/256.0, 1.0)) + 0.5);
        ufrac = uint(blend.x * 256.0 + 0.5);
        vfrac = uint(blend.y * 256.0 + 0.5);
    }
    uint t00 = get_texel(tex_x, tex_y, u0, v0, sheet) << 4;
    uint t01 = get_texel(tex_x, tex_y, u1, v0, sheet) << 4;
    uint t10 = get_texel(tex_x, tex_y, u0, v1, sheet) << 4;
    uint t11 = get_texel(tex_x, tex_y, u1, v1, sheet) << 4;
    if (translucent) {
        if (t00 != 0xf0u) t00 |= 0x00800000u;
        if (t01 != 0xf0u) t01 |= 0x00800000u;
        if (t10 != 0xf0u) t10 |= 0x00800000u;
        if (t11 != 0xf0u) t11 |= 0x00800000u;
        if (t00 == 0xf0u) t00 = t01 & 0xffu;
        if (t01 == 0xf0u) t01 = t00 & 0xffu;
        if (t10 == 0xf0u) t10 = t11 & 0xffu;
        if (t11 == 0xf0u) t11 = t10 & 0xffu;
    }
    uint t0x = lerp8(t00, t01, ufrac);
    uint t1x = lerp8(t10, t11, ufrac);
    if (translucent) {
        if (t0x == 0xf0u) t0x = t1x & 0xffu;
        if (t1x == 0xf0u) t1x = t0x & 0xffu;
    }
    return lerp8(t0x, t1x, vfrac);
}

StructuredBuffer<uint> rua_atlas : register(t4, space2);
float3 rua_color(uint base, int2 p, int w) {
    p = clamp(p, 0, w-1);
    uint c = rua_atlas[base + p.x + p.y * w];
    return float3(c & 255, (c >> 8) & 255, (c >> 16) & 255) / 255.0;
}
float3 rua_level(float2 uv, uint phase, uint level) {
    int w = 256 >> level;
    uint base = phase * 87381u + (65536u - uint(w*w))*4u/3u;
    float2 pos = saturate(uv)*w - 0.5;
    int2 p = int2(floor(pos));
    float2 t = frac(pos);
    return lerp(lerp(rua_color(base,p,w),rua_color(base,p+int2(1,0),w),t.x),
                lerp(rua_color(base,p+int2(0,1),w),rua_color(base,p+int2(1,1),w),t.x),t.y);
}

float3 palette_rgb(PolyOut frag, uint t) {
    uint base = frag.info.w & 65535u;
    uint luma = min(63u, ((lumaram[base+(t>>1)]&255u) * (frag.info.w>>16)) / 256u);
    uint c = frag.more.y;
    return float3(xlat[((c&31u)<<8) + luma],
                  xlat[8192u+(((c>>5)&31u)<<8) + luma],
                  xlat[16384u+(((c>>10)&31u)<<8) + luma])/255.0;
}
// Diagnostic, constructed on demand on the selected face. No change to the
// game's texture RAM. Each coarse texel covers its own aligned base texels.
StructuredBuffer<uint4> panel_mips : register(t5,space2);
float4 reduced_texel(PolyOut frag,int x,int y,int level){
    uint w=64u>>level, h=256u>>level;
    uint offset=(64u*256u-4u*w*h)/3u;
    uint2 pos=uint2(x,y)&uint2(w-1u,h-1u);
    return float4(panel_mips[uint(frag.color.a)*5456u+offset+pos.y*w+pos.x]) / (255.0*float(1u<<(2*level)));
}
float4 reduced_level(PolyOut frag, int level, int u, int v, bool translucent, float2 footprint) {
    if(level==0) {
        uint t=fetch_texel(frag.info,0,u,v,translucent,footprint);
        float cover=translucent?float((t>>16)&255u)/128.0:1.0;
        return float4(palette_rgb(frag,t&255u)*cover,cover);
    }
    uint4 info = frag.info;
    const uint flags = info.x;
    const bool swap = (flags >> 10) & 1u;
    uint tex_width, tex_height, tex_x, tex_y, sheet;
    if (level == -1) {
        tex_width = 128u;
        tex_height = 128u;
        tex_x = info.z & 0xffffu;
        tex_y = info.z >> 16;
        sheet = swap ? 0u : 1u; // texsheet[1]
        const uint sh = 1u << ((flags >> 8) & 3u);
        u <<= sh;
        v <<= sh;
        footprint *= float(1u << sh);
    } else {
        const uint texx = info.y & 0xffffu, texy = info.y >> 16;
        tex_width = (32u << ((flags >> 17) & 7u)) >> uint(level);
        tex_height = (32u << ((flags >> 20) & 7u)) >> uint(level);
        tex_x = ((texx - 2048u) >> uint(level)) & 2047u;
        tex_y = ((texy - 1024u) >> uint(level)) & 1023u;
        sheet = ((level & 1) != 0) != swap ? 1u : 0u; // texsheet[level & 1]
        u >>= level;
        v >>= level;
        footprint *= 1.0 / float(1u << level);
    }
    if (((flags >> 5) & 1u) && (u & int(tex_width << 8)) != 0) u = ~u;
    if (((flags >> 6) & 1u) && (v & int(tex_height << 8)) != 0) v = ~v;
    u -= 0x80;
    v -= 0x80;
    uint ufrac = uint(u) & 0xffu;
    uint vfrac = uint(v) & 0xffu;
    int u0 = int(uint(u >> 8) & (tex_width - 1u));
    int u1 = int(uint(u0 + 1) & (tex_width - 1u));
    int v0 = int(uint(v >> 8) & (tex_height - 1u));
    int v1 = int(uint(v0 + 1) & (tex_height - 1u));
    if (!((flags >> 3) & 1u) && u1 == 0) {
        if (ufrac >= 0x80u) { u0 = u1; u1++; ufrac = 0u; }
        else { u1 = u0; u0--; ufrac = 0x100u; }
    }
    if (!((flags >> 4) & 1u) && v1 == 0) {
        if (vfrac >= 0x80u) { v0 = 0; v1++; vfrac = 0u; }
        else { v1 = v0; v0--; vfrac = 0x100u; }
    }
    // Native mode uses screen-space derivatives to keep the blend
    // centered on the texel edge within one output pixel.
    if ((flags & (1u << 23)) != 0u) {
        const float2 blend = saturate((float2(ufrac, vfrac) - 128.0) /
                                      (256.0 * clamp(footprint, 1.0/256.0, 1.0)) + 0.5);
        ufrac = uint(blend.x * 256.0 + 0.5);
        vfrac = uint(blend.y * 256.0 + 0.5);
    }

    float4 upper=lerp(reduced_texel(frag,u0,v0,level),reduced_texel(frag,u1,v0,level),float(ufrac)/256.0);
    float4 lower=lerp(reduced_texel(frag,u0,v1,level),reduced_texel(frag,u1,v1,level),float(ufrac)/256.0);
    return lerp(upper,lower,float(vfrac)/256.0);
}

// The Expert branch atlas and the Beginner wall cache use this slot on different courses.
float4 blossom_texel(uint idx){
    uint packed=panel_mips[idx/4][idx%4];
    return float4(packed&255u,(packed>>8)&255u,(packed>>16)&255u,packed>>24)/255.;
}
float4 blossom_mip(float2 uv,uint tile,uint level){
    uint dimension=tile<5u?256u:128u;
    uint side=dimension>>level;
    uint base=(tile<5u?tile*87381u:5u*87381u+(tile-5u)*21845u)+(dimension*dimension-side*side)*4u/3u;
    float2 xy=saturate(uv)*side-.5;
    int2 a=clamp(int2(floor(xy)),0,int(side)-1),b=clamp(int2(floor(xy))+1,0,int(side)-1);
    float2 f=frac(xy);
    return lerp(lerp(blossom_texel(base+a.y*side+a.x),blossom_texel(base+a.y*side+b.x),f.x),
                lerp(blossom_texel(base+b.y*side+a.x),blossom_texel(base+b.y*side+b.x),f.x),f.y);
}
float4 road_base(PolyOut i) {
    const uint flags = i.info.x;
    const float z = 1.0 / i.oz.x;
    float2 uv = i.oz.yz * z;
    // The 2x render has two raster pixels per output pixel per axis.
    const float2 footprint = 2.0 * (abs(ddx(uv)) + abs(ddy(uv)));
    if (flags & (1u << 27)) {
        // Integrate the periodic stripes over the pixel footprint to avoid shimmering at distance.
        float v = saturate(uv.y);
        float halfWidth = clamp(0.335 - 0.25*v + 0.18*exp(-max(v-0.105,0.0)/0.042),0.07,0.5);
        float phase = 12.0*uv.x + halfWidth;
        float span = max(0.0001, 12.0*fwidth(uv.x));
        float2 bounds = phase + float2(-0.5,0.5)*span;
        float2 areas = floor(bounds)*(2.0*halfWidth) + min(frac(bounds),2.0*halfWidth);
        float stripe = saturate((areas.y-areas.x)/span);
        float edge = max(0.0001,0.5*fwidth(v));
        float red = lerp(1.0,stripe,smoothstep(0.105-edge,0.105+edge,v));
        float3 paint = lerp(float3(245,242,233),float3(185,31,49),red)/255.0;
        return float4(paint * clamp(i.color.a,0.55,1.0),1.0);
    }
    if ((flags & (1u << 30)) != 0u) {
        float2 pos = (uv.yx * 8.0 - float2(1021,1022))/1029.0;
        float level = clamp(log2(max(1.0,256.0 * max(length(ddx(pos)),length(ddy(pos))))),0.0,8.0);
        uint lo = uint(floor(level));
        return float4(lerp(rua_level(pos,i.info.y,lo),rua_level(pos,i.info.y,min(lo+1,8u)),frac(level)),1);
    }
    if((flags & (1u<<24)) && i.info.y>=240u){
        bool far_tree=i.info.y>=245u;
        uint fade=i.info.z>>8;
        if(fade>0u && fade<16u){
            uint2 p=uint2(i.pos.xy/2.);
            uint2 b=(p^(p.yx>>1))&3u;
            uint pattern=((b.x&1u)<<3u)|((b.y&1u)<<2u)|(b.x&2u)|(b.y>>1u);
            if(far_tree ? pattern>=fade : pattern<fade)discard;
        }
        uint max_level=far_tree?7u:8u;
        float level=clamp(log2(max(1.,(far_tree?128.:256.)*max(footprint.x,footprint.y))),0.,float(max_level));
        uint lo=(uint)level;
        if(i.info.y==244u)uv=frac(uv);
        float4 color=lerp(blossom_mip(uv,i.info.y-240u,lo),blossom_mip(uv,i.info.y-240u,min(max_level,lo+1)),frac(level));
        if(color.a<.41)discard;
        return float4(saturate(color.rgb/max(.001,color.a)*(i.info.z&255u)/127.),1.);
    }
    if ((flags & (1u << 24)) && i.info.w == 0x4d414743u) return magicPaint(uv, ddx(uv), ddy(uv),i.info.y,i.info.z);
    if ((flags & (1u << 24)) != 0u) return opponent_paint(uv, footprint, i.info.y, i.info.z);
    if ((flags >> 2) & 1u) { // checker: the rasterizer draws pixels with (x ^ y) odd
        const uint2 p = uint2(i.pos.xy);
        if (((p.x ^ p.y) & 1u) == 0u) discard;
    }
    const uint renderer = flags & 3u;
    if (renderer < 2u) return i.color; // solid: its palette colour, from the CPU

    // raster.cpp draw_tex_span, one pixel
    const bool translucent = renderer == 3u;
    const int max_level = int((flags >> 12) & 31u);
    int mml = -int(i.more.x) + fast_log2(z);
    float2 sample_uv = uv;
    // Native 2x supersampling resolves four raster fragments per output pixel.
    // For an opaque textured surface, stagger the two rows of samples along
    // the longer UV derivative to avoid repeatedly hitting the same texels.
    const bool native_microtexture = (flags & (1u << 7)) != 0u && mml < 0;
    if ((flags & ((1u << 23) | 7u)) == ((1u << 23) | 2u) && !native_microtexture) {
        const float2 dx = ddx(uv), dy = ddy(uv);
        const bool along_x = dot(dx, dx) >= dot(dy, dy);
        const float2 along = along_x ? dx : dy;
        const float extent = length(along);
        if (extent > 1.0) {
            const uint row = along_x ? uint(i.pos.y) : uint(i.pos.x);
            const float stagger = (float(row & 1u) - 0.5) * 0.5;

            const float area = abs(dx.x * dy.y - dx.y * dy.x);
            const float width = max(area / extent, extent * 0.25);
            // A mip level occupies 128 steps in the Model 2 lerp below.
            const int chosen = max(mml, int(round(128.0 * log2(max(width, 1.0)))));
            const float extra_level = float(clamp(chosen, 0, 128 * max_level) - clamp(mml, 0, 128 * max_level)) / 128.0;
            sample_uv += along * (stagger * smoothstep(1.0, 2.0, extent) * smoothstep(0.0, 0.5, extra_level));
            mml = chosen;
        }
    }
    const int level = clamp(mml >> 7, 0, max_level);
    const int u = to_s32(sample_uv.x * 256.0);
    const int v = to_s32(sample_uv.y * 256.0);

    if((flags & (1u<<29)) && mml>0){
        float4 cell=reduced_level(i,level,u,v,translucent,footprint);
        float blend=float(mml&127)/128.0;
        if(level<max_level && blend>0.0)
            cell=lerp(cell,reduced_level(i,level+1,u,v,translucent,footprint),blend);
        if(translucent) {
            uint2 at=uint2(i.pos.xy)&1u;
            uint order=((at.x^at.y)<<1u)|at.y;
            float threshold=lerp(.5,(float(order)+.5)*.25,saturate(float(mml)/128.0));
            if(cell.a < threshold)discard;
            return float4(cell.rgb/max(cell.a,1.e-5),1.0);
        }
        return float4(cell.rgb,1.0);
    }
    uint t = fetch_texel(i.info, level, u, v, translucent, footprint);
    if (mml > 0 && level < max_level) {
        const uint t2 = fetch_texel(i.info, level + 1, u, v, translucent, footprint);
        t = lerp8(t, t2, uint((mml & 127) << 1));
    } else if (((flags >> 7) & 1u) && mml < 0) {
        const uint t2 = fetch_texel(i.info, -1, u, v, translucent, footprint);
        t = lerp8(t, t2, uint(min(-mml >> ((flags >> 8) & 3u), 127)));
    }
    if (translucent) {
        if (t < 0x00400000u) discard;
        t &= 0xffu;
    }
    const uint lumabase = i.info.w & 0xffffu, pluma = i.info.w >> 16;
    uint luma = ((lumaram[lumabase + (t >> 1)] & 0xffu) * pluma / 256u) & 0xffu;
    luma = min(luma, 0x3fu);
    const uint c = i.more.y;
    const uint cr = ((c >> 0) & 0x1fu) << 8, cg = 0x2000u + (((c >> 5) & 0x1fu) << 8), cb = 0x4000u + (((c >> 10) & 0x1fu) << 8);
    return float4(float(xlat[cr + luma]) / 255.0, float(xlat[cg + luma]) / 255.0, float(xlat[cb + luma]) / 255.0, 1.0);
}

// A CPU-made layer (tilemaps) as a textured quad; pixels that are 0 are holes.

// Evaluate paint in road space. Fade frequencies that do not fit a pixel.
float grid_band(float at, float radius, float pixel) {
    float w = max(pixel,.001);
    return saturate((min(at+w*.5,radius)-max(at-w*.5,-radius))/w);
}
float4 ps_poly(PolyOut i) : SV_Target {
    float4 base = road_base(i);
    if (i.color.b >= -2.5) return base;
    float2 road = i.road / i.oz.x;
    float2 width = max(fwidth(road),.001);
    float s=road.x, u=road.y;
    float halfSpan=i.color.a;
    float onRoad=grid_band(u,halfSpan,width.y);
    float stripe=grid_band(s-.41,.41,width.x)+grid_band(s-1.92,.41,width.x);
    float3 paint=float3(1.,.786,.028);
    float cover=saturate(stripe);
    if(i.color.b == -4.0) {
        // The ochre section in National Park spans seven metres, across two road halves.
        float2 tile=float2((s+4.52)/1.13,(u+halfSpan)*8./halfSpan);
        float checker=fmod(floor(tile.x)+floor(tile.y)+32.,2.);
        float visibility=1.-smoothstep(.35,1.3,max(width.x,width.y)/1.38);
        float white=lerp(.5,checker,visibility);
        float squares=grid_band(s+2.31,2.26,width.x);
        paint=lerp(paint,lerp(float3(.265,.25,.246),float3(.99,.98,.925),white),saturate(squares));
        cover=saturate(cover+squares);
    }
    // Road grain and scuffing follow the ground, never the camera.
    float2 p=floor(road*float2(13.,21.));
    float3 q=frac(p.xyx*float3(.1031,.103,.0973));
    q+=dot(q,q.yzx+33.33);
    float grain=frac((q.x+q.y)*q.z);
    float wear=(1.-smoothstep(.04,.20,max(width.x,width.y)))*smoothstep(.93,.995,grain);
    float tyre=1.-smoothstep(.07,.19,abs(frac(u/4.0+.24)-.5));
    float strength=onRoad*cover*(.92-.06*tyre-.28*wear);
    return float4(lerp(base.rgb,paint,strength),base.a);
}


struct QuadIn {
    float2 pos : TEXCOORD0;
    float2 uv : TEXCOORD1;
};
struct QuadOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
};

// SDL_GPU's Vulkan backend takes a combined image sampler in set 2.
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]] Texture2D<float4> layer_tex : register(t0, space2);
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]] SamplerState layer_smp : register(s0, space2);

QuadOut vs_quad(QuadIn i) {
    QuadOut o;
    o.pos = float4(i.pos.x / screen.size.x * 2.0 - 1.0, 1.0 - i.pos.y / screen.size.y * 2.0, 0.0, 1.0);
    o.uv = i.uv;
    return o;
}

float4 ps_quad(QuadOut i) : SV_Target {
    const float4 c = layer_tex.Sample(layer_smp, i.uv);
    if (all(c == 0.0)) discard;
    return float4(c.rgb, 1.0);
}

// The System 24 tilemap layers (runtime/video.cpp), composed per pixel:
// segaic24 draw_common for one layer at one screen pixel, the window masks,
// per-line scroll and the split modes included, then screen_update's order.
// Two read-only storage buffers (space2):
//   tilepix: the four layers' decoded 512x512 pixmaps, a u16 per pixel
//            (pen = colour * 16 + pixel, pixel 0 transparent; category bit 15),
//            two per word
//   tilepix after the four layers (at u16 0x100000): the matched sky
//            panorama, 4096x512 pens, 0xffff unknown (Video::sky_panorama)
//   tiledata: [0] widescreen margin, [1] its fill (0 each row's edge colours,
//            1 the sky's plain colour, 2 the backdrop stretched, 3 the sky
//            panorama, its column at x 0 in [5]), [2] the
//            integer scale; [3..4] raster viewport width and height; [16..]
//            the pens (0xAARRGGBB, 4096); [16 + 4096..] tile RAM words 0x4000 to
//            0x6fff (line scroll tables, scroll registers, window masks), two
//            per word
[[vk::binding(0, 2)]] StructuredBuffer<uint> tilepix : register(t0, space2);
[[vk::binding(1, 2)]] StructuredBuffer<uint> tiledata : register(t1, space2);

static const uint kTilePens = 16u, kTileWords = 16u + 4096u;
static const int kTileW = 496, kTileH = 384;

uint tile_word(uint i) {
    const uint j = i - 0x4000u;
    const uint d = tiledata[kTileWords + (j >> 1)];
    return (j & 1u) != 0u ? d >> 16 : d & 0xffffu;
}

uint tile_pixel(uint l, int x, int y) {
    const uint i = l * 0x40000u + uint(y & 511) * 512u + uint(x & 511);
    const uint d = tilepix[i >> 1];
    return (i & 1u) != 0u ? d >> 16 : d & 0xffffu;
}

// draw(bitmap, layer, opaque ? DRAW_OPAQUE : 0) at (x, y): true if it writes
// the pixel, with the pen it writes.
bool tile_layer(uint layer, bool opaque, int x, int y, out uint pen) {
    pen = 0u;
    const uint l = layer >> 1, tpri = layer & 1u;
    const uint hscr = tile_word(0x5000u + l);
    const uint vscr = tile_word(0x5004u + l);
    const uint ctrl = tile_word(0x5004u + (l & 2u));
    if ((vscr & 0x8000u) != 0u) return false; // layer disable

    if ((ctrl & 0x6000u) != 0u) { // special window/scroll modes: layers l and l ^ 1 split
        if ((l & 1u) != 0u) return false;
        const uint mode = (ctrl & 0x6000u) >> 13;
        const int sy = int(vscr & 0x1ffu);
        const int v = int((0u - vscr) & 0x1ffu);
        const uint lv = ((0u - vscr) & 0x200u) != 0u ? l : l ^ 1u; // mode 1: the layer above v
        uint src;
        int sx;
        if ((hscr & 0x8000u) != 0u) {
            const uint hl = tile_word(0x4000u + 0x200u * l + uint(y));
            const int h = int(hl & 0x1ffu);
            sx = -h;
            if (mode == 1u) src = y >= v ? lv ^ 1u : lv;
            else {
                const uint l1 = (hl & 0x200u) != 0u ? l : l ^ 1u;
                src = x <= h - 1 ? l1 : l1 ^ 1u;
            }
        } else {
            const int h = int(hscr & 0x1ffu);
            sx = -h;
            if (mode == 1u) src = y < v ? lv : lv ^ 1u;
            else {
                const uint lh = (hscr & 0x200u) != 0u ? l : l ^ 1u;
                src = x < h ? lh : lh ^ 1u;
            }
        }
        // tilemap_draw: the category must match, and the pixel be opaque unless drawing opaque
        const uint p = tile_pixel(src, x + sx, y + sy);
        if ((p >> 15) != tpri || (!opaque && (p & 15u) == 0u)) return false;
        pen = p & 0xfffu;
        return true;
    }

    // draw_rect: the 8-pixel window mask (inverted for odd layers), then the pixmap
    uint m = tile_word(((layer & 4u) != 0u ? 0x6800u : 0x6000u) + uint(y) * 4u + uint(x >> 7));
    if ((l & 1u) != 0u) m = ~m;
    if ((m & (0x8000u >> uint((x >> 3) & 15))) != 0u) return false;
    const int hs = (hscr & 0x8000u) != 0u ? int((0u - tile_word(0x4000u + 0x200u * l + uint(y))) & 0x1ffu)
                                          : int((0u - hscr) & 0x1ffu);
    const uint p = tile_pixel(l, x + hs, int(vscr & 0x1ffu) + y);
    if (!opaque && ((p >> 15) != tpri || (p & 15u) == 0u)) return false;
    pen = p & 0xfffu;
    return true;
}

// screen_update's back layers: 3 and 2 opaque, then 1 and 0, the last drawn
// winning; pen 0 where none draws.
uint tile_back(int x, int y) {
    uint pen;
    if (tile_layer(0u, false, x, y, pen)) return pen;
    if (tile_layer(2u, false, x, y, pen)) return pen;
    if (tile_layer(4u, true, x, y, pen)) return pen;
    if (tile_layer(6u, true, x, y, pen)) return pen;
    return 0u;
}

float4 pen_color(uint argb) {
    return float4(float((argb >> 16) & 0xffu), float((argb >> 8) & 0xffu), float(argb & 0xffu), 255.0) / 255.0;
}

int2 tile_position(float2 pixel, int margin) {
    const int2 viewport = int2(tiledata[3], tiledata[4]);
    const int2 logical = int2(kTileW + 2 * margin, kTileH);
    const int2 xy = int2(pixel) * logical / viewport;
    return xy - int2(margin, 0);
}

// The back layers, behind the 3D layer, filling the target: 496 wide in the
// centre, the widescreen margins as Video::fill_margins fills them.
float4 ps_tiles_back(QuadOut i) : SV_Target {
    const int margin = int(tiledata[0]);
    const uint fill = tiledata[1];
    const int out_w = kTileW + 2 * margin;
    const int2 xy = tile_position(i.pos.xy, margin);
    const int x = xy.x, y = xy.y;
    if (margin > 0 && fill == 2u) { // stretched: column (x + 0.5) * W / out - 0.5, blended
        const float u = clamp((float(x + margin) + 0.5) * float(kTileW) / float(out_w) - 0.5, 0.0, float(kTileW - 1));
        const int a = int(u), b = min(a + 1, kTileW - 1);
        const float f = u - float(a);
        const uint ca = tiledata[kTilePens + tile_back(a, y)], cb = tiledata[kTilePens + tile_back(b, y)];
        uint p = 0u;
        for (uint k = 0u; k < 24u; k += 8u) {
            const float c = float((ca >> k) & 0xffu) * (1.0 - f) + float((cb >> k) & 0xffu) * f;
            p |= uint(c + 0.5) << k;
        }
        return pen_color(p);
    }
    if (margin > 0 && fill == 3u && (x < 0 || x >= kTileW)) {
        // the sky panorama (Video::fill_margins): layer 2's rows above the
        // split continue it at tiledata[5]; other rows and unknown pixels
        // are the plain sky.
        const uint mode = tile_word(0x5006u);
        const int psy = int(mode & 0x1ffu), v = int((0u - mode) & 0x1ffu);
        const bool top_is_2 = ((0u - mode) & 0x200u) != 0u;
        if ((y < v) == top_is_2) {
            const uint i = 0x100000u + uint((y + psy) & 511) * 4096u + uint((x + int(tiledata[5])) & 4095);
            const uint d = tilepix[i >> 1];
            const uint pen = (i & 1u) != 0u ? d >> 16 : d & 0xffffu;
            if (pen != 0xffffu) return pen_color(tiledata[kTilePens + (pen & 0xfffu)]);
        }
        return pen_color(tiledata[kTilePens + tile_back(0, 0)]);
    }
    int sx = x, sy = y;
    if (x < 0 || x >= kTileW) {
        if (fill == 1u) sx = 0, sy = 0; // the sky: the top-left pixel
        else sx = x < 0 ? 0 : kTileW - 1;
    }
    return pen_color(tiledata[kTilePens + tile_back(sx, sy)]);
}

// The front layers, over the 3D layer: 3 to 0, the last drawn winning; holes
// where none draws.
float4 ps_tiles_front(QuadOut i) : SV_Target {
    const int2 xy = tile_position(i.pos.xy, int(tiledata[0]));
    const int x = xy.x, y = xy.y;
    if (x < 0 || x >= kTileW) discard;
    uint pen;
    for (uint l = 1u; l < 8u; l += 2u)
        if (tile_layer(l, false, x, y, pen)) return pen_color(tiledata[kTilePens + pen]);
    discard;
    return float4(0.0, 0.0, 0.0, 0.0);
}
