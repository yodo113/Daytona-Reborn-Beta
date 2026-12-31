// Point batching must preserve the original three scalar rasterizer writes.
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <random>
#include <stdexcept>
#include <vector>
#define private public
#include "runtime/geo.h"
#undef private
#include "../src/runtime/geo.cpp"
#include "../src/compat/bit_cast.h"
namespace {
bool same_poly(const rt::GeoPoly &a, const rt::GeoPoly &b) {
    if (a.z != b.z || a.luma != b.luma || a.texlod != b.texlod || a.window != b.window ||
        a.reverse != b.reverse || a.num_vertices != b.num_vertices) return false;
    for (unsigned i = 0; i < 4; ++i)
        if (a.texheader[i] != b.texheader[i] || a.viewport[i] != b.viewport[i]) return false;
    for (unsigned i = 0; i < 2; ++i) if (a.center[i] != b.center[i]) return false;
    for (unsigned i = 0; i < a.num_vertices; ++i) {
        if (compat::bit_cast<uint32_t>(a.v[i].x) != compat::bit_cast<uint32_t>(b.v[i].x) ||
            compat::bit_cast<uint32_t>(a.v[i].y) != compat::bit_cast<uint32_t>(b.v[i].y)) return false;
        for (unsigned j = 0; j < 3; ++j)
            if (compat::bit_cast<uint32_t>(a.v[i].p[j]) != compat::bit_cast<uint32_t>(b.v[i].p[j])) return false;
    }
    return true;
}
void reset(rt::Geo &geo, unsigned trial, unsigned index, bool triangle) {
    const uint16_t *texture = geo.raster_.texture_rom;
    const uint32_t texture_mask = geo.raster_.texture_rom_mask;
    geo.raster_ = {};
    auto &r = geo.raster_;
    r.texture_rom = texture;
    r.texture_rom_mask = texture_mask;
    r.master_z_clip = 0xff;
    r.cur_command = 1;
    r.command_index = index;
    r.command_buffer[0] = trial % 64;
    r.command_buffer[1] = (trial * 7) % 64;
    r.command_buffer[8] = 0x20600u | (triangle ? 2u : 1u);
    r.command_buffer[9] = (trial & 255u) << 15;
    r.command_buffer[10] = 0x3f8000;
    auto point = [&](unsigned at, float x, float y) {
        r.command_buffer[at] = compat::bit_cast<uint32_t>(x) >> 8;
        r.command_buffer[at + 1] = compat::bit_cast<uint32_t>(y) >> 8;
        r.command_buffer[at + 2] = compat::bit_cast<uint32_t>(10.0f) >> 8;
    };
    point(2, -20.0f, -20.0f); point(5, -20.0f, 20.0f);
    point(11, 20.0f, -20.0f); point(14, 20.0f, 20.0f);
    for (auto &planes : r.clip_plane) {
        planes[0].normal = {1, 0, {2, 0, 0}};
        planes[1].normal = {-1, 0, {2, 0, 0}};
        planes[2].normal = {0, 1, {2, 0, 0}};
        planes[3].normal = {0, -1, {2, 0, 0}};
    }
    geo.polys.clear(); geo.pushed.clear(); geo.record_pushes = (trial & 8) != 0;
}
bool windshield_reflection_follows_unique_glass(rt::Geo &geo) {
    rt::Geo::ReferencePrimitive reflected;
    reflected.oba = 4;
    reflected.command = 1;
    reflected.mode = 1;
    reflected.focus_x = reflected.focus_y = 1;
    reflected.matrix = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 10};
    reflected.attributes = (1u << 17) | (1u << 10) | (3u << 8);
    reflected.master_z_clip = 0xff;
    reflected.z_adjust = 0x3f800000;
    reflected.geometry.texture_header = {0x4409, 0, 7064, 0};
    reflected.geometry.vertex_count = 3;
    reflected.fallback_vertices[0] = {0, 0, {10, 0, 0}, 0, 0, 0};
    reflected.fallback_vertices[1] = {1, 0, {10, 0, 0}, 1, 0, 0};
    reflected.fallback_vertices[2] = {0, 1, {10, 0, 0}, 0, 1, 0};

    auto glass = reflected;
    glass.rom = true;
    glass.command = 3;
    glass.mobile_key.part = 0x7d94;
    glass.geometry.texture_header = {};

    std::array<std::array<float, 12>, 4> poses;
    poses.fill(reflected.matrix);
    poses[2][9] = 3;
    poses[2][11] = 12;
    std::vector<rt::GeoPoly> polys;
    geo.reference_primitives_ = {reflected, glass};
    geo.bind_windshield_reflection();
    geo.replay_instance_reference(polys, true, poses);
    if (polys.size() != 2 || polys[0].object_command != 1 ||
        polys[0].v[0].x != 3 || polys[0].v[0].pz != 12 || polys[0].z != polys[1].z)
        return false;

    geo.replay_instance_reference(polys, true);
    if (polys.size() != 2 || polys[0].v[0].x != 0 || polys[0].v[0].pz != 10)
        return false;
    const auto native = polys[0];

    auto another_reflection = reflected;
    another_reflection.command = 2;
    auto another_glass = glass;
    another_glass.command = 4;
    auto different_window = glass;
    different_window.window = 1;
    for (auto group : {std::vector{reflected, glass, another_reflection},
                       std::vector{reflected, glass, another_glass},
                       std::vector{reflected, different_window}}) {
        geo.reference_primitives_ = std::move(group);
        geo.bind_windshield_reflection();
        geo.replay_instance_reference(polys, true, poses);
        if (polys.empty() || !same_poly(polys[0], native))
            return false;
    }
    return true;
}
bool course_contact() {
    rt::GeoPoly road{};
    road.object_oba = 0xbe0010u;
    road.num_vertices = 3;
    road.object_focus_x = 200;
    road.object_focus_y = 300;
    // Partial bank y = x/4. One corner has no road, so only fit the pivot.
    road.v[0].x = -600; road.v[0].y = -225; road.v[0].p[0] = 8;
    road.v[1].x =  600; road.v[1].y =  225; road.v[1].p[0] = 8;
    road.v[2].x =    0; road.v[2].y =    0; road.v[2].p[0] = 14;
    auto body = road;
    body.object_oba = 0x880004;
    body.mobile_key = {0x8808, 0x505480, 7};
    body.object_matrix[0] = body.object_matrix[4] = body.object_matrix[8] = 1;
    body.object_matrix[9] = 1;
    body.object_matrix[10] = .75f;
    body.object_matrix[11] = 10;
    std::array scene{body, road, body, body, body, body, body, body, body, body};
    scene[2].mobile_key.part = 0x882c;
    scene[3].mobile_key.part = 0x898c;
    scene[4].mobile_key.generation = 6;
    scene[5].mobile_key.slot = 0;
    scene[6].mobile_key.slot += 0x300;
    scene[6].object_matrix[10] = 2.f;
    scene[7].mobile_key.slot += 0x600;
    scene[7].object_matrix[4] = 0.f;
    scene[8].mobile_key.slot += 0x900;
    scene[8].object_matrix[9] = 16;
    scene[9].object_oba = rt::Geo::course_outline;
    scene[9].mobile_key = {};
    std::array casters{body};
    rt::Geo::set_scenery_course(2);
    rt::finish_course_scene(scene, casters);
    if (scene[0].object_matrix[10] != .75f || scene[9].local_solid_palette) return false;
    rt::Geo::set_scenery_course(4);
    rt::finish_course_scene(scene, casters);
    rt::Geo::set_scenery_course(-1);
    for (auto p : {&scene[0], &scene[2], &scene[3], &casters[0]}) {
        if (std::abs(p->object_matrix[10] - .268f) > .0001f ||
            std::abs(p->v[2].y + 144.6f) > .001f || p->v[2].p[0] != 14) return false;
    }
    for (int i : {1,4,5,6,7,8,9}) if (scene[i].v[2].y != 0) return false;
    if (!scene[9].local_solid_palette) return false;

    // A continuous bank y = .1*x around both axles. The model must
    // rotate rigidly while its pivot, wheels and caster share one pose.
    road.v[0].x = -2400; road.v[0].y = -360;
    road.v[1].x =  2400; road.v[1].y =  360;
    body.object_matrix[10] = .3f;
    body.v[0].x = 60;  body.v[0].y = 90; body.v[0].p[0] = 10.f;
    body.v[1].x = 340; body.v[1].y = 90; body.v[1].p[0] = 10.f;
    std::array bank{body, road, body};
    bank[2].mobile_key.part = 0x882c;
    casters[0] = body;
    rt::Geo::set_scenery_course(4);
    rt::finish_course_scene(bank, casters);
    rt::Geo::set_scenery_course(-1);
    for (auto p : {&bank[0], &bank[2], &casters[0]}) {
        const auto m = p->object_matrix;
        if (std::abs(m[10]-.103f) > .0001f || std::abs(m[1]/m[0]-.1f) > .0001f) return false;
        const auto &a = p->v[0], &b = p->v[1];
        if (std::abs(std::hypot((a.x-b.x)/200, (a.y-b.y)/300)-1.4f) > .0001f) return false;
        for (auto v : {a,b})
            if (std::abs(v.y/300 - .1f*v.x/200 - .003f) > .0001f) return false;
    }
    // A reflection must inherit the exact bank and height of a unique
    // chassis. No nearest-car fallback, no new temporal identifier.
    for (int track=3; track<8; ++track) for (bool mid : {false,true})
    for (bool dark : {false,true}) for (bool first : {false,true}) {
        auto shell = body;
        shell.mobile_key.part = mid ? 0x8c00u : 0x8808u;
        auto glint = shell;
        glint.object_oba = mid ? 0x10au : 0x91u;
        glint.mobile_key = {};
        glint.texheader[0] = dark ? 0x47c9 : 0x4409;
        glint.texheader[2] = dark ? 0x0c0c : 0x1b98;
        glint.texheader[3] = dark ? 0x4680 : 0;
        auto second = shell;
        second.mobile_key.slot += 0x300;
        std::array cars{shell,glint,road,glint,glint,glint,glint,glint};
        cars[3].window = 2;
        cars[4].object_oba = 4;
        cars[5].object_matrix[9] += .01f;
        cars[6].texheader[2] = 0;
        cars[7].object_focus_y += 1.f;
        if (first) std::swap(cars[0],cars[1]);
        std::array ambiguous{shell,second,road,glint};
        rt::Geo::set_scenery_course(track);
        rt::finish_course_scene(cars, {});
        rt::finish_course_scene(ambiguous, {});
        rt::Geo::set_scenery_course(-1);
        const auto &glass = cars[first ? 0 : 1];
        if (glass.mobile_key.part || std::abs(glass.object_matrix[10]-.103f) > .0001f ||
            !std::equal(cars[0].object_matrix,cars[0].object_matrix+12,cars[1].object_matrix)) return false;
        for(int k=0;k<3;++k)
            if (cars[0].v[k].y != cars[1].v[k].y || cars[0].v[k].x != cars[1].v[k].x ||
                cars[0].v[k].p[0] != cars[1].v[k].p[0]) return false;
        for (int i : {3,4,5,6,7}) if (cars[i].object_matrix[10] != .3f) return false;
        if (ambiguous[3].object_matrix[10] != .3f) return false;
    }
    // A narrow elevated strip crosses the middle of the car. Only the
    // lower road covers the full footprint. Reordering faces must not pop
    // the chassis up onto the strip. A car above both layers stays airborne.
    for (auto &v : road.v) v.y = 0;
    auto strip = road;
    strip.v[0].x = 150; strip.v[1].x = 250; strip.v[2].x = 200;
    for (auto &v : strip.v) v.y = 150;
    for (bool reverse : {false,true}) {
        body.object_matrix[10] = .56f;
        auto high = body;
        high.mobile_key.slot += 0x300;
        high.object_matrix[10] = 1.6f;
        std::array layered{body, road, strip, high};
        if (reverse) std::swap(layered[1],layered[2]);
        rt::Geo::set_scenery_course(4);
        rt::finish_course_scene(layered, {});
        rt::Geo::set_scenery_course(-1);
        if (std::abs(layered[0].object_matrix[10]-.003f) > .0001f ||
            layered[3].object_matrix[10] != 1.6f) return false;
    }
    return true;
}
} // namespace

int main() {
    if (!course_contact()) {
        std::fprintf(stderr, "imported traffic lost its road or affected another vehicle\n");
        return 1;
    }
    std::vector<uint8_t> polygons(128), textures(128);
    for (unsigned i = 0; i < textures.size(); ++i) textures[i] = uint8_t(i * 7);
    std::array<uint32_t, 0x8000> buffer{};
    auto scalar = std::make_unique<rt::Geo>(polygons, textures, buffer.data());
    auto batch = std::make_unique<rt::Geo>(polygons, textures, buffer.data());
    // A mobile key does not move a verified overlay, or shadow a car using
    // the same key. An unverified ROM address keeps the scenery transform.
    const rt::BackgroundTransform camera{
        1, 0, 0, 0, 1, 0, 0, 0, 1, 2, 0, 0,
    };
    const rt::BackgroundTransform overlay_pose{
        .02, 0, 0, 0, .02, 0, 0, 0, .02, 0, 0, 1.5,
    };
    const rt::MobileKey key{1, 2, 3};
    const rt::Geo::SceneObject hud{{{0x8d5da4u, 0, 0}, overlay_pose}, key};
    auto scenery = hud;
    scenery.key = {};
    scenery.geometry.geometry[0] = 0x00800000u;
    auto car = scenery;
    car.key = key;
    car.geometry.model_view = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 10};
    auto out_of_envelope = hud;
    out_of_envelope.key = {};
    out_of_envelope.geometry.model_view[0] = .031;
    batch->previous_scene_ = {hud, car};
    car.geometry.model_view[9] = 3.0;
    batch->current_scene_ = {hud, scenery, car, out_of_envelope};
    batch->previous_stamp_ = rt::SnapshotStamp{1, 100, false, 1};
    batch->current_stamp_ = rt::SnapshotStamp{2, 200, false, 1};
    batch->background_motion_ = rt::BackgroundMotion{camera, 1, 1, 0};
    if (!batch->present_pose_scene(150, 0) ||
        batch->sampled_matrices_[0][9] != 0.0f ||
        batch->sampled_matrices_[1][9] != -1.0f ||
        batch->sampled_matrices_[2][9] != 1.5f ||
        batch->sampled_matrices_[3][9] != -1.0f) {
        std::fprintf(stderr, "camera-space overlay leaked into world motion or mobile matching\n");
        return 1;
    }

    // The extra layout reuses the marker meshes but supplies its own outline.
    auto &outline = batch->current_scene_[0];
    outline.geometry.geometry[0] = 0xb8f0d9u;
    outline.key = {};
    outline.geometry.model_view[11] = 0.00009;
    for (int layout = 3; layout <= 7; ++layout) {
        rt::Geo::set_scenery_course(layout);
        if (rt::Geo::hud_object(0xb8f0d9u) != rt::Geo::HudObject::Map ||
            !batch->present_pose_scene(150, 0) || batch->sampled_matrices_[0][9] != 0.0f) {
            std::fprintf(stderr, "imported outline followed the camera on layout %d\n", layout);
            return 1;
        }
    }
    rt::Geo::set_scenery_course(-1);
    if (rt::Geo::hud_overlay_address(0xb8f0d9u)) return 1;
    // Linked cabinets select a different set of markers for each car colour.
    // A half-step camera translation must leave the entire widget in place.
    const uint32_t linked[][3] = {
        {0x8d60cd, 0x8d6685, 0x8d607c}, // solo Canyon, leader, P and Condition blip
        {0xb8d875, 0xb8d8c6, 0xb8e2e3}, {0xb8d969, 0xb8d9d8, 0xb8e371},
        {0xb8da99, 0xb8db4e, 0xb8e41d}, {0xb8dc55, 0xb8dcce, 0xb8e50f},
        {0xb8dd99, 0xb8de12, 0xb8e5c5}, {0xb8dedd, 0xb8df7e, 0xb8e67b},
        {0xb8e071, 0xb8e0c2, 0xb8e759}, {0xb8e165, 0xb8e224, 0xb8e7e7}
    };
    for (const auto &colour : linked) {
        for (unsigned k = 0; k < 3; ++k) {
            outline.geometry.geometry[0] = colour[k];
            const auto type = k == 2 ? rt::Geo::HudObject::Condition : rt::Geo::HudObject::Map;
            if (rt::Geo::hud_object(colour[k]) != type ||
                !batch->present_pose_scene(150, 0) || batch->sampled_matrices_[0][9] != 0.0f ||
                batch->sampled_matrices_[1][9] != -1.0f) {
                std::fprintf(stderr, "linked HUD marker %x failed camera separation\n", colour[k]);
                return 1;
            }
        }
    }
    if (rt::Geo::hud_overlay_address(0xb8d876u)) return 1;
    outline = hud;

    // A reused full mobile key does not establish that the mesh is unchanged.
    batch->current_scene_[2].geometry.geometry[0] ^= 1;
    if (!batch->present_pose_scene(150, 0)) {
        std::fprintf(stderr, "expected the scene to retain its valid background\n");
        return 1;
    }
    if (batch->sampled_matrices_[2][9] != float(car.geometry.model_view[9])) {
        std::fprintf(stderr, "changed mobile mesh borrowed an earlier pose (expected %g, got %g)\n",
                     car.geometry.model_view[9], double(batch->sampled_matrices_[2][9]));
        return 1;
    }
    batch->current_scene_[2] = car;

    auto mobile_identity = std::make_unique<rt::MobileIdentity>();
    batch->set_mobile_identity(mobile_identity.get());
    batch->enable_pose_presentation();
    batch->set_tick(2);
    auto static_hud = hud;
    static_hud.key = {};
    batch->previous_scene_ = {static_hud};
    batch->current_scene_ = {static_hud};
    for (uint32_t i = 0; i < 3; ++i) {
        rt::Geo::SceneObject track{
            {{0x00800010u + i, 0, 0}, {1, 0, 0, 0, 1, 0, 0, 0, 1, double(i), 0, 10}}, {},
        };
        batch->previous_scene_.push_back(track);
        track.geometry.model_view[9] += 2.0;
        batch->current_scene_.push_back(track);
    }
    batch->background_motion_.reset();
    batch->stamp_pose_scene({2, 200, false, 1});
    if (!batch->background_motion_ || batch->background_motion_->transform != camera ||
        batch->background_motion_->support != 3 || batch->background_motion_->common_objects != 3) {
        std::fprintf(stderr, "camera-space overlay participated in camera fitting\n");
        return 1;
    }
    if (!batch->present_pose_scene(150, 0)) {
        std::fprintf(stderr, "continuous camera motion did not produce an interpolated pose\n");
        return 1;
    }

    auto translated = batch->current_scene_;
    for (auto &object : translated) {
        if (object.geometry.geometry[0] != 0x8d5da4u)
            object.geometry.model_view[9] += 11;
    }
    batch->previous_scene_ = batch->current_scene_;
    batch->current_scene_.swap(translated);
    batch->previous_stamp_ = batch->current_stamp_;
    batch->background_motion_.reset();
    batch->set_tick(3);
    batch->stamp_pose_scene({3, 300, false, 1});
    if (batch->background_motion_ || batch->present_pose_scene(250, 0)) {
        std::fprintf(stderr, "a large camera translation produced an interpolated pose\n");
        return 1;
    }

    batch->current_scene_ = {static_hud};
    for (uint32_t i = 0; i < 3; ++i) {
        batch->current_scene_.push_back({
            {{0x00800010u + i, 0, 0}, {0, 1, 0, -1, 0, 0, 0, 0, 1, 0, double(i) + 2, 10}}, {},
        });
    }
    batch->previous_stamp_ = rt::SnapshotStamp{2, 200, false, 1};
    batch->background_motion_.reset();
    batch->set_tick(3);
    batch->stamp_pose_scene({3, 300, false, 1});
    if (batch->background_motion_ || batch->present_pose_scene(250, 0)) {
        std::fprintf(stderr, "a 90-degree camera cut produced an interpolated pose\n");
        return 1;
    }
    constexpr unsigned cases = 6000;
    unsigned kept = 0;
    const unsigned slots[] = {0, 1, 2, 5, 11, 14};
    for (unsigned trial = 0; trial < cases; ++trial) {
        const unsigned index = slots[trial % std::size(slots)];
        const bool triangle = (trial / std::size(slots)) % 2 != 0 && index != 14;
        reset(*scalar, trial, index, triangle); reset(*batch, trial, index, triangle);
        rt::GeoVertex point{float(1 + trial % 40), float(int(trial % 51) - 25), {10, 0, 0}};
        if (trial % 17 == 0) { // Window command: force the generic fallback.
            scalar->raster_.cur_command = batch->raster_.cur_command = 3;
            scalar->raster_.command_index = batch->raster_.command_index = 3;
        }
        scalar->model2_3d_push(&scalar->raster_, compat::bit_cast<uint32_t>(point.x) >> 8);
        scalar->model2_3d_push(&scalar->raster_, compat::bit_cast<uint32_t>(point.y) >> 8);
        scalar->model2_3d_push(&scalar->raster_, compat::bit_cast<uint32_t>(point.p[0]) >> 8);
        batch->model2_3d_push_point(&batch->raster_, point);
        const auto &a = scalar->raster_, &b = batch->raster_;
        bool same = a.cur_command == b.cur_command && a.command_index == b.command_index &&
                    a.poly_list_index == b.poly_list_index && a.min_z == b.min_z && a.max_z == b.max_z &&
                    compat::bit_cast<uint32_t>(a.polygon_z) == compat::bit_cast<uint32_t>(b.polygon_z) &&
                    std::memcmp(a.command_buffer, b.command_buffer, sizeof(a.command_buffer)) == 0 &&
                    scalar->pushed == batch->pushed && scalar->polys.size() == batch->polys.size();
        for (size_t i = 0; same && i < scalar->polys.size(); ++i) same = same_poly(scalar->polys[i], batch->polys[i]);
        if (!same) { std::fprintf(stderr, "geometry point stream differs at case %u\n", trial); return 1; }
        kept += unsigned(scalar->polys.size());
    }
    if (!kept) return 1;
    if (!windshield_reflection_follows_unique_glass(*batch)) {
        std::fprintf(stderr, "windshield reflection pose or fallback differs\n");
        return 1;
    }
    std::printf("geometry point batches: %u scalar-equivalent states, %u kept polygons passed\n", cases, kept);
}
