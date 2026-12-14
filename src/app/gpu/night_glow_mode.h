#pragma once
#include <cstdlib>

namespace app {
enum class GlowMode { Reference, SoftHalo, SoftHaloAndLamps };
inline GlowMode night_glow_mode() {
    static const auto mode = [] {
        const char *v = std::getenv("M2_GLOW_RELIEF");
        if (v && *v && !v[1]) {
            if (*v == '1') return GlowMode::SoftHalo;
            if (*v == '2') return GlowMode::SoftHaloAndLamps;
        }
        return GlowMode::Reference;
    }();
    return mode;
}
}
