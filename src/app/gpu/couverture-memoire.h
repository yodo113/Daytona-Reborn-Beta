#pragma once
#include <array>
#include "ajours-reguliers.h"
namespace lattice_cache {
inline bool material(const rt::VideoMem& mem, uint64_t instance, unsigned page, unsigned flags) {
    if (!mem.tex0 || !mem.tex1 || page >= 8192) return false;
    struct Cache {
        uint64_t generation{}, instance{};
        std::array<uint8_t, 8192 * 64> entries{};
    };
    static Cache cache;
    if (cache.generation != mem.tex_generation || cache.instance != instance) {
        cache.entries.fill(0);
        cache.instance = instance;
        cache.generation = mem.tex_generation;
    }
    const unsigned dimensions = (flags >> 17) & 63;
    auto &entry = cache.entries[page * 64 + dimensions];
    if (entry == 0) {
        const unsigned w = 32u << (dimensions & 7);
        const unsigned h = 32u << (dimensions >> 3);
        entry = openwork::classify(mem, page, w, h) ? 2 : 1;
    }
    return entry == 2;
}
}
