#pragma once

#include "app/course_catalog.h"
#include "runtime/m2_board.h"
#include "runtime/zip.h"

#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace app::courses {

// Load into the still-local images. Any failure discards the entire set before
// constructing the game, so a missing track cannot start Beginner by mistake.
inline void load(rt::M2Board::Images &images, const std::filesystem::path &root, unsigned index) {
    if (!extra(index)) throw std::runtime_error("Invalid solo course");
    const auto &entry = all[index];
    const auto dir = root / ("cs" + std::to_string(index));
    auto read = [&](const char *name, std::vector<uint8_t> &region, uint32_t crc) {
        std::ifstream in(dir / name, std::ios::binary | std::ios::ate);
        if (!in || in.tellg() != std::streamoff(region.size()) ||
            !in.seekg(0).read(reinterpret_cast<char *>(region.data()), std::streamsize(region.size())) ||
            rt::crc32(region.data(), region.size()) != crc)
            throw std::runtime_error(std::string(entry.title) + " - " + name + " missing or invalid");
    };
    read("program.bin", images.program, entry.crc[0]);
    read("main_data.bin", images.main_data, entry.crc[1]);
    read("copro_data.bin", images.copro_data, entry.crc[2]);
    read("polygons.bin", images.polygons, entry.crc[3]);
    read("textures.bin", images.textures, entry.crc[4]);
}

} // namespace app::courses
