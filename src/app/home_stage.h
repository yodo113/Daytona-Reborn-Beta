// The scene at the right of the home when the game's own races are not there:
// the two cars of its gearbox screen, or the chosen circuit in relief. Drawn
// with ImGui triangles, farthest first: no shader, so the same on every
// system. Both come from the player's own data: car_model.h, course_map.h.
#pragma once

#include "app/arcade_style.h"
#include "app/car_model.h"
#include "app/course_map.h"
#include "app/i18n.h"

#include <array>
#include <map>

namespace app::stage {

struct Vec {
    float x = 0, y = 0, z = 0;
    Vec operator+(Vec b) const { return {x + b.x, y + b.y, z + b.z}; }
    Vec operator-(Vec b) const { return {x - b.x, y - b.y, z - b.z}; }
    Vec operator*(float f) const { return {x * f, y * f, z * f}; }
};
inline float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline Vec unit(Vec v) { const float l = std::sqrt(dot(v, v)); return l > 0 ? v * (1 / l) : v; }

inline ImU32 mix(ImU32 a, ImU32 b, float t) {
    ImU32 out = 0;
    for (int k = 0; k < 32; k += 8) out |= ImU32(std::lround((a >> k & 255) * (1 - t) + (b >> k & 255) * t)) << k;
    return out;
}

// Turned by `yaw`, seen from `far` away and `pitch` above, at `scale` pixels
// per unit at the centre.
struct Camera {
    ImVec2 centre;
    float scale, cy, sy, cp, sp, far;
    Camera(ImVec2 c, float s, float yaw, float pitch, float distance)
        : centre(c), scale(s), cy(std::cos(yaw)), sy(std::sin(yaw)), cp(std::cos(pitch)), sp(std::sin(pitch)), far(distance) {}
    Vec turn(Vec v) const { // x right, y up, z away
        const float x = v.x * cy + v.z * sy, z = v.z * cy - v.x * sy;
        return {x, v.y * cp + z * sp, z * cp - v.y * sp};
    }
    ImVec2 at(Vec t) const { // of a turned point
        const float k = scale * far / std::max(far * 0.1f, far + t.z);
        return {centre.x + t.x * k, centre.y - t.y * k};
    }
};

inline void triangle(ImDrawList *d, const ImVec2 *p, const ImU32 *c) {
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    d->PrimReserve(3, 3);
    for (int k = 0; k < 3; ++k) {
        d->PrimWriteIdx(ImDrawIdx(d->_VtxCurrentIdx));
        d->PrimWriteVtx(p[k], uv, c[k]);
    }
}

// ---- The two cars of the automatic / manual screen

class Cars {
    CarModel model_;
    std::vector<ImFontAtlasRectId> ids_;
    std::vector<ImFontAtlasRect> rects_;

    // The textures, in the atlas the menus already draw with: again if the
    // fonts were loaded anew.
    bool ready() {
        auto *atlas = ImGui::GetIO().Fonts;
        ids_.resize(model_.tiles.size(), ImFontAtlasRectId_Invalid), rects_.resize(ids_.size());
        ImFontAtlasRect r;
        for (size_t i = 0; i < ids_.size(); ++i) {
            const auto &t = model_.tiles[i];
            if (t.pixels.empty() || (ids_[i] != ImFontAtlasRectId_Invalid && atlas->GetCustomRect(ids_[i], &r))) continue;
            ids_[i] = atlas->AddCustomRect(t.w, t.h, &r);
            if (ids_[i] == ImFontAtlasRectId_Invalid || atlas->TexData->BytesPerPixel != 4) return false;
            for (int y = 0; y < t.h; ++y) std::memcpy(atlas->TexData->GetPixelsAt(r.x, r.y + y), &t.pixels[size_t(y) * t.w], size_t(t.w) * 4);
        }
        for (size_t i = 0; i < ids_.size(); ++i) // once all are in: adding one may move the others
            if (!model_.tiles[i].pixels.empty()) atlas->GetCustomRect(ids_[i], &rects_[i]);
        return true;
    }

public:
    void set(CarModel model) {
        if (ImGui::GetCurrentContext())
            for (const auto id : ids_)
                if (id != ImFontAtlasRectId_Invalid && ImGui::GetIO().Fonts->GetCustomRect(id, nullptr)) ImGui::GetIO().Fonts->RemoveCustomRect(id);
        ids_.clear(), rects_.clear();
        model_ = std::move(model);
    }
    explicit operator bool() const { return bool(model_); }

    // One of them, `turn` round, its middle at `x` as the game places it:
    // `focal` pixels per unit one unit away from the eye, at `eye`.
    void draw(ImDrawList *d, ImVec2 eye, float focal, bool manual, float x, float turn, Vec light) {
        if (!model_ || !ready()) return;
        struct Corner { Vec at; float u, v; };
        struct Shown { const CarModel::Face *f; Corner c[4]; uint32_t depth; float luma; bool front; };
        static thread_local std::vector<Shown> shown;
        static thread_local std::vector<uint32_t> order;
        shown.clear(), order.clear();
        const float co = std::cos(turn), si = std::sin(turn);
        const auto turned = [&](Vec v) { return Vec{v.x * co - v.z * si, v.y, v.x * si + v.z * co}; };
        float kept = 0; // the depth a face takes from the one before
        const auto part = [&](int which, const Vec *wheel) {
            const auto p = model_.parts[which];
            const size_t base = shown.size();
            for (int i = p.first; i < p.first + p.count; ++i) {
                const auto &f = model_.faces[i];
                const auto placed = [&](const float *v) { return wheel ? Vec{v[0], -v[2], v[1]} : Vec{v[0], v[1], v[2]}; }; // a wheel lies flat in the ROM
                Shown s{&f, {}, 0, 0, false};
                float least = 1e9f, most = -1e9f;
                for (int k = 0; k < 4; ++k) {
                    const Vec v = turned(wheel ? placed(f.p[k]) + *wheel : placed(f.p[k])) + Vec{x, -1.8f, 7.5f};
                    s.c[k] = {v, f.uv[k][0], f.uv[k][1]};
                    least = std::min(least, v.z), most = std::max(most, v.z);
                }
                kept = f.sorted == 1 ? least : f.sorted == 2 ? most : f.sorted == 3 ? 1e10f : f.sorted == 4 ? (least + most)*.5f : kept;
                s.depth = (std::bit_cast<uint32_t>(std::max(kept, 0.f)) + 0x400) >> 11; // as fine as the game sorts
                const Vec n = turned(placed(f.n));
                const float facing = dot(n, s.c[2].at), lit = dot(n, light);
                s.front = facing >= 0 || f.both_sides;
                const auto &m = car_shading;
                float shine = std::max(0.f, 2 * lit * n.z - light.z);
                for (int k = 0; k < m.powers; ++k) shine *= shine;
                s.luma = std::clamp((lit * facing < 0 ? 0 : std::abs(lit)) * m.diffuse + m.ambient + shine * m.scale, 0.f, 255.f);
                if (s.front && f.shown) order.push_back(uint32_t(shown.size()));
                shown.push_back(s);
            }
            return base;
        };
        std::array<std::pair<size_t, int>, 7> starts;
        int count = 0;
        const auto add = [&](int which, const Vec *wheel = nullptr) { starts[count++] = {part(which, wheel), which}; };
        add(manual ? CarModel::BodyManual : CarModel::BodyAutomatic);
        add(CarModel::Windows);
        add(manual ? CarModel::SecondManual : CarModel::SecondAutomatic);
        for (const float z : {1.412f, -1.400f})
            for (const float side : {-1.f, 1.f}) {
                const Vec at{side * .525f, .32f, z};
                add(side < 0 ? CarModel::WheelLeft : CarModel::WheelRight, &at);
            }
        std::stable_sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return shown[a].depth > shown[b].depth; });
        const auto screen = [&](Vec v) { const float k = focal / std::max(.1f, v.z); return ImVec2{eye.x + v.x * k, eye.y - v.y * k}; };
        for (const uint32_t i : order) {
            const Shown &s = shown[i];
            const auto &tile = model_.tiles[s.f->tile];
            const bool plain = tile.pixels.empty();
            const float at = s.luma / 16;
            const int step = std::min(15, int(at));
            float color[3], tone[3];
            for (int k = 0; k < 3; ++k) {
                color[k] = tile.ramp[step][k] + (tile.ramp[step + 1][k] - tile.ramp[step][k]) * std::min(1.f, at - step);
                tone[k] = plain ? color[k] : tile.ramp[16][k] > 0 ? std::min(1.f, color[k] / tile.ramp[16][k]) : 1.f;
            }
            const ImU32 ink = arcade::tint(ImGui::ColorConvertFloat4ToU32({tone[0], tone[1], tone[2], 1}));
            const ImU32 edge = arcade::tint(ImGui::ColorConvertFloat4ToU32({color[0], color[1], color[2], 1}));
            ImVec2 p[4];
            for (int k = 0; k < 4; ++k) p[k] = screen(s.c[k].at);
            // Its outline first, softened: the faces have hard edges.
            size_t base = 0;
            for (int k = 0; k < count; ++k) if (starts[k].first <= i) base = starts[k].first - model_.parts[starts[k].second].first;
            for (int k = 0; k < 4; ++k) {
                const int other = s.f->beside[k];
                if (other >= 0 && (&model_.faces[other] == s.f || (shown[base + other].front && shown[base + other].f->shown))) continue;
                if (plain) {
                    d->AddLine(p[k], p[(k + 1) & 3], edge, 1.4f);
                    continue;
                }
                // In the texture's own colours there, not its mean: a number's
                // yellow does not run along the sill.
                const Corner &from = s.c[k], &to = s.c[(k + 1) & 3];
                const int pieces = std::clamp(int(std::hypot(to.u - from.u, to.v - from.v) / 4) + 1, 1, 12);
                for (int j = 0; j < pieces; ++j) {
                    const float t0 = float(j) / float(pieces), t1 = float(j + 1) / float(pieces), t = (t0 + t1) / 2;
                    const int tx = std::clamp(int(from.u + (to.u - from.u) * t), 0, tile.w - 1), ty = std::clamp(int(from.v + (to.v - from.v) * t), 0, tile.h - 1);
                    const uint32_t texel = tile.pixels[size_t(ty) * tile.w + tx];
                    if (!(texel >> 24)) continue;
                    const auto level = [&](int c) { return float(texel >> 8 * c & 255) / 255.f * tone[c]; };
                    const auto point = [&](float w) { return screen(from.at * (1 - w) + to.at * w); };
                    d->AddLine(point(t0), point(t1), arcade::tint(ImGui::ColorConvertFloat4ToU32({level(0), level(1), level(2), 1})), 1.4f);
                }
            }
            // Large faces in pieces, so that their texture keeps its perspective.
            const auto reach = [&](int a, int b) { return std::hypot(p[a].x - p[b].x, p[a].y - p[b].y); };
            const int across = plain ? 1 : std::clamp(int(std::max(reach(0, 1), reach(3, 2)) / 48) + 1, 1, 6);
            const int along = plain ? 1 : std::clamp(int(std::max(reach(1, 2), reach(0, 3)) / 48) + 1, 1, 6);
            const ImVec2 white = ImGui::GetFontTexUvWhitePixel(), one = ImGui::GetIO().Fonts->TexUvScale;
            const auto &r = rects_[s.f->tile];
            d->PrimReserve(6 * across * along, (across + 1) * (along + 1));
            const unsigned from = d->_VtxCurrentIdx;
            for (int y = 0; y < along; ++y)
                for (int x0 = 0; x0 < across; ++x0) {
                    const unsigned q = from + unsigned(y * (across + 1) + x0), under = q + unsigned(across + 1);
                    for (const unsigned v : {q, q + 1, under + 1, q, under + 1, under}) d->PrimWriteIdx(ImDrawIdx(v));
                }
            for (int y = 0; y <= along; ++y)
                for (int x0 = 0; x0 <= across; ++x0) {
                    const float a = float(x0) / float(across), b = float(y) / float(along);
                    const float w[] = {(1 - a) * (1 - b), a * (1 - b), a * b, (1 - a) * b};
                    Vec v;
                    float tu = 0, tv = 0;
                    for (int k = 0; k < 4; ++k) v = v + s.c[k].at * w[k], tu += s.c[k].u * w[k], tv += s.c[k].v * w[k];
                    d->PrimWriteVtx(screen(v), plain ? white : ImVec2{(float(r.x) + tu) * one.x, (float(r.y) + tv) * one.y}, ink);
                }
        }
    }
};

// Both side by side, turning together, the chosen one in the light, on the
// two colours and the chequered floor of the game's own screen. `slide`: 0
// automatic to 1 manual, where the yellow plate is.
inline void draw_cars(ImDrawList *d, ImVec2 a, ImVec2 b, Cars &cars, bool manual, float slide, double time, float s, ImFont *font) {
    using namespace arcade;
    const float w = b.x - a.x, h = b.y - a.y, half = w / 2, x = a.x + half, plate = 88 * s, top = 40 * s + plate;
    if (half < 40 || h < 2 * top) return;
    const ImU32 colors[] = {IM_COL32(4, 44, 236, 255), IM_COL32(236, 24, 12, 255)};
    d->PushClipRect(a, b, true);
    d->AddRectFilled(a, {x, b.y}, tint(colors[0]));
    d->AddRectFilled({x, a.y}, b, tint(colors[1]));
    const float tooth = 26 * s; // where they meet
    for (float y = a.y; y < b.y; y += tooth)
        d->AddTriangleFilled({x - 1, y}, {x + tooth / 2, y + tooth / 2}, {x - 1, y + tooth}, tint(colors[0])),
        d->AddLine({x, y}, {x + tooth / 2, y + tooth / 2}, tint(kWhite), 3 * s), d->AddLine({x + tooth / 2, y + tooth / 2}, {x, y + tooth}, tint(kWhite), 3 * s);
    const float square = 22 * s, floor = h * .22f;
    float y = b.y - floor;
    for (int row = 0; y < b.y; ++row) { // rows that grow towards the reader
        const float high = std::max(2.f, floor * .028f * float(1 << row / 2));
        for (int k = row & 1; float(k) * square < w; k += 2)
            d->AddRectFilled({a.x + float(k) * square, y}, {std::min(b.x, a.x + float(k + 1) * square), std::min(b.y, y + high)}, tint(kInk));
        y += high;
    }
    const float turn = float(std::fmod(time * 57.524 * 2 * 3.14159265358979 / 512, 2 * 3.14159265358979));
    const float focal = std::min(half / .78f, (h - top) / .40f), plate_w = std::min(half - 48 * s, 460 * s);
    const float slid = a.x + half * (.5f + slide);
    d->AddRectFilled({slid - plate_w / 2 - 12 * s, a.y + 18 * s}, {slid + plate_w / 2 + 12 * s, a.y + 42 * s + plate}, tint(kYellow), 26 * s);
    for (const bool side : {false, true}) {
        const float middle = a.x + half * (side ? 1.5f : .5f);
        d->PushClipRect({side ? x : a.x, a.y}, {side ? b.x : x, b.y}, true);
        cars.draw(d, {middle, a.y + top + (h - top) * .5f - .205f * focal}, focal, side, 0, turn, side == manual ? Vec{-.5f, -.8f, .9f} : Vec{0, 0, .2f});
        d->PopClipRect();
        key(d, {middle - plate_w / 2, a.y + 30 * s}, {middle + plate_w / 2, a.y + 30 * s + plate}, side ? kRedPaint : kBluePaint, 20 * s, 8 * s, 3 * s, false, false);
        label(d, font, 48 * s, middle, a.y + 26 * s + plate / 2, tint(kWhite), side ? TX("Manuelle") : TX("Automatique"), plate_w - 40 * s, true);
    }
    d->PopClipRect();
}

// ---- The circuit

// `dark`: 0 by day to 1 at night, with stars and the lamps lit along the road.
inline void draw_course(ImDrawList *d, ImVec2 a, ImVec2 b, const CourseMap &map, double time, float s, float dark = 0) {
    using namespace arcade;
    const auto lit = [dark](ImU32 day, ImU32 night) { return mix(day, night, dark); };
    const float w = b.x - a.x, h = b.y - a.y;
    if (!map || w < 40 || h < 40) return;
    Vec lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    for (const auto &p : map.line) {
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
    }
    const Vec mid = (lo + hi) * .5f, size = hi - lo;
    const float extent = std::max({size.x, size.z, 1.f});
    // The relief is stretched so that it shows, up to 2.6 times; the road is
    // wider than it is where a long circuit would make it a thread.
    const float lift = std::clamp(.17f * extent / std::max(size.y, .01f), 1.f, 2.6f) / extent;
    const float half = std::max(map.width / extent, .030f) * .5f, ground = -.035f;
    const size_t step = std::max<size_t>(1, map.line.size() / 360), n = map.line.size() / step;
    std::vector<Vec> road(n), left(n), right(n);
    for (size_t i = 0; i < n; ++i) {
        const auto &p = map.line[i * step];
        road[i] = {(p.x - mid.x) / extent, (p.y - lo.y) * lift, (p.z - mid.z) / extent};
    }
    for (size_t i = 0; i < n; ++i) {
        const Vec along = road[(i + 1) % n] - road[(i + n - 1) % n];
        const Vec across = unit(Vec{-along.z, 0, along.x}) * half;
        left[i] = road[i] + across, right[i] = road[i] - across;
    }
    const float gx = size.x / extent * .5f + .09f, gz = size.z / extent * .5f + .09f;
    const Vec corners[] = {{-gx, ground, -gz}, {-gx, ground, gz}, {gx, ground, gz}, {gx, ground, -gz}};
    // It sways about the way the race's own map is turned, as large as fits
    // all through.
    constexpr float sway = .30f;
    const float yaw = sway * float(std::sin(time * .4)), pitch = .78f, far = 2.6f;
    float wide = .01f, top = .01f, bottom = .01f;
    for (const float turn : {-sway, -sway / 2, 0.f, sway / 2, sway}) {
        const Camera probe({0, 0}, 1, turn, pitch, far);
        const auto fit = [&](Vec p) {
            const ImVec2 q = probe.at(probe.turn(p));
            wide = std::max(wide, std::abs(q.x)), top = std::max(top, -q.y), bottom = std::max(bottom, q.y);
        };
        for (const Vec &p : road) fit(p + Vec{0, half, 0});
        for (const Vec &p : corners) fit(p);
    }
    const float scale = std::min(w * .5f / wide, h / (top + bottom));
    const Camera camera({(a.x + b.x) / 2, a.y + (h - (top + bottom) * scale) / 2 + top * scale}, scale, yaw, pitch, far);
    const auto shown = [&](Vec p) { return camera.at(camera.turn(p)); };

    // The ground: a grid, and the road's shadow on it.
    if (dark > 0) {
        const ImVec2 lo = d->GetClipRectMin(), hi = d->GetClipRectMax();
        d->AddRectFilled(lo, hi, tint(mix(IM_COL32(4, 10, 44, 0), IM_COL32(4, 10, 44, 225), dark)));
        for (unsigned k = 0, seed = 7; k < 90; ++k) { // the same sky every time
            const auto next = [&seed] { seed = seed * 1103515245u + 12345u; return float(seed >> 16 & 0x7fff) / 32767.f; };
            const float x = next(), y = next(), size = next();
            const float blink = .65f + .35f * float(std::sin(time * (1 + size) + k));
            d->AddCircleFilled({lo.x + x * (hi.x - lo.x), lo.y + y * (hi.y - lo.y)}, (1.2f + 2.2f * size) * s, tint(mix(IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 230), dark * blink)));
        }
    }
    d->PushClipRect(a, b, true);
    d->AddQuadFilled(shown({-gx, ground, -gz}), shown({-gx, ground, gz}), shown({gx, ground, gz}), shown({gx, ground, -gz}), tint(lit(IM_COL32(24, 142, 74, 255), IM_COL32(8, 46, 54, 255))));
    for (int i = 0; i < 10; i += 2) { // mown in stripes
        const float x0 = -gx + 2 * gx * i / 10, x1 = -gx + 2 * gx * (i + 1) / 10;
        d->AddQuadFilled(shown({x0, ground, -gz}), shown({x0, ground, gz}), shown({x1, ground, gz}), shown({x1, ground, -gz}), tint(lit(IM_COL32(38, 160, 86, 255), IM_COL32(12, 56, 62, 255))));
    }
    ImVec2 rim[4];
    std::transform(std::begin(corners), std::end(corners), rim, shown);
    d->AddPolyline(rim, 4, tint(lit(kWhite, IM_COL32(120, 160, 230, 255))), ImDrawFlags_Closed, 4 * s);

    struct Piece { size_t i; float depth; };
    std::vector<Piece> pieces(n);
    for (size_t i = 0; i < n; ++i) pieces[i] = {i, camera.turn((road[i] + road[(i + 1) % n]) * .5f).z};
    std::sort(pieces.begin(), pieces.end(), [](const Piece &x, const Piece &y) { return x.depth > y.depth; });
    const auto drawing = d->Flags;
    d->Flags &= ~ImDrawListFlags_AntiAliasedFill; // no seams between the pieces
    const auto quad = [&](Vec p, Vec q, Vec r, Vec t, ImU32 color) { d->AddQuadFilled(shown(p), shown(q), shown(r), shown(t), tint(color)); };
    const auto down = [&](Vec v) { return Vec{v.x, ground, v.z}; };
    for (size_t i = 0; i < n; ++i) { // its shadow
        const size_t j = (i + 1) % n;
        const Vec o{.012f, 0, -.012f};
        quad(down(left[i]) + o, down(left[j]) + o, down(right[j]) + o, down(right[i]) + o, lit(IM_COL32(6, 84, 44, 255), IM_COL32(3, 24, 32, 255)));
    }
    // One lap of a car, with a trail behind it.
    const float lap = float(std::fmod(time / 16., 1.)) * n;
    const auto behind = [&](size_t i) { const float back = std::fmod(lap - float(i) + n, float(n)); return std::clamp(1.f - back / (n * .16f), 0.f, 1.f); };
    for (const Piece &piece : pieces) {
        const size_t i = piece.i, j = (i + 1) % n;
        // the bank that carries it, on the reader's side
        for (const auto *edge : {&left, &right}) {
            const Vec p = (*edge)[i], q = (*edge)[j], out = p - road[i];
            if (camera.turn(out).z * camera.cp - 0.f > 0 && camera.turn({out.x, 0, out.z}).z > 0) continue;
            if (p.y - ground < .001f && q.y - ground < .001f) continue;
            const float high = std::clamp((p.y - ground) / .17f, 0.f, 1.f);
            quad(p, q, down(q), down(p), lit(mix(IM_COL32(150, 98, 52, 255), IM_COL32(208, 152, 88, 255), high), mix(IM_COL32(44, 40, 66, 255), IM_COL32(74, 64, 92, 255), high)));
        }
        const Vec up{0, .002f, 0};
        const auto part = [&](size_t k, float t) { return left[k] + (right[k] - left[k]) * t + up; };
        const bool stripe = i * 120 / n & 1;
        const ImU32 kerb = lit(stripe ? kRed : kWhite, stripe ? IM_COL32(168, 34, 44, 255) : IM_COL32(170, 184, 220, 255));
        quad(part(i, 0), part(j, 0), part(j, .14f), part(i, .14f), kerb);
        quad(part(i, .86f), part(j, .86f), part(j, 1), part(i, 1), kerb);
        quad(part(i, .14f), part(j, .14f), part(j, .86f), part(i, .86f), mix(lit(IM_COL32(74, 78, 92, 255), IM_COL32(40, 44, 66, 255)), kYellow, behind(i) * .9f));
    }
    if (dark > 0) { // the lamps along the road
        const size_t gap = std::max<size_t>(1, n / 26);
        for (const Piece &piece : pieces) {
            if (piece.i % gap) continue;
            const ImVec2 foot = shown(left[piece.i]), head = shown(left[piece.i] + Vec{0, .045f, 0});
            d->AddLine(foot, head, tint(mix(IM_COL32(150, 165, 205, 0), IM_COL32(150, 165, 205, 255), dark)), 2.5f * s);
            for (int ring = 7; ring > 0; --ring)
                d->AddCircleFilled(head, (3 + 3.2f * ring) * s, tint(mix(IM_COL32(255, 214, 120, 0), IM_COL32(255, 214, 120, 20), dark)));
            d->AddCircleFilled(head, 4.5f * s, tint(mix(IM_COL32(255, 246, 214, 0), IM_COL32(255, 246, 214, 255), dark)));
        }
    }
    d->Flags = drawing;
    const size_t i = size_t(lap) % n, j = (i + 1) % n;
    const ImVec2 at = shown(road[i] + (road[j] - road[i]) * (lap - std::floor(lap)) + Vec{0, .012f, 0});
    d->AddCircleFilled({at.x, at.y + 3 * s}, 17 * s, tint(IM_COL32(0, 0, 0, 110)));
    d->AddCircleFilled(at, 17 * s, tint(kWhite));
    d->AddCircleFilled(at, 12 * s, tint(kRed));
    d->PopClipRect();
}

} // namespace app::stage
