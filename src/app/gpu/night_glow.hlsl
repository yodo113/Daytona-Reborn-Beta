// Halos et eclats des lumieres de nuit (Nightona), sur l'image du jeu avant
// sa mise a l'ecran. Quatre passes, toutes plein ecran :
//  1. ps_glow_gather : l'image au quart -> la lumiere la plus vive de chaque
//     bloc (rgb, en lumiere) et la luminance moyenne du bloc (a). Le HUD
//     (alpha 0, pose par les couches avant) n'emet rien.
//  2. ps_glow_emit   : ce qui emet vraiment : un point nettement plus vif que
//     ses alentours (la moyenne d'un niveau de mip plus bas). Le ciel clair,
//     un mur eclaire ou une large flaque de lumiere n'emettent presque rien :
//     seuls les feux ressortent, de pres comme de loin.
//  3. ps_glow_flare  : halo local (disque doux) + eclat en etoile (quatre
//     branches longues, quatre courtes), au quart de la resolution.
//  4. ps_glow_add    : ajout a l'image en melange "ecran" (jamais au-dela du
//     blanc, pas d'eblouissement) ; remet l'alpha a 1 partout.

struct Quad {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

Quad vs_glow(uint vertex : SV_VertexID) {
    Quad o;
    o.uv = float2((vertex << 1) & 2, vertex & 2);
    o.position = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}

Texture2D<float4> source : register(t0, space2);
SamplerState linear_clamp : register(s0, space2);

cbuffer GlowSettings : register(b0, space3) {
    float2 source_texel; // 1 / taille de la texture lue
    float taps;          // passe 1 : prises bilineaires par cote (2 ou 4)
    float halo_radius;   // passe 3 : rayon du halo, en texels du quart
    float star_length;   // passe 3 : longueur d'une grande branche, en texels
    float halo_gain;     // 0..1.5
    float star_gain;     // 0..1.5
    float surround_lod;  // passe 2 : niveau de mip des alentours
};

float luma(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }

float4 ps_glow_gather(Quad i) : SV_Target {
    // Le bloc de 4x4 (ou 8x8 en sur-echantillonnage) pixels sous ce texel,
    // lu par prises bilineaires de 2x2 : aucun pixel n'echappe, meme un feu
    // d'un seul pixel au loin.
    const float n = taps;
    float3 peak = 0;
    float peak_y = -1, sum_y = 0;
    for (float y = 0; y < n; ++y)
        for (float x = 0; x < n; ++x) {
            const float2 offset = (float2(x, y) - (n - 1) * 0.5) * 2.0 * source_texel;
            const float4 c = source.SampleLevel(linear_clamp, i.uv + offset, 0);
            const float3 light = pow(max(c.rgb, 0.0), 2.2) * c.a; // HUD : alpha 0
            const float l = luma(light);
            sum_y += l;
            if (l > peak_y) { peak_y = l; peak = light; }
        }
    return float4(peak, sum_y / (n * n));
}

float4 ps_glow_emit(Quad i) : SV_Target {
    const float4 here = source.SampleLevel(linear_clamp, i.uv, 0);
    const float around = max(source.SampleLevel(linear_clamp, i.uv, surround_lod).a,
                             source.SampleLevel(linear_clamp, i.uv, surround_lod - 1.0).a);
    const float l = luma(here.rgb);
    // Contraste local : le feu doit dominer nettement son voisinage.
    const float w = saturate((l - 2.5 * around - 0.06) / 0.22);
    return float4(here.rgb * w * w, 1);
}

float3 emitted(float2 uv) { return source.SampleLevel(linear_clamp, uv, 0).rgb; }
// Le halo lit le niveau 1 (deja adouci) : un disque doux, sans grains.
float3 soft_emitted(float2 uv) { return source.SampleLevel(linear_clamp, uv, 1).rgb; }

float4 ps_glow_flare(Quad i) : SV_Target {
    const float2 t = source_texel;
    // Halo : le centre et deux anneaux de six prises, decales l'un de l'autre.
    float3 halo = soft_emitted(i.uv) * 0.22;
    [unroll] for (int k = 0; k < 6; ++k) {
        const float a = k * 1.0471976;
        const float2 d1 = float2(cos(a), sin(a)) * halo_radius * 0.45;
        const float2 d2 = float2(cos(a + 0.5235988), sin(a + 0.5235988)) * halo_radius;
        halo += soft_emitted(i.uv + d1 * t) * 0.085 + soft_emitted(i.uv + d2 * t) * 0.045;
    }
    // Etoile : branches horizontale et verticale longues, diagonales courtes.
    // Chaque branche s'amincit vers sa pointe ; prises a moins de deux
    // texels d'ecart, pour un trait continu et non des perles.
    float3 star = 0;
    [unroll] for (int b = 0; b < 8; ++b) {
        const float a = b * 0.7853982;
        const bool short_ray = (b & 1) != 0;
        const float len = short_ray ? star_length * 0.45 : star_length;
        const int n = short_ray ? 6 : 12;
        const float weight = (short_ray ? 0.05 : 0.09) * 6.0 / n;
        const float2 dir = float2(cos(a), sin(a)) * t;
        [unroll] for (int s = 1; s <= n; ++s) {
            const float f = s / float(n);
            star += emitted(i.uv + dir * (len * f)) * (1.0 - f) * (1.0 - f) * weight;
        }
    }
    // L'eclat tire un peu vers le blanc, le halo garde la couleur du feu.
    star = lerp(star, luma(star).xxx, 0.35);
    return float4(halo * halo_gain + star * star_gain, 1);
}

// Optional roll-off on the combined halo and rays, before upscaling.
// Leave faint signals alone. The shoulder has unit slope at the knee and
// approaches a finite ceiling even when several bright lamps overlap.
// A common RGB factor preserves the hue of red and amber signals.
float4 ps_glow_relief(Quad i) : SV_Target {
    const float3 glow = ps_glow_flare(i).rgb;
    const float y = luma(glow);
    const float knee = 0.018;
    const float over = max(y - knee, 0.0);
    const float gain = 1.0 - (over / max(y, knee)) * (over / (0.10 + over));
    return float4(glow * gain, 1);
}

float4 ps_glow_add(Quad i) : SV_Target {
    const float3 light = source.SampleLevel(linear_clamp, i.uv, 0).rgb;
    // Compression douce puis retour aux niveaux de l'image (gamma 2,2).
    const float3 soft = light / (1.0 + light);
    // Roll back only the optical overlay. Keep small signals and the base exposure.
    const float peak = smoothstep(0.010, 0.110, luma(soft));
    const float gain = 1.0 - 0.12 * peak;
    return float4(pow(soft, 1.0 / 2.2) * gain, 1);
}
