// Cerisiers d'Expert en profondeur reelle (M2_EXPERT_PROFONDEUR_REELLE=1).
// scripts/build_vraie_profondeur.py le compile en DXIL (Direct3D 12 seul)
// et ecrit src/app/gpu/vraie_profondeur_gen.h.
//
// The foreground pass reserves the pixels of the HUD and the player's glass.
// The scene pass below converts the remaining pixels to reverse depth.
#include "m2.hlsl"

static const float kTrueNear = 0.05;

float ps_true_depth(PolyOut i) : SV_Depth { return 1.0; }

// La profondeur reelle du decor tiree de la z de vue (dxr.hlsl ps_view_z :
// le z du polygone qui a gagne chaque pixel, texels transparents exclus).
// Plein ecran, sans couleur ; 0 (loin) ou rien n'est trace ; la voiture du
// joueur y est en z negatif.
float ps_depth_from_view_z(QuadOut i) : SV_Depth {
    const float z = layer_tex.Load(int3(int2(i.pos.xy), 0)).r;
    if (z < 0.0) return 1.0; // Visible surface of the local car in its own projection.
    return z > 0.0 ? min(kTrueNear / z, 1.0) : 0.0;
}
