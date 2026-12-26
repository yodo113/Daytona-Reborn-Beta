// Ray-traced sun shadows, step 2 of dxr.hlsl: one ray per pixel towards the
// sun with an inline ray query (DXR 1.1, shader model 6.5). Own root
// signature: the D3D12 pipeline is made by app/gpu/dxr_scene.cpp, not SDL_GPU.
//
// Space: the rasterizer's camera space (x and y times the focal length, so
// screen = origin + x / z). A pixel's point is rebuilt from its view z and
// its screen position; `sun` is the light vector already scaled the same way.

#define ROOT "RootConstants(num32BitConstants=31, b0), SRV(t0), DescriptorTable(SRV(t1), UAV(u0)), SRV(t2), SRV(t3), UAV(u1)"

// Cut-out triangles (renderer 3: fir trees, fences) are the structure's
// second, non-opaque geometry: a ray passes where their texel is the
// transparent one (15), as m2.hlsl ps_poly discards it. Level 0, nearest.
StructuredBuffer<uint> texram : register(t2); // both sheets, as m2.hlsl
struct Cutout {
    uint info_x, info_y; // m2.hlsl PolyIn info.x, info.y
    float2 uv[3];        // u, v at each corner (ps_poly's u, v: 256 per texel)
};
StructuredBuffer<Cutout> cutouts : register(t3);

// m2.hlsl get_texel
uint get_texel(uint base_x, uint base_y, int x, int y, uint sheet) {
    int x2 = int(base_x) + x;
    int y2 = int(base_y) + y;
    if (x2 >= 1024) {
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


bool cutout_solid(Cutout c, float2 bary) {
    const float2 uv = c.uv[0] * (1.0 - bary.x - bary.y) + c.uv[1] * bary.x + c.uv[2] * bary.y;
    if(c.info_x==0x75a800u){
        uint2 pixel=min(63u,(uint2)(saturate(uv)*64.0));
        return (texram[0x100000u+c.info_y*128u+2u*pixel.y+pixel.x/32u] & (1u<<(pixel.x%32u)))!=0u;
    }
    int u = int(uv.x), v = int(uv.y);
    const uint flags = c.info_x;
    const uint w = 32u << ((flags >> 17) & 7u), h = 32u << ((flags >> 20) & 7u);
    if (((flags >> 5) & 1u) && (u & int(w << 8)) != 0) u = ~u;
    if (((flags >> 6) & 1u) && (v & int(h << 8)) != 0) v = ~v;
    const int x = int(uint(u >> 8) & (w - 1u)), y = int(uint(v >> 8) & (h - 1u));
    const uint tex_x = ((c.info_y & 0xffffu) - 2048u) & 2047u, tex_y = ((c.info_y >> 16) - 1024u) & 1023u;
    return get_texel(tex_x, tex_y, x, y, ((flags >> 10) & 1u) ? 1u : 0u) != 0x0fu;
}

struct Params {
    uint2 size;        // the target, in pixels
    float2 to_screen;  // screen units per pixel (x, y)
    float2 origin;     // screen position of the camera axis
    float strength;    // light left in shadow (0 black .. 1 none)
    float bias;        // ray start offset, a fraction of the view z
    float3 sun;        // towards the sun, in the scaled camera space
    float sky;         // sky light: the share of the light it gives (0 = off)
    float2 focus;      // the focal lengths: scaled space = (x * focus.x, y * focus.y, z)
    float sky_radius;  // how far a sky ray looks for an occluder, camera units
    float sun_radius;  // the sun's disc, angular radius in radians (soft edges; 0 = a point)
    float shaft;       // light shafts: their strength (0 = off)
    float shaft_dist;  // how far an eye ray is marched for them, camera units (z)
    // The player's car's own camera (the game draws it with another centre
    // and focal length): its pixels carry a negative view z (ps_view_z2).
    float2 origin2;
    float2 focus2;
    float shaft_phase; // fraction of a sample step travelled by the camera
    float sky_walls;
    uint physical_air;
    float3 up;
    uint fixed_opaque_begin;
    uint stable;
    float min_start;
};
ConstantBuffer<Params> p : register(b0);
RaytracingAccelerationStructure scene : register(t0);
Texture2D<float2> view_z : register(t1);
RWTexture2D<unorm float2> light : register(u0); // light, light shafts

// True when the segment from `from` along `along` (t in 0..1) meets a solid
// surface (scaled camera space, cut-out holes let it through).
bool blocked(float3 from, float3 along, float tmin, float tmax) {
    RayDesc ray;
    ray.Origin = from;
    ray.Direction = along;
    ray.TMin = tmin;
    ray.TMax = tmax;
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
    q.TraceRayInline(scene, RAY_FLAG_NONE, 0xff, ray);
    while (q.Proceed()) // only cut-out triangles come back as candidates
        if (cutout_solid(cutouts[1024u+q.CandidatePrimitiveIndex()], q.CandidateTriangleBarycentrics()))
            q.CommitNonOpaqueTriangleHit();
    return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}

// The pixel's point in the true camera space (focal length divided out).
// A negative z is the player's car, seen through its own camera.
float3 true_point(int2 xy, float z) {
    const float2 screen = (float2(xy) + 0.5) * p.to_screen;
    const bool car = z < 0.0;
    const float2 o = car ? p.origin2 : p.origin, f = car ? p.focus2 : p.focus;
    z = abs(z);
    return float3((screen.x - o.x) * z / f.x, (o.y - screen.y) * z / f.y, z);
}

static const uint kSkyRays = 6;
groupshared float sky_block[8][8]; // one sky value per 2x2 block of the 16x16 group
groupshared float z_block[8][8];   // its view z

// Sky light (ambient occlusion) at a point: the surface's normal from the
// neighbours' points (the nearer one on each axis, so an edge does not bend
// it), then rays over the hemisphere, cosine-weighted and rotated per block,
// leaving from just above the surface; a ray blocked within sky_radius sees
// no sky. 1 = all the sky.
// The surface's normal at a pixel, from its neighbours' points (the nearer
// one on each axis, so an edge does not bend it), towards the eye; 0 if none.
float3 surface_normal(int2 c, float z, float3 at_true) {
    // signed: a neighbour on the player's car is rebuilt with its camera
    const float zl = view_z[c - int2(1, 0)], zr = view_z[c + int2(1, 0)];
    const float zu = view_z[c - int2(0, 1)], zd = view_z[c + int2(0, 1)];
    const float3 dx = abs(abs(zr) - z) < abs(abs(zl) - z) && zr != 0.0
        ? true_point(c + int2(1, 0), zr) - at_true
        : at_true - true_point(c - int2(1, 0), abs(zl) > 1e-6 ? zl : 1e-6);
    const float3 dy = abs(abs(zd) - z) < abs(abs(zu) - z) && zd != 0.0
        ? true_point(c + int2(0, 1), zd) - at_true
        : at_true - true_point(c - int2(0, 1), abs(zu) > 1e-6 ? zu : 1e-6);
    float3 n = normalize(cross(dx, dy));
    if (!all(isfinite(n))) return 0.0;
    return dot(n, at_true) > 0.0 ? -n : n; // towards the eye
}

float3 visible_normal(int2 c, float z, float3 at_true){
    float3 n;
    uint encoded=(uint)view_z[c].y&65535u;
    if(encoded!=0u){
        uint bits=encoded-1u;
        float2 xy=(float2(bits&255u,bits>>8)-127.0)/127.0;
        n=float3(xy,1.0-abs(xy.x)-abs(xy.y));
        if(n.z<0)n.xy=(1.0-abs(n.yx))*float2(n.x<0?-1:1,n.y<0?-1:1);
        return normalize(n);
    }
    return surface_normal(c,z,at_true);
}
bool surface_blocked(int2 c,float3 receiver,float3 normal,float3 from,float3 along,float tmin,float tmax){
    if(((uint)view_z[c].y & 65536u)==0u || dot(normal,normal)<0.5)
        return blocked(from,along,tmin,tmax);
    RayDesc ray;ray.Origin=from;ray.Direction=along;ray.TMin=tmin;ray.TMax=tmax;
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH|RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
    q.TraceRayInline(scene,RAY_FLAG_NONE,0xff,ray);
    while(q.Proceed()){
        Cutout face=cutouts[1024u+q.CandidatePrimitiveIndex()];
        if(!cutout_solid(face,q.CandidateTriangleBarycentrics()))continue;
        if(face.info_x&0x80000000u){
            const uint xx=(face.info_x>>23)&255u, yy=((face.info_y>>11)&31u)|((face.info_y>>27)&7u)<<5;
            float2 xy=(float2(xx,yy)-127.0)/127.0;
            float3 plane=float3(xy,1.0-abs(xy.x)-abs(xy.y));
            if(plane.z<0)plane.xy=(1.0-abs(plane.yx))*float2(plane.x<0?-1:1,plane.y<0?-1:1);
            const float3 delta=(from+along*q.CandidateTriangleRayT())/float3(p.focus,1)-receiver;
            const float gap=abs(dot(delta,normal));
            if(abs(dot(normal,normalize(plane)))>=0.99756 && gap<=0.16 && dot(delta,delta)<=1.0)continue;
        }
        q.CommitNonOpaqueTriangleHit();
    }
    return q.CommittedStatus()==COMMITTED_TRIANGLE_HIT;
}
float sky_blockage(int2 c,float3 receiver,float3 normal,float3 from,float3 along,float tmin,float tmax){
    bool reject_contact=((uint)view_z[c].y & 65536u)!=0u && dot(normal,normal)>=0.5;
    uint first=(p.stable>>12); if(first==0) return surface_blocked(c,receiver,normal,from,along,tmin,tmax)?1:0;
    RayDesc ray; ray.Origin=from; ray.Direction=along; ray.TMin=tmin; ray.TMax=tmax;
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH|RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> fast;
    fast.TraceRayInline(scene,RAY_FLAG_NONE,0xff,ray);
    while(fast.Proceed()){
        Cutout face=cutouts[1024u+fast.CandidatePrimitiveIndex()];
        if(!cutout_solid(face,fast.CandidateTriangleBarycentrics()))continue;
        if(reject_contact && (face.info_x&0x80000000u)){
            const uint xx=(face.info_x>>23)&255u, yy=((face.info_y>>11)&31u)|((face.info_y>>27)&7u)<<5;
            float2 xy=(float2(xx,yy)-127.0)/127.0;
            float3 plane=float3(xy,1.0-abs(xy.x)-abs(xy.y));
            if(plane.z<0)plane.xy=(1.0-abs(plane.yx))*float2(plane.x<0?-1:1,plane.y<0?-1:1);
            const float3 delta=(from+along*fast.CandidateTriangleRayT())/float3(p.focus,1)-receiver;
            const float gap=abs(dot(delta,normal));
            if(abs(dot(normal,normalize(plane)))>=0.99756 && gap<=0.16 && dot(delta,delta)<=1.0)continue;
        }
        fast.CommitNonOpaqueTriangleHit();
    }
    if(fast.CommittedStatus()!=COMMITTED_TRIANGLE_HIT) return 0;
    // The separate cherry BLAS is opaque scenery, with no dynamic material index.
    if(fast.CommittedInstanceID()==1u) return 1;
    uint index=fast.CommittedPrimitiveIndex();
    if(fast.CommittedGeometryIndex()==0){
        Cutout bits=cutouts[1024u+first-1+index/64];
        if(( (index%64<32?bits.info_x:bits.info_y) & (1u<<(index%32)) )==0)return 1;
    }else if((cutouts[1024u+index].info_y&0x80000000u)==0)return 1;
    const float ray_length=length(along/float3(p.focus,1));
    float amount=0;

    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH|RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
    q.TraceRayInline(scene,RAY_FLAG_FORCE_NON_OPAQUE,0xff,ray);
    while(q.Proceed()){
        if(q.CandidateInstanceID()==1u){
            q.CommitNonOpaqueTriangleHit();
            continue;
        }
        uint i=q.CandidatePrimitiveIndex();
        bool vehicle=false;
        if(q.CandidateGeometryIndex()==0){
            Cutout words=cutouts[1024u+first-1+i/64];
            vehicle=(((i%64<32?words.info_x:words.info_y)>>(i%32))&1)!=0;
        }else{
        Cutout face=cutouts[1024u+i];
        if(!cutout_solid(face,q.CandidateTriangleBarycentrics()))continue;
        vehicle=(face.info_y&0x80000000u)!=0;
        if(reject_contact && (face.info_x&0x80000000u)){
            const uint xx=(face.info_x>>23)&255u, yy=((face.info_y>>11)&31u)|((face.info_y>>27)&7u)<<5;
            float2 xy=(float2(xx,yy)-127.0)/127.0;
            float3 plane=float3(xy,1.0-abs(xy.x)-abs(xy.y));
            if(plane.z<0)plane.xy=(1.0-abs(plane.yx))*float2(plane.x<0?-1:1,plane.y<0?-1:1);
            const float3 delta=(from+along*q.CandidateTriangleRayT())/float3(p.focus,1)-receiver;
            const float gap=abs(dot(delta,normal));
            if(abs(dot(normal,normalize(plane)))>=0.99756 && gap<=0.16 && dot(delta,delta)<=1.0)continue;
        }
        }
        if(vehicle){
            float distance_to_vehicle=q.CandidateTriangleRayT()*ray_length;
            amount=max(amount,1-smoothstep(0.08,0.58,distance_to_vehicle));
        }else q.CommitNonOpaqueTriangleHit();
    }
    return q.CommittedStatus()==COMMITTED_TRIANGLE_HIT ? 1.0 : amount;
}
float sky_at(int2 c, float z, float3 at_true, uint grid_shift, uint rays) {
    const float3 n = visible_normal(c, z, at_true);
    if (all(n == 0.0)) return 1.0;
    const float3 scale = float3(p.focus, 1.0);
    // the rebuilt point can sit just under its surface: leave from above it
    const float3 from = (at_true + n * max(0.004 * z, 0.02)) * scale;
    const float3 t = normalize(abs(n.y) < 0.9 ? cross(n, float3(0, 1, 0)) : cross(n, float3(1, 0, 0)));
    const float3 sun = normalize(p.sun/scale);
    const float3 projected = sun - n*dot(sun,n);
    const float3 tangent = dot(projected,projected)>1e-6 ? normalize(projected) : t;
    const float3 b = cross(n, tangent);
    const uint hash = (uint(c.x >> grid_shift) * 73856093u) ^ (uint(c.y >> grid_shift) * 19349663u);
    const float spin = (p.stable & 1u) ? 0.0 : float(hash & 1023u) / 1024.0 * 6.2831853;
    float open = 0;
    [unroll] for (uint k = 0; k < rays; ++k) {
        const uint ring=k/2;
        const float r = rays==6 ? sqrt((float(ring)+0.5)/3.0) : sqrt((float(k)+0.5)/float(rays));
        const float a = rays==6 ? spin+float(k%2)*3.14159265+float(ring)*1.04719755 : spin+float(k)*2.3999632;
        const float3 d = tangent * (r * cos(a)) + b * (r * sin(a)) + n * sqrt(1.0 - r * r);
        open += 1.0 - sky_blockage(c,at_true,n,from,d*p.sky_radius*scale,0.0,1.0);
    }
    const float seen = float(open) / float(rays);
    const float flat = max(smoothstep(0.3, 0.9, n.y), smoothstep(0.0, 0.5, -n.y));
    const float upright = lerp(p.sky_walls, 1.0, flat);
    return 1.0 - (1.0 - seen) * upright;
}

// The sun at a point: 1 lit, p.strength in shadow. The sun is a disc, not a
// point: two rays towards points of it (rotated with `noise`) give the soft
// edge an occluder's shadow has, wider the farther the occluder.
float sun_at(int2 c, float3 at_true, float z, float noise) {
    const float3 scale = float3(p.focus, 1.0);
    // The ray leaves from just above the surface along its normal (bit 2 of
    // `stable`, M2_DXR_NORMAL_OFFSET=0 turns it off): along the sun alone, a
    // start rebuilt from the depth could stay under a road face where the
    // road meets the sun at a slant, and shade itself in ripples behind the
    // car (29/11, all three courses).
    uint coverage=uint(view_z[c].y)>>18u;
    // Thin fences have no body thickness that scales with viewing distance.
    // Retain the fixed minimum normal offset and the minimum ray interval.
    float bias_at_surface=p.bias*z;
    if ((coverage&15u)==4u) bias_at_surface=0.10;
    else if ((coverage&16u)!=0u) bias_at_surface=0.0;
    float3 start=at_true;
    const float3 receiver_normal=visible_normal(c,z,at_true);
    if (p.stable & 4u) {
        const float3 n = visible_normal(c, z, at_true);
        if (any(n != 0.0)) start += n * max(bias_at_surface, p.min_start);
    }
    const float3 at = start * scale;
    if (p.sun_radius <= 0.0)
        return surface_blocked(c,at_true,receiver_normal,at, p.sun, max(bias_at_surface, p.min_start / max(length(p.sun / scale), 1e-6)), 1e7) ? p.strength : 1.0;
    const float3 s0 = normalize(p.sun / scale); // the true direction
    const float3 u = normalize(abs(s0.y) < 0.9 ? cross(s0, float3(0, 1, 0)) : cross(s0, float3(1, 0, 0)));
    const float3 v = cross(s0, u);
    const float tan_r = tan(p.sun_radius);
    float lit = 0.0;
    if (p.stable & 2u) {
        // two fixed points of the disc, opposite at half its radius: a stable
        // penumbra in three steps, at the cost of the two noisy rays (four
        // cost 6.3 -> 8.0 ms p99 on Beginner, 28/11: too near 8.3 ms a frame)
        [unroll] for (uint k = 0; k < 2; ++k) {
            const float a = float(k) * 3.14159265;
            const float3 d = normalize(s0 + (u * cos(a) + v * sin(a)) * (0.5 * tan_r)) * scale;
            lit += surface_blocked(c,at_true,receiver_normal,at, d, max(bias_at_surface / max(length(d), 1e-6) * length(p.sun), p.min_start), 1e7) ? p.strength : 1.0;
        }
        return lit * 0.5;
    }
    [unroll] for (uint k = 0; k < 2; ++k) {
        const float a = (noise + 0.5 * float(k)) * 6.2831853;
        const float r = tan_r * sqrt(frac(noise * 1.618034 + 0.5 * float(k)));
        const float3 d = normalize(s0 + (u * cos(a) + v * sin(a)) * r) * scale;
        lit += surface_blocked(c,at_true,receiver_normal,at, d, max(bias_at_surface / max(length(d), 1e-6) * length(p.sun), p.min_start), 1e7) ? p.strength : 1.0;
    }
    return lit * 0.5;
}

// interleaved gradient noise: an even spread over neighbouring cells
float ign(int2 c) { return frac(52.9829189 * frac(0.06711056 * float(c.x) + 0.00583715 * float(c.y))); }

groupshared float sun_block[8][8]; // the sun once per 2x2 block, as the sky

// Light shafts (23/11: the sun through the Canyon tunnel's openings,
// seen in the air). The eye ray through pixel `c` is marched up to the
// surface (or shaft_dist), each sample asking if the sun reaches it. Sunlit
// air between shadows is what shows: the haze is lit share times shadowed
// share (4 f (1 - f), at most 1), so air all in the sun (open road) or all in
// the shade adds nothing. Scaled by how deep the ray went (full from 0.4
// shaft_dist).
static const uint kShaftSteps = 12;
RWStructuredBuffer<uint> haze_lo : register(u1); // the shafts, one per light-shaft sample cell
float shafts_at(int2 c, float z) {
    const float far_z = z > 0.0 ? min(z, p.shaft_dist) : p.shaft_dist;
    const float3 dir = true_point(c, 1.0); // the eye ray, z = 1
    const float3 scale = float3(p.focus, 1.0);
    const float step_z = p.shaft_dist / float(kShaftSteps);
    const float phase = frac(p.shaft_phase);
    float lit_length = 0.0, last_t = 0.0;
    bool last_lit = false;
    [loop] for (uint k = 0; k < kShaftSteps; ++k) {
        const float t = (float(k + 1) - phase) * step_z;
        if (t > far_z) break;
        last_lit = !blocked(dir * t * scale, p.sun, 0.0, 1e7);
        if (last_lit) lit_length += t - last_t;
        last_t = t;
    }
    if (last_t == 0.0) return 0.0;
    if (last_lit) lit_length += far_z - last_t;
    const float f = saturate(lit_length / far_z);
    // Air scatters sunlight mostly forward: shafts show looking towards the
    // sun and hardly with the sun behind (a forest seen with the sun at the
    // back was a white fog, 23/11). ((1 + cos) / 2)^1.5: 1 facing the sun,
    // 0.35 across it, 0.1 at 115 degrees, 0 straight away from it.
    const float facing = dot(normalize(dir), normalize(p.sun / scale));
    const float forward = pow(saturate(0.5 + 0.5 * facing), 1.5);
    return p.shaft * forward * min(4.0 * f * (1.0 - f) * far_z / (0.4 * p.shaft_dist), 1.0);
}

// Dust density decreases with the distance below static overhead geometry.
float sheltered_density(float3 origin, float3 up) {
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = up;
    ray.TMin = 0.01;
    ray.TMax = 24.0;
    RayQuery<RAY_FLAG_FORCE_NON_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> query;
    query.TraceRayInline(scene, RAY_FLAG_NONE, 0xff, ray);
    while (query.Proceed()) {
        if (query.CandidateInstanceID() == 0 && query.CandidateGeometryIndex() == 0 &&
            query.CandidatePrimitiveIndex() >= p.fixed_opaque_begin)
            query.CommitNonOpaqueTriangleHit();
    }
    if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return 0.0;
    return 1.0 - smoothstep(12.0, 24.0, query.CommittedRayT());
}

float2 sheltered_air(int2 c, float z) {
    if (z == 0.0 || p.fixed_opaque_begin == 0xffffffffu) return 0.0;
    const float3 endpoint = true_point(c, z);
    const float3 scale = float3(p.focus, 1.0);
    const float3 sun = normalize(p.sun / scale);
    const float3 up = normalize(p.up) * scale;
    const uint steps = 12;
    const float3 step = endpoint * scale / float(steps);
    const float step_length = length(endpoint) / float(steps);
    const float phase = 0.8775 / pow(1.1225 - 0.7 * dot(normalize(endpoint), sun), 1.5);
    float transmission = 1.0, scattered = 0.0;
    [loop] for (uint i = 0; i < steps; ++i) {
        const float3 at = (float(i) + 0.5) * step;
        const float density = sheltered_density(at, up);
        if (density == 0.0) continue;
        const float segment = exp(-0.005 * p.shaft * density * step_length);
        if (!blocked(at, sun * scale, 0.001, 1e7))
            scattered += transmission * (1.0 - segment);
        transmission *= segment;
    }
    return float2(0.65 * phase * scattered, 1.0 - transmission);
}

float2 air_cell(uint index) {
    const uint pair = haze_lo[index];
    if (p.physical_air == 2) return float2(f16tof32(pair & 0xffff), f16tof32(pair >> 16));
    return float2(asfloat(pair), 0.0);
}

float2 compose_air(float surface, float2 air, float lit, float3 endpoint) {
    if (p.physical_air == 3) {
        float transmission=exp(-0.002 * p.shaft * length(endpoint));
        return float2(surface * transmission, air.x * (1.0 - transmission));
    }
    if (p.physical_air == 2) return float2(surface * (1.0 - air.y), air.x);
    return float2(surface, air.x * (1.0 - lit));
}

bool faces_away(int2 pixel) {
    return ((uint)view_z[pixel].y & 131072u) != 0u;
}

struct ReliefEdge { float4 plane; float4 side; float4 along; float4 limits; };
float4 record_a(Cutout a){return float4(asfloat(a.info_x),asfloat(a.info_y),a.uv[0]);}
float4 record_b(Cutout a){return float4(a.uv[1],a.uv[2]);}
int static_visibility(float3 at, float3 n, float3 sun) {
    float3 scale=float3(p.focus,1);
    RayDesc ray;
    ray.Origin=(at+n*p.min_start)*scale;ray.Direction=sun*scale;
    ray.TMin=max(.001,p.min_start);ray.TMax=1e7;
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> rq;
    rq.TraceRayInline(scene,RAY_FLAG_NONE,0xff,ray);
    while(rq.Proceed()) if(cutout_solid(cutouts[1024u+rq.CandidatePrimitiveIndex()],rq.CandidateTriangleBarycentrics())) rq.CommitNonOpaqueTriangleHit();
    if(rq.CommittedStatus()!=COMMITTED_TRIANGLE_HIT)return 1;
    if(rq.CommittedInstanceID()==1u)return 0;
    if(rq.CommittedGeometryIndex()!=0)return -1;
    uint first=p.stable>>12u,index=rq.CommittedPrimitiveIndex();
    if(first){Cutout m=cutouts[1024u+first-1u+index/64u];uint w=(index&63u)<32u?m.info_x:m.info_y;
        if(((w>>(index&31u))&1u)!=0u)return -1;}
    return 0;
}
uint find_relief(int2 pixel,float3 at,out ReliefEdge e){
    e=(ReliefEdge)0;
    uint2 tile=min(uint2(31,15),uint2(pixel)*uint2(32,16)/p.size);
    Cutout bin=cutouts[tile.y*32+tile.x];
    uint ids[8]={bin.info_x,bin.info_y,asuint(bin.uv[0].x),asuint(bin.uv[0].y),asuint(bin.uv[1].x),asuint(bin.uv[1].y),asuint(bin.uv[2].x),asuint(bin.uv[2].y)};
    [loop] for(uint i=0;i<8;i++){
        if(!ids[i])break;
        uint off=512u+2u*(ids[i]-1u);Cutout a=cutouts[off],b=cutouts[off+1];
        e.plane=record_a(a);e.side=record_b(a);e.along=record_a(b);e.limits=record_b(b);
        float s=dot(e.side.xyz,at)-e.side.w,l=dot(e.along.xyz,at)-e.along.w;
        if(abs(dot(e.plane.xyz,at)-e.plane.w)>.035 || abs(s)>e.limits.y || l<.02 || l>e.limits.x-.02)continue;
        float3 n=e.plane.xyz;if(dot(n,at)>0)n=-n;
        float3 centre=at-e.side.xyz*s;
        float3 sun=normalize(p.sun/float3(p.focus,1));
        float step=e.limits.y*.90;
        if(static_visibility(centre+step*e.side.xyz,n,sun)==1 &&
           static_visibility(centre-step*e.side.xyz,n,sun)==0 &&
           static_visibility(at,n,sun)>=0)return ids[i];
    }
    return 0;
}
float4 view_edge(ReliefEdge e,float2 px) {
    float2 xy=((px+.5)*p.to_screen-p.origin)/p.focus;
    float3 eye=float3(xy.x,-xy.y,1);
    float den=dot(e.plane.xyz,eye);float z=e.plane.w/den;
    float3 at=eye*z;
    return float4(at,dot(e.side.xyz,at)-e.side.w);
}
float edge_light(ReliefEdge e,int2 px,float fallback) {
    float4 c=view_edge(e,px);float s=c.w;
    float pixel=abs(view_edge(e,float2(px)+float2(.5,0)).w-view_edge(e,float2(px)-float2(.5,0)).w)
               +abs(view_edge(e,float2(px)+float2(0,.5)).w-view_edge(e,float2(px)-float2(0,.5)).w);
    float w=max(2*e.limits.z,pixel);
    float visible=saturate(.5+s/max(w,.001));
    float weight=1-smoothstep(.68*e.limits.y,e.limits.y,abs(s));
    return lerp(fallback,lerp(p.strength,1,visible),weight);
}

void shade_pixel(uint3 id, uint3 local, uint pixel_scale, uint shaft_stride, uint sky_rays) {
    const uint2 base = id.xy * pixel_scale;
    const int2 c = int2(min(base + pixel_scale - 1u, p.size - 1u));
    const bool inside = all(base < p.size);
    const float z_signed = inside ? view_z[c] : 0.0; // < 0: the player's car
    const float z = abs(z_signed);
    const float3 at_true = true_point(c, z_signed);
    // One work item per output pixel at large 2x targets. Neighbouring
    // work items still share the sky and sun samples in a 2x2 block.
    if (all((local.xy & 1u) == 0u)) {
        const int2 b = int2(local.xy >> 1);
        z_block[b.y][b.x] = pixel_scale == 1 ? z : z_signed;
        sun_block[b.y][b.x] = z > 0.0 ? sun_at(c, at_true, z, ign(int2(id.xy >> 1))) : 1.0;
        if (p.sky > 0.0) sky_block[b.y][b.x] = z > 0.0 ? sky_at(c, z, at_true, pixel_scale, sky_rays) : 1.0;
    }
    GroupMemoryBarrierWithGroupSync();
    // Reconstruct the light shafts from the grid with bilinear filtering.
    float2 haze = 0.0;
    if (p.shaft > 0.0) {
        const uint2 lo = (p.size + shaft_stride - 1u) / shaft_stride;
        const float2 g = clamp((float2(base) + 0.5 * float(pixel_scale)) / float(shaft_stride) - 0.5, 0.0, float2(lo - 1u));
        const uint2 g0 = uint2(g), g1 = min(g0 + 1u, lo - 1u);
        const float2 w = g - float2(g0);
        const float2 a = lerp(air_cell(g0.y * lo.x + g0.x), air_cell(g0.y * lo.x + g1.x), w.x);
        const float2 b = lerp(air_cell(g1.y * lo.x + g0.x), air_cell(g1.y * lo.x + g1.x), w.x);
        haze = lerp(a, b, w.y);
    }
    if (!inside) return;

    // Average nearby samples on this surface only. Reject samples across
    // silhouettes, including the player's car, which has its own camera.
    const int2 b = int2(local.xy >> 1);
    const float depth = pixel_scale == 1 ? z : z_signed;
    float minimum_sun=1.0, maximum_sun=0.0, depth_span=0.0;
    float sun_sum = 0.0, sky_sum = 0.0, weight = 0.0;
    if (z > 0.0) {
        [unroll] for (int j = -1; j <= 1; ++j)
            [unroll] for (int i = -1; i <= 1; ++i) {
                const int2 o = clamp(b + int2(i, j), 0, 7);
                const float w = abs(z_block[o.y][o.x] - depth) <= 0.05 * z ? 1.0 : 0.0;
                if (w > 0.0) {
                    minimum_sun=min(minimum_sun,sun_block[o.y][o.x]);
                    maximum_sun=max(maximum_sun,sun_block[o.y][o.x]);
                    depth_span=max(depth_span,abs(z_block[o.y][o.x]-depth));
                }
                sun_sum += w * sun_block[o.y][o.x];
                if (p.sky > 0.0) sky_sum += w * sky_block[o.y][o.x];
                weight += w;
            }
    }
    // The sky estimate still benefits from spatial filtering. For direct sun,
    // only share an agreed visibility over a small receiver footprint. Sloped
    // planes can recede substantially over four raster samples at grazing angles.
    const bool sampled_here=all((local.xy & 1u)==0u);
    const bool uncertain=maximum_sun>minimum_sun || depth_span>0.25;
    const float previous_sun=weight>0.0 ? sun_sum/weight : 1.0;
    float sun=previous_sun;
    if (z>0.0 && (weight==0.0 || uncertain)) {
        sun=sampled_here ? sun_block[b.y][b.x] : sun_at(c,at_true,z,ign(c));
    }
    const float sky = p.sky <= 0.0 ? 1.0 : weight > 0.0 ? sky_sum / weight : sky_block[b.y][b.x];
    const float lit = saturate((sun - p.strength) / max(1.0 - p.strength, 1e-3));
    const float2 packed = z > 0.0 ? compose_air(sun * (1.0 - p.sky + p.sky * sky), haze, lit, at_true)
                                  : float2(1.0, 0.0);
    ReliefEdge edge=(ReliefEdge)0;
    uint receiver=(uint)view_z[c].y;
    uint edge_id=0;
    if(pixel_scale==2 && z_signed>0 && (receiver&65536u)!=0u && (receiver&131072u)==0u)
        edge_id=find_relief(c,at_true,edge);
    if (pixel_scale == 1) {
        light[c] = faces_away(c) ? compose_air(p.strength * (1.0 - p.sky + p.sky * sky), haze, 0, at_true) : packed;
        return;
    }

    // Keep the full-resolution depth mask. In a pixel split across two
    // surfaces, trace the sun from the other surface rather than spreading
    // light across a railing, HUD edge or the silhouette of the player's car.
    [unroll] for (uint y = 0; y < 2; ++y)
        [unroll] for (uint x = 0; x < 2; ++x) {
            const int2 q = int2(base + uint2(x, y));
            if (any(uint2(q) >= p.size)) continue;
            const float other = view_z[q];
            bool wire_q=(((uint)view_z[q].y >> 18u)&15u)==4u;
            bool wire_c=(((uint)view_z[c].y >> 18u)&15u)==4u;
            const bool cut_q=(uint(view_z[q].y) & (1u<<22u))!=0u;
            const bool cut_c=(uint(view_z[c].y) & (1u<<22u))!=0u;
            bool share_layer=(wire_q==wire_c) && cut_q==cut_c;

            bool resolve=edge_id!=0 && other>0 && ((uint)view_z[q].y&262143u)==(receiver&262143u) && abs(other-z_signed)<=.05*z;
            float fixed_sun=resolve?edge_light(edge,q,sun):sun;
            if (other==0.0) {
                light[q]=float2(1.0,0.0);
                continue;
            }
            const bool same=share_layer && abs(other-z_signed)<=0.05*z;
            const bool away=faces_away(q);
            if(resolve){
                float vis=saturate((fixed_sun-p.strength)/max(1.0-p.strength,1e-3));
                light[q]=compose_air(fixed_sun*(1.0-p.sky+p.sky*sky),haze,vis,true_point(q,other));continue;
            }
            if (same && (!cut_q || away)) {
                light[q]=away ? compose_air(p.strength*(1.0-p.sky+p.sky*sky),haze,0,at_true) : packed;
                continue;
            }
            // A single ray-query path serves both the mesh and depth discontinuities.
            const float other_z=abs(other);
            const float3 at_other=true_point(q,other);
            float direct=p.strength;
            if (!away) direct=all(q==c) && sampled_here ? sun_block[b.y][b.x] : sun_at(q,at_other,other_z,ign(q));
            float sky_other=sky;
            if (!same) sky_other=p.sky>0.0 ? sky_at(q,other_z,at_other,2,sky_rays) : 1.0;
            const float visibility=saturate((direct-p.strength)/max(1.0-p.strength,1e-3));
            light[q]=compose_air(direct*(1.0-p.sky+p.sky*sky_other),haze,visibility,at_other);
        }
}

[RootSignature(ROOT)]
[numthreads(16, 16, 1)]
void cs_shadow(uint3 id : SV_DispatchThreadID, uint3 local : SV_GroupThreadID) {
    shade_pixel(id, local, 1, 8, kSkyRays);
}

[RootSignature(ROOT)]
[numthreads(16, 16, 1)]
void cs_shadow_large(uint3 id : SV_DispatchThreadID, uint3 local : SV_GroupThreadID) {
    id.xy+=uint2(p.fixed_opaque_begin & 65535u,p.fixed_opaque_begin>>16u);
    shade_pixel(id, local, 2, 12, kSkyRays);
}

// Unit extinction per camera-space length. Integrate in optical depth so a
// distant endpoint does not create a camera-centred sampling boundary.
float extinction_outdoor() { return 0.002 * p.shaft; }
float illuminated_air(int2 c, float z) {
    if (z == 0.0 || p.shaft <= 0.0) return 0.0;
    float3 endpoint = true_point(c, z);
    float distance = length(endpoint);
    float3 dir = endpoint / max(distance, 1e-6);
    float3 scale = float3(p.focus, 1.0);
    float sigma = extinction_outdoor();
    float optical_loss = 1.0 - exp(-sigma * distance);
    float open = 0.0;
    [loop] for (uint j = 0; j < kShaftSteps; ++j) {
        float fraction = (float(j) + 0.5) / float(kShaftSteps);
        float travel = -log(max(1e-6, 1.0 - fraction * optical_loss)) / sigma;
        open += !blocked(dir * travel * scale, p.sun, 0.0, 1e7) ? 1.0 : 0.0;
    }
    float cosine = dot(dir,normalize(p.sun / scale));
    float phase = 0.8775 / pow(1.1225 - 0.7 * cosine, 1.5);
    return 0.65 * phase * open / float(kShaftSteps);
}

void write_shafts(uint3 id, uint stride) {
    const uint2 lo = (p.size + stride - 1u) / stride;
    if (any(id.xy >= lo)) return;
    const int2 c = min(int2(id.xy * stride + stride / 2u), int2(p.size) - 1);
    uint packed;
    if (p.physical_air == 2) {
        const float2 air = sheltered_air(c, view_z[c]);
        packed = f32tof16(air.x) | (f32tof16(air.y) << 16);
    } else {
        packed = asuint(p.physical_air==3 ? illuminated_air(c,view_z[c].x) : shafts_at(c, abs(view_z[c])));
    }
    haze_lo[id.y * lo.x + id.x] = packed;
}

[RootSignature(ROOT)]
[numthreads(8, 8, 1)]
void cs_shafts(uint3 id : SV_DispatchThreadID) {
    write_shafts(id, 8);
}

[RootSignature(ROOT)]
[numthreads(8, 8, 1)]
void cs_shafts_large(uint3 id : SV_DispatchThreadID) {
    write_shafts(id, 12);
}
