#pragma once
#include <SDL3/SDL.h>
#include <filesystem>
#include <string>

namespace app::course_import {
// Only a presence check for the menu. The importer verifies the full catalogue
// and every CRC. The game also checks each region when loading a course.
inline unsigned installed() {
    const char *base = SDL_GetBasePath();
    if (!base) return 0;
    const auto root = std::filesystem::u8path(base) / "courses";
    const struct { const char *file; unsigned mib; } regions[] = {
        {"program.bin",2}, {"main_data.bin",32}, {"copro_data.bin",8},
        {"polygons.bin",16}, {"textures.bin",16}
    };
    unsigned n = 0;
    for (unsigned i = 3; i < 8; ++i) {
        auto dir = root / ("cs" + std::to_string(i));
        bool full = true;
        for (auto r : regions) {
            std::error_code ec;
            if (std::filesystem::file_size(dir / r.file, ec) != (r.mib << 20) || ec) {
                full = false;
                break;
            }
        }
        if (full) ++n;
    }
    return n;
}
inline bool present() { return installed() == 5; }
} // namespace app::course_import
