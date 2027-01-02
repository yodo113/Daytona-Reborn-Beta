// Daytona colour grade for the final native display pass (SDR and HDR10).
// Inputs are linear scRGB (1 unit = 80 nits). Keep all grey levels neutral.
// 50 targets the measured daylight look. 0 is an exact bypass.
float3 DaytonaGrade(float3 source, float amount) {
    float3 rgb = max(source, 0.0);
    float y = dot(rgb, float3(0.2126, 0.7152, 0.0722));
    float hi = max(rgb.r, max(rgb.g, rgb.b));
    float lo = min(rgb.r, min(rgb.g, rgb.b));
    float spread = (hi - lo) / max(hi, 0.001);
    float fade = smoothstep(0.003, 0.036, y);
    float k = y * 4.8;
    float lift = 1.0 + 1.27 / (1.0 + k * k) + 0.135 * smoothstep(0.20, 0.72, y);
    float warm = smoothstep(0.09, 0.46, (rgb.r - rgb.b) / max(hi, 0.001));
    float sky = smoothstep(0.18, 0.58, (rgb.b - rgb.r) / max(hi, 0.001))
              * smoothstep(0.08, 0.40, (rgb.b - rgb.g) / max(hi, 0.001));
    // Open shadows, add chroma to ochre and preserve near-neutral asphalt.
    float sat = 1.0 + 0.16 * smoothstep(0.03, 0.11, spread)
              + 0.35 * warm * smoothstep(0.095, 0.27, y);
    float3 lit = (y + (rgb - y) * sat) * (lift + 0.14 * warm * smoothstep(0.15, 0.43, y) * (1.0 - smoothstep(0.65, 1.5, y)));
    // Strong blue skies need less red haze, not a global blue shift.
    float3 cool = float3(rgb.r - 0.061 * rgb.b, rgb.g * 1.13,
                         rgb.b * (1.75 - 0.46 * smoothstep(0.83, 2.18, rgb.b)));
    float3 corrected = lerp(lit, cool, sky * smoothstep(0.05, 0.32, hi));
    // No clipping of HDR highlights or negative wide-gamut components.
    float weight = fade * (1.0 - smoothstep(2.0, 2.53, y));
    weight *= 1.0 - smoothstep(2.15, 2.75, hi);
    // Protect saturated HUD colours and the paper-white shoulder. Use
    // extra strength above 50 mostly for colour, not another exposure gain.
    float3 delta = (max(corrected, 0.0) - rgb) * weight;
    float3 liftRGB = delta * min(1.0, amount * 0.02);
    float excess = max(0.0, amount * 0.02 - 1.0);
    liftRGB += excess * (delta - 0.75 * dot(delta, float3(0.2126, 0.7152, 0.0722)));
    float3 headroom = max(0.0, 2.55 - rgb);
    return source + clamp(liftRGB, -rgb, headroom);
}
