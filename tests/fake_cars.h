// Two invented cars, laid out as the game keeps its own: boxes with a
// chequered texture. For the tests, which never see the player's data.
#pragma once
#include "app/car_model.h"

struct FakeCars {
    std::vector<uint8_t> polygons = std::vector<uint8_t>(0x800000), textures = std::vector<uint8_t>(0x800000);
    std::vector<uint8_t> main_data = std::vector<uint8_t>(0x800000), palette = std::vector<uint8_t>(0x4000), xlat = std::vector<uint8_t>(0xc000), luma = std::vector<uint8_t>(0x20000);
    std::vector<uint32_t> tex0 = std::vector<uint32_t>(0x80000), tex1 = std::vector<uint32_t>(0x80000);

    template <class T> static void put(std::vector<uint8_t> &to, size_t at, T v) { std::memcpy(to.data() + at, &v, sizeof v); }
    rt::VideoMem mem() const { return {palette.data(), xlat.data(), luma.data(), tex0.data(), tex1.data()}; }

    app::CarSource source() const { return {polygons, textures, main_data}; }

    // Quads each on its own, by a hidden link before it; the count is made up
    // with copies of the last.
    void object(const app::car_detail::Object &o, std::vector<std::array<std::array<float, 3>, 4>> quads, std::array<float, 3> middle, uint16_t colour) {
        const bool windows = !o.shape;
        auto &shape = windows ? main_data : polygons;
        uint32_t at = windows ? app::car_detail::window_shape : (o.shape & 0x1fffff) * 4, uv = o.points * 2, head = o.headers * 2;
        const auto word = [&](auto v) { put(shape, at, v), at += 4; };
        const auto point = [&](const std::array<float, 3> &p) { for (float v : p) word(v); };
        const auto material = [&] {
            if (windows) return;
            const uint16_t h[] = {uint16_t(0x4000 | 1 | 1 << 3 | 0xc0), 0, 0x1000, uint16_t(colour << 6)};
            for (uint16_t v : h) put(textures, head, v), head += 2;
            for (int k = 0; k < 4; ++k) put(textures, uv, uint16_t(k & 2 ? 512 : 0)), put(textures, uv + 2, uint16_t(k == 1 || k == 2 ? 512 : 0)), uv += 4;
        };
        point(quads[0][1]), point(quads[0][0]);
        for (int i = 0; i < o.count; ++i) {
            const auto &q = quads[std::min<size_t>((i + 1) / 2, quads.size() - 1)];
            const bool link = i & 1; // goes to where the next quad starts
            std::array<float, 3> n, to[2] = {q[2], q[3]};
            if (link) to[0] = q[1], to[1] = q[0];
            float a[3], b[3], length = 0, out = 0;
            for (int k = 0; k < 3; ++k) a[k] = q[1][k] - q[0][k], b[k] = q[3][k] - q[0][k];
            for (int k = 0; k < 3; ++k) n[k] = a[(k + 1) % 3] * b[(k + 2) % 3] - a[(k + 2) % 3] * b[(k + 1) % 3], length += n[k] * n[k];
            for (int k = 0; k < 3; ++k) out += n[k] * (q[0][k] + q[2][k] - 2 * middle[k]);
            for (float &v : n) v /= (out > 0 ? -1 : 1) * std::sqrt(length); // into the car
            word(uint32_t(1 | (link ? 0 : 2 << 8) | 2 << 10 | 1 << 12));
            point(n), point(to[0]), point(to[1]);
            material();
        }
    }
    static std::vector<std::array<std::array<float, 3>, 4>> box(std::array<float, 3> a, std::array<float, 3> b) {
        std::vector<std::array<std::array<float, 3>, 4>> out;
        for (int axis = 0; axis < 3; ++axis)
            for (const float at : {a[axis], b[axis]}) {
                const int u = (axis + 1) % 3, v = (axis + 2) % 3;
                std::array<float, 3> p[4];
                for (int k = 0; k < 4; ++k) p[k][axis] = at, p[k][u] = k == 1 || k == 2 ? b[u] : a[u], p[k][v] = k & 2 ? b[v] : a[v];
                out.push_back({p[0], p[1], p[2], p[3]});
            }
        return out;
    }
    FakeCars() {
        for (uint32_t c = 0; c < 4; ++c) put(palette, (c + 0x1000) * 2, std::array<uint16_t, 4>{0x7c00 | 8 << 5, 31 | 28 << 5, 6 | 6 << 5 | 6 << 10, 20 | 20 << 5 | 24 << 10}[c]);
        for (uint32_t k = 0; k < 3; ++k)
            for (uint32_t v = 0; v < 32; ++v)
                for (uint32_t l = 0; l < 64; ++l) put(xlat, 2 * (0x2000 * k + (v << 8) + l), uint16_t(64 + 191 * v * l / (31 * 63)));
        for (uint32_t t = 0; t < 128; ++t) luma[t * 4] = uint8_t(24 + t / 3);
        for (uint32_t y = 0; y < 64; ++y) // 8 by 8 squares, light and dark
            for (uint32_t x = 0; x < 64; x += 4) tex1[(y / 2 * 512 + x / 2) >> 1] = (x / 8 + y / 8) & 1 ? 0xeeeeeeee : 0x22222222;
        using namespace app;
        const auto body = [&](int part, uint16_t colour) {
            auto q = box({-.86f, .2f, -2.4f}, {.86f, .8f, 2.4f});
            object(car_detail::objects[part], q, {0, .5f, 0}, colour);
        };
        body(CarModel::BodyAutomatic, 0), body(CarModel::BodyManual, 1);
        object(car_detail::objects[CarModel::SecondAutomatic], box({-.8f, .85f, -2.4f}, {.8f, .95f, -2.1f}), {0, .9f, -2.25f}, 3);
        object(car_detail::objects[CarModel::SecondManual], box({-.8f, .85f, -2.4f}, {.8f, .95f, -2.1f}), {0, .9f, -2.25f}, 3);
        object(car_detail::objects[CarModel::Windows], box({-.6f, .8f, -1.2f}, {.6f, 1.27f, .6f}), {0, 1, -.3f}, 0);
        for (const int part : {CarModel::WheelLeft, CarModel::WheelRight}) object(car_detail::objects[part], box({-.4f, -.32f, -.32f}, {.4f, .32f, .32f}), {0, 0, 0}, 2);
        put(palette, ((0x4680 >> 6) + 0x1000) * 2, uint16_t(14 | 18 << 5 | 24 << 10));
        for (uint32_t y = 0; y < 64; ++y) // the windows' own piece of the sheet
            for (uint32_t x = 0; x < 64; ++x) {
                const uint32_t sx = (32 * (0x1b98 & 0x3f) + x) & 2047, sy = (32 * (0x1b98 >> 6 & 0x1f) + y) & 1023, fx = sx >= 1024 ? sx - 1024 : sx, fy = sx >= 1024 ? sy ^ 1024 : sy;
                const uint32_t at = fy / 2 * 512 + fx / 2, shift = (at & 1 ? 16 : 0) + (fy & 1 ? 0 : 8) + (fx & 1 ? 0 : 4);
                auto &w = tex1[at >> 1 & 0x7ffff];
                w = (w & ~(15u << shift)) | (y / 5 & 15) << shift;
            }
    }
};
