// The two cars of the game's own automatic / manual screen, read from the
// player's ROM and from the texture memory the game fills when it starts:
// nothing of them is in this program, only where to find them. Revision A.
// The result may be kept in the player's own folder, for the next start.
#pragma once

#include "runtime/raster.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace app {

struct CarModel {
    struct Face {
        float p[4][3]; // a triangle: the last two are the same
        float n[3];    // points into the car
        float uv[4][2]; // in pixels of its tile
        int32_t beside[4]; // the face across each side, p[k] to p[k + 1]; -1: none
        uint8_t tile, sorted, both_sides, shown;
    };
    // A piece of texture in its colours at full light, one pixel of margin
    // around; `ramp`: its mean colour from no light to full light.
    struct Tile {
        int32_t w = 0, h = 0;
        float ramp[17][3] = {};
        std::vector<uint32_t> pixels; // RGBA; none: a plain colour
    };
    struct Part { int32_t first = 0, count = 0; };
    enum { BodyAutomatic, SecondAutomatic, BodyManual, SecondManual, Windows, WheelLeft, WheelRight, parts_count };

    std::vector<Face> faces;
    std::vector<Tile> tiles;
    Part parts[parts_count];
    explicit operator bool() const { return !faces.empty(); }
};

// How every surface of theirs takes the light, as this screen sets it.
inline constexpr struct { float diffuse, ambient, scale; int powers; } car_shading{127, 47, 239, 3}; // squared three times

namespace car_detail {

struct Object { uint32_t shape, points, headers; int count; };
// In the order of CarModel's parts.
inline constexpr Object objects[] = {
    {0x0095ff9d, 0x001ef22e, 0x0014a488, 359}, {0x00961bbf, 0x001f0ae4, 0x0014aeb0, 23},
    {0x00960dae, 0x001f0000, 0x0014a99c, 359}, {0x00961cb0, 0x001f0ba4, 0x0014aee8, 23},
    {0, 0, 0, 13}, // the windows, elsewhere: below
    {0x008d9ec9, 0x0019e152, 0x00124a48, 255}, {0x008da8ca, 0x0019e912, 0x00124e44, 255},
};
// The windows, in the main data: the shape, eight texture coordinates a face,
// what this screen adds to them (the sky's place in the glass), one material.
inline constexpr uint32_t window_shape = 0x7c0010, window_points = 0x7ea000, window_shape_size = (6 + 13 * 10) * 4, window_points_size = 13 * 16;
inline constexpr uint16_t window_v = 31767, window_u = 32656;
inline constexpr std::array<uint16_t, 4> window_header = {0x4409, 0x0000, 0x1b98, 0x4680};

inline uint16_t le16(const uint8_t *p, uint32_t i) { return uint16_t(p[i * 2] | p[i * 2 + 1] << 8); }

struct Colours { // of one material, as the rasterizer finds them
    const rt::VideoMem &mem;
    uint32_t base, ramp;
    Colours(const rt::VideoMem &m, const std::array<uint16_t, 4> &h)
        : mem(m), base(le16(m.palram, (h[3] >> 6 & 0x3ff) + 0x1000)), ramp(uint32_t(h[1] & 0xff) << 7) {}
    std::array<uint8_t, 3> at(uint32_t luma) const {
        std::array<uint8_t, 3> c;
        for (uint32_t k = 0; k < 3; ++k) {
            const int raw = le16(mem.colorxlat, 0x2000 * k + ((base >> 5 * k & 0x1f) << 8) + luma) & 0xff;
            c[k] = uint8_t(std::max((raw - 64.0) * 255.0 / 191.0, 0.0));
        }
        return c;
    }
    std::array<uint8_t, 3> texel(uint32_t t, uint32_t light) const { // t: 0 to 15
        return at(std::min<uint32_t>(mem.lumaram[(ramp + t * 8) * 4] * light / 256, 0x3f));
    }
};

inline uint32_t texel(const uint32_t *sheet, uint32_t x, uint32_t y) {
    x &= 2047, y &= 1023;
    if (x >= 1024) x -= 1024, y ^= 1024; // two halves, one above the other
    const uint32_t at = y / 2 * 512 + x / 2;
    uint32_t v = sheet[at >> 1 & 0x7ffff];
    if (at & 1) v >>= 16;
    if (!(y & 1)) v >>= 8;
    if (!(x & 1)) v >>= 4;
    return v & 15;
}

} // namespace car_detail

// What is needed of the player's ROM images, kept until the game has loaded
// its first textures.
struct CarSource {
    std::vector<uint8_t> polygons, textures, window_shape, window_points;
    CarSource() = default;
    CarSource(const std::vector<uint8_t> &polygons, const std::vector<uint8_t> &textures, const std::vector<uint8_t> &main_data)
        : polygons(polygons), textures(textures) {
        using namespace car_detail;
        if (main_data.size() < car_detail::window_points + window_points_size) return;
        const auto part = [&](uint32_t at, uint32_t size) { return std::vector<uint8_t>(main_data.begin() + at, main_data.begin() + at + size); };
        window_shape = part(car_detail::window_shape, window_shape_size), window_points = part(car_detail::window_points, window_points_size);
    }
    explicit operator bool() const { return !window_points.empty(); }
};

// `mem`: the game's memories once those textures are in. Empty if anything is
// not as expected.
inline CarModel read_car_model(const CarSource &source, const rt::VideoMem &mem) {
    using namespace car_detail;
    const auto &polygons = source.polygons, &textures = source.textures;
    if (!source) return {};
    if (!std::has_single_bit(polygons.size()) || !std::has_single_bit(textures.size()) || !mem.palram || !mem.colorxlat || !mem.lumaram || !mem.tex0 || !mem.tex1) return {};
    const auto word = [&](uint32_t at) {
        const uint8_t *p = polygons.data() + (size_t(at) * 4 & (polygons.size() - 1));
        return p[0] | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
    };
    const auto window_word = [&](uint32_t at) {
        if (at >= window_shape_size / 4) return 0u;
        const uint8_t *p = source.window_shape.data() + at * 4;
        return p[0] | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
    };
    const auto half = [&](uint32_t at) { return le16(textures.data(), at & uint32_t(textures.size() / 2 - 1)); };
    using Header = std::array<uint16_t, 4>;
    CarModel out;
    std::map<Header, uint8_t> known;
    std::vector<Header> headers;

    for (int part = 0; part < CarModel::parts_count; ++part) {
        const Object &object = objects[part];
        const bool windows = part == CarModel::Windows;
        uint32_t at = object.shape & 0x7fffff, points = object.points, header = object.headers;
        bool sound = true;
        const auto vector = [&](float *to) {
            for (int k = 0; k < 3; ++k) {
                to[k] = std::bit_cast<float>(windows ? window_word(at++) : word(at++));
                sound &= std::isfinite(to[k]) && std::abs(to[k]) < 16;
            }
        };
        // Strips: each face starts from two points of the one before.
        float a[3], b[3];
        vector(a), vector(b);
        out.parts[part].first = int32_t(out.faces.size());
        for (int i = 0; i < object.count; ++i) {
            const uint32_t link = windows ? window_word(at++) : word(at++);
            if (!(link & 3)) break;
            CarModel::Face f{};
            float c[3], e[3];
            vector(f.n), vector(c);
            const bool quad = link & 1;
            if (quad) vector(e);
            else at += 3, std::copy_n(c, 3, e);
            if (!sound) return {};
            std::copy_n(b, 3, f.p[0]), std::copy_n(a, 3, f.p[1]), std::copy_n(c, 3, f.p[2]), std::copy_n(e, 3, f.p[3]);
            Header h = window_header;
            if (windows) {
                for (uint32_t k = 0; k < 4; ++k) {
                    f.uv[k][1] = uint16_t(le16(source.window_points.data(), uint32_t(i) * 8 + 2 * k) + window_v) / 8.f;
                    f.uv[k][0] = uint16_t(le16(source.window_points.data(), uint32_t(i) * 8 + 2 * k + 1) + window_u) / 8.f;
                }
                if (!quad) std::copy_n(f.uv[2], 2, f.uv[3]);
            } else {
                for (int k = 0; k < 4; ++k) h[k] = half(header + k);
                for (int k = 0; k < (quad ? 4 : 3); ++k) {
                    f.uv[k][1] = half(points + 2 * k) / 8.f;
                    f.uv[k][0] = half(points + 2 * k + 1) / 8.f;
                }
                if (!quad) std::copy_n(f.uv[2], 2, f.uv[3]);
            }
            const auto [found, added] = known.try_emplace(h, uint8_t(headers.size()));
            if (added) {
                if (headers.size() == 255) return {};
                headers.push_back(h);
            }
            f.tile = found->second;
            f.sorted = link >> 10 & 3, f.both_sides = link >> 17 & 1, f.shown = (link >> 8 & 3) != 0;
            out.faces.push_back(f);
            points += quad ? 8 : 6;
            header += uint32_t((int32_t(link << 15) >> 27) * 4);
            switch (link >> 8 & 3) {
            case 1: std::copy_n(c, 3, b); break;
            case 3: std::copy_n(e, 3, a); break;
            default: std::copy_n(c, 3, a), std::copy_n(e, 3, b); break;
            }
        }
        out.parts[part].count = int32_t(out.faces.size()) - out.parts[part].first;
        if (out.parts[part].count * 10 < object.count * 9) return {};

        // Which faces touch, for a smooth outline.
        const int first = out.parts[part].first, last = first + out.parts[part].count;
        std::map<std::array<float, 6>, std::pair<int, int>> sides;
        for (int i = first; i < last; ++i)
            for (int k = 0; k < 4; ++k) {
                auto &f = out.faces[i];
                f.beside[k] = -1;
                std::array<float, 3> p, q;
                std::copy_n(f.p[k], 3, p.begin()), std::copy_n(f.p[(k + 1) & 3], 3, q.begin());
                if (p == q) { f.beside[k] = i; continue; }
                if (q < p) std::swap(p, q);
                const auto [other, single] = sides.try_emplace({p[0], p[1], p[2], q[0], q[1], q[2]}, i, k);
                if (single) continue;
                f.beside[k] = other->second.first;
                out.faces[other->second.first].beside[other->second.second] = i;
            }
    }

    // The piece of each texture in use, unrolled where it repeats.
    out.tiles.resize(headers.size());
    for (size_t t = 0; t < headers.size(); ++t) {
        const Header &h = headers[t];
        const Colours colours(mem, h);
        auto &tile = out.tiles[t];
        const auto ramp = [&](const std::array<uint32_t, 16> &weights, auto &&colour) {
            uint32_t total = 0;
            for (const uint32_t w : weights) total += w;
            for (uint32_t i = 0; i <= 16; ++i)
                for (uint32_t v = 0; v < 16; ++v) {
                    if (!weights[v]) continue;
                    const auto c = colour(v, std::min(255u, i * 16));
                    for (int k = 0; k < 3; ++k) tile.ramp[i][k] += float(c[k]) * float(weights[v]) / float(total * 255);
                }
        };
        if (!(h[0] >> 14 & 1)) { // no texture
            ramp({1}, [&](uint32_t, uint32_t light) { return colours.at(light >> 2); });
            continue;
        }
        const int w = 32 << (h[0] & 7), high = 32 << (h[0] >> 3 & 7);
        const bool mirror_x = h[0] >> 8 & 1, mirror_y = h[0] >> 9 & 1, clear = h[0] >> 13 & 1;
        const bool wrap_x = h[0] >> 6 & 1, wrap_y = h[0] >> 7 & 1;
        float low[2] = {1e9f, 1e9f}, top[2] = {-1e9f, -1e9f};
        for (auto &f : out.faces) {
            if (f.tile != t) continue;
            const int period[2] = {mirror_x ? 2 * w : w, mirror_y ? 2 * high : high};
            for (int k = 0; k < 2; ++k) {
                const auto [least, most] = std::minmax({f.uv[0][k], f.uv[1][k], f.uv[2][k], f.uv[3][k]});
                const float shift = std::floor(least / period[k]) * period[k];
                for (auto &uv : f.uv) uv[k] -= shift;
                low[k] = std::min(low[k], least - shift), top[k] = std::max(top[k], most - shift);
            }
        }
        const int x0 = int(std::floor(low[0])), y0 = int(std::floor(low[1]));
        const int x1 = std::max(x0 + 1, int(std::ceil(top[0]))), y1 = std::max(y0 + 1, int(std::ceil(top[1])));
        tile.w = x1 - x0 + 2, tile.h = y1 - y0 + 2;
        if (tile.w > 1024 || tile.h > 1024) return {};
        for (auto &f : out.faces)
            if (f.tile == t)
                for (auto &uv : f.uv) uv[0] += float(1 - x0), uv[1] += float(1 - y0);
        const uint32_t *sheet = h[2] & 0x1000 ? mem.tex1 : mem.tex0;
        const uint32_t sheet_x = 32 * (h[2] & 0x3f), sheet_y = 32 * (h[2] >> 6 & 0x1f);
        const auto fold = [](int v, int size, bool mirror) {
            const int inside = v & (size - 1);
            return uint32_t(mirror && (v & size) ? size - 1 - inside : inside);
        };
        std::array<uint32_t, 16> table{};
        for (uint32_t v = 0; v < 16; ++v) {
            const auto c = colours.texel(v, 255);
            table[v] = c[0] | c[1] << 8 | c[2] << 16 | (clear && v == 15 ? 0u : 0xff000000u);
        }
        std::array<uint32_t, 16> weights{};
        tile.pixels.resize(size_t(tile.w) * tile.h);
        for (int y = 0; y < tile.h; ++y)
            for (int x = 0; x < tile.w; ++x) {
                int u = x0 + x - 1, v = y0 + y - 1;
                if (!wrap_x) u = std::clamp(u, x0, x1 - 1); // the margin of a texture that does not repeat
                if (!wrap_y) v = std::clamp(v, y0, y1 - 1);
                const uint32_t value = texel(sheet, sheet_x + fold(u, w, mirror_x), sheet_y + fold(v, high, mirror_y));
                tile.pixels[size_t(y) * tile.w + x] = table[value];
                if (!(clear && value == 15)) ++weights[value];
            }
        if (weights == std::array<uint32_t, 16>{}) weights[0] = 1;
        ramp(weights, [&](uint32_t v, uint32_t light) { return colours.texel(v, light); });
    }
    return out;
}

// ---- Kept in the player's folder, beside the settings

inline constexpr char car_file_mark[8] = {'D', 'R', 'C', 'A', 'R', '0', '0', '1'};

inline bool save_car_model(const std::string &path, const CarModel &m) {
    std::ofstream f(path, std::ios::binary);
    const auto put = [&](const void *p, size_t n) { f.write(static_cast<const char *>(p), std::streamsize(n)); };
    const uint32_t counts[] = {uint32_t(m.faces.size()), uint32_t(m.tiles.size())};
    put(car_file_mark, sizeof car_file_mark), put(counts, sizeof counts), put(m.parts, sizeof m.parts);
    put(m.faces.data(), m.faces.size() * sizeof(CarModel::Face));
    for (const auto &t : m.tiles) {
        const int32_t size[] = {t.w, t.h, int32_t(t.pixels.size())};
        put(size, sizeof size), put(t.ramp, sizeof t.ramp), put(t.pixels.data(), t.pixels.size() * 4);
    }
    put(car_file_mark, sizeof car_file_mark); // whole
    return bool(f.flush());
}

inline CarModel load_car_model(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    const auto get = [&](void *p, size_t n) { return bool(f.read(static_cast<char *>(p), std::streamsize(n))); };
    const auto marked = [&] { char mark[8]; return get(mark, sizeof mark) && !std::memcmp(mark, car_file_mark, sizeof mark); };
    CarModel m;
    uint32_t counts[2];
    if (!f || !marked() || !get(counts, sizeof counts) || !counts[0] || counts[0] > 4096 || !counts[1] || counts[1] > 255 || !get(m.parts, sizeof m.parts)) return {};
    m.faces.resize(counts[0]), m.tiles.resize(counts[1]);
    if (!get(m.faces.data(), m.faces.size() * sizeof(CarModel::Face))) return {};
    for (const auto &p : m.parts)
        if (p.first < 0 || p.count < 0 || p.first > int32_t(counts[0]) || p.count > int32_t(counts[0]) - p.first) return {};
    for (const auto &face : m.faces) {
        if (face.tile >= counts[1]) return {};
        for (const int32_t other : face.beside) if (other < -1 || other >= int32_t(counts[0])) return {};
    }
    for (auto &t : m.tiles) {
        int32_t size[3];
        if (!get(size, sizeof size) || size[0] < 0 || size[0] > 1024 || size[1] < 0 || size[1] > 1024 || (size[2] && size[2] != size[0] * size[1]) || !get(t.ramp, sizeof t.ramp)) return {};
        t.w = size[0], t.h = size[1];
        t.pixels.resize(size_t(size[2]));
        if (!t.pixels.empty() && !get(t.pixels.data(), t.pixels.size() * 4)) return {};
    }
    return marked() ? m : CarModel{};
}

} // namespace app
