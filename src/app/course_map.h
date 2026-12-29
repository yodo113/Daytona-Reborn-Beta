// The line of a circuit, read from the player's own data when the home needs
// it: nothing of a circuit is in this program. Revision A main data: one
// record per course at 0x600020, whose sixth word points at the road's
// sections, in racing order, closed. Each has up to eight lanes; the lowest
// one in use is at the right of the road, the highest at the left.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

namespace app {

struct CourseMap {
    struct Point { float x = 0, y = 0, z = 0; }; // z grows away from the reader, x to the right
    std::vector<Point> line;                     // the middle of the road, one lap
    float width = 0;
    explicit operator bool() const { return line.size() >= 16; }
};

// `read(offset, to, size)` copies bytes of the main data, false outside it.
// `record`: 0 Three Seven Speedway and the added layouts, 1 Seaside Street
// Galaxy, 2 Dinosaur Canyon. Empty if anything is not as expected.
template <class Read> CourseMap parse_course_map(Read &&read, unsigned record) {
    constexpr uint32_t base = 0x02000000, records = 0x600020, stride = 0x20;
    constexpr uint32_t section = 164, lane = 20;
    const auto word = [&](uint32_t at, uint32_t &to) {
        uint8_t b[4];
        if (!read(at, b, sizeof b)) return false;
        to = b[0] | b[1] << 8 | b[2] << 16 | uint32_t(b[3]) << 24;
        return true;
    };
    uint32_t road = 0, count = 0, lanes = 0;
    if (!word(records + stride * record + 0x14, road) || road < base) return {};
    road -= base;
    if (!word(road, count) || !word(road + 4, lanes) || lanes != 8 || count < 16 || count > 4000) return {};
    CourseMap map;
    double width = 0;
    for (uint32_t i = 0; i <= count; ++i) { // the last one is numbered `count`
        uint8_t raw[section];
        if (!read(road + 8 + i * section, raw, sizeof raw) || raw[0] > raw[1] || raw[1] >= lanes) return {};
        float edge[2][3];
        for (int k = 0; k < 2; ++k)
            for (int j = 0; j < 3; ++j) {
                const uint8_t *b = raw + 4 + raw[k] * lane + 4 * j;
                const uint32_t bits = b[0] | b[1] << 8 | b[2] << 16 | uint32_t(b[3]) << 24;
                std::memcpy(&edge[k][j], &bits, 4);
                if (!std::isfinite(edge[k][j]) || std::abs(edge[k][j]) > 8192) return {};
            }
        map.line.push_back({(edge[0][0] + edge[1][0]) / 2, (edge[0][1] + edge[1][1]) / 2, (edge[0][2] + edge[1][2]) / 2});
        width += std::hypot(edge[0][0] - edge[1][0], edge[0][2] - edge[1][2]);
    }
    map.width = float(width / (count + 1));
    const auto &first = map.line.front(), &last = map.line.back();
    if (std::hypot(first.x - last.x, first.y - last.y, first.z - last.z) < .01f) map.line.pop_back(); // the lap is closed by itself
    return map;
}

inline CourseMap read_course_map(const std::vector<uint8_t> &data, unsigned record) {
    return parse_course_map([&](uint32_t at, uint8_t *to, size_t size) {
        if (at > data.size() || data.size() - at < size) return false;
        std::copy_n(data.data() + at, size, to);
        return true;
    }, record);
}

inline CourseMap read_course_map(const std::filesystem::path &file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return {};
    return parse_course_map([&](uint32_t at, uint8_t *to, size_t size) {
        return bool(in.seekg(at).read(reinterpret_cast<char *>(to), std::streamsize(size)));
    }, 0);
}

} // namespace app
