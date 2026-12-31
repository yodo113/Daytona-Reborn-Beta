#include "runtime/camera_lineage.h"
// license:BSD-3-Clause
// copyright-holders:R. Belmont, Olivier Galibert, ElSemi, Angelo Salese
//
// The Model 2 board as native runtime (see m2_board.h). Register semantics
// follow MAME's src/mame/sega/model2.cpp at
// dddd73680656e355bb2b5beecab1167c9f07bf81 (BSD-3-Clause; notice above kept):
// irq_request_r/irq_ack_w/irq_enable_w/irq_update, timers_w, videoctl_r/w,
// render_mode_r/w, tgpid_r, the model2o memory map. The I/O board's mailbox
// protocol was read from the game's own traffic (see IoBoard). See
// THIRD_PARTY.md.

#include "runtime/m2_board.h"
#include "runtime/cherry_layout.h"
#include "runtime/scene_cache.h"
#include "runtime/msc2_frame_context.h"
#include "runtime/msc2_layer_memory.h"
#include "runtime/msc2_material_memory.h"
#include "runtime/msc2_priority.h"
#include "runtime/rom_import.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <span>
#include <string>

namespace rt {

// ---------------------------------------------------------------------------
// I/O board

void IoBoard::write(uint32_t index, uint8_t v) {
    index &= 0x7ff;
    ram_[index] = v;
    if (index == 0x11 && drive_commands.size() < kMaxDrive) drive_commands.push_back(v); // to the drive board
    if (index != 0x20) return;
    switch (v) {
    case 1: // latch inputs
        ram_[0] = inputs.steer;
        ram_[1] = inputs.accel;
        ram_[2] = inputs.brake;
        for (int i = 3; i < 8; i++) ram_[size_t(i)] = 0xff; // unused ADC channels
        ram_[8] = inputs.in0;
        ram_[9] = inputs.in1;
        ram_[10] = inputs.in2;
        ram_[0x21] = 0x40; // board status the game checks at boot
        ram_[0x20] = 0;
        break;
    case 2: // store settings
        std::memcpy(eeprom.data(), &ram_[0x100], eeprom.size());
        eeprom_dirty = true;
        ram_[0x20] = 0;
        break;
    case 3: // load settings
        std::memcpy(&ram_[0x100], eeprom.data(), eeprom.size());
        ram_[0x20] = 0;
        break;
    default: break;
    }
}

// ---------------------------------------------------------------------------
// Board

#ifdef M2_DC_MEMORY
// The Dreamcast: no texture RAM vectors (the frontend's, in video RAM), a
// two-level page table, ROM through img_.rom.
M2Board::M2Board(Images images)
    : img_(std::move(images)), ram_(0x20000), work_(0x100000), cpuctl_(0x1000), backup_(0x4000, 0xff), tile_(0x10000),
      chr_(0x80000), palette_(0x4000), xlat_(0xc000), luma_(0x20000), comm_(0x4000),
      chunks_(size_t(1) << 12), tgp_(img_.copro_tables, *img_.rom) {
    if (!img_.rom || !img_.texture_ram) throw Fatal("M2_DC_MEMORY: no ROM source or texture RAM");
    img_.copro_tables = {}; // the TGP board keeps its own copy (as words)
    map_rom(0x00000000, 0x001fffff, RomRegion::Program, 0);
    map(0x00200000, 0x0021ffff, Ram, ram_.data());
    map_rom(0x00220000, 0x0023ffff, RomRegion::Program, 0x20000);
#else
M2Board::M2Board(Images images)
    : img_(std::move(images)), ram_(0x20000), work_(0x100000), cpuctl_(0x1000), backup_(0x4000, 0xff), tile_(0x10000),
      chr_(0x80000), palette_(0x4000), xlat_(0xc000), tex0_(0x200000), tex1_(0x200000), luma_(0x20000), fb_a_(0x80000),
      fb_b_(0x80000), comm_(0x4000), pages_(size_t(1) << (32 - kPageBits)), tgp_(img_.copro_tables, img_.copro_data) {
    // model2o memory map (MAME model2_base_mem, model2_tgp_mem, model2o_mem)
    map(0x00000000, 0x001fffff, Rom, img_.program.data());
    map(0x00200000, 0x0021ffff, Ram, ram_.data());
    map(0x00220000, 0x0023ffff, Rom, img_.program.data() + 0x20000);
#endif
    map(0x00500000, 0x005fffff, Ram, work_.data());
    map(0x00800000, 0x00807fff, Dev, nullptr, 0, false);
    map(0x00880000, 0x00887fff, Dev, nullptr, 0, false);
    map(0x00900000, 0x0091ffff, Dev, nullptr, 0x60000, true); // buffer RAM (TgpBoard)
    map(0x00980000, 0x00980fff, Dev, nullptr, 0, false);
    map(0x00e00000, 0x00e00fff, Ram, cpuctl_.data(), 0, false);
    map(0x00e80000, 0x00e80fff, Dev, nullptr, 0, false);
    map(0x00f00000, 0x00f00fff, Dev, nullptr, 0, false);
    map(0x01000000, 0x0100ffff, Ram, tile_.data(), 0x110000);
    map(0x01040000, 0x01040fff, Dev, nullptr, 0x100000, false);
    map(0x01060000, 0x01060fff, Dev, nullptr, 0x100000, false);
    map(0x01080000, 0x010fffff, Ram, chr_.data(), 0x100000);
    map(0x01800000, 0x01803fff, Ram, palette_.data());
    map(0x01810000, 0x0181bfff, Ram, xlat_.data());
    map(0x0181c000, 0x0181cfff, Dev, nullptr, 0, false);
    map(0x01a00000, 0x01a03fff, Ram, comm_.data(), 0x10000);
    map(0x01a04000, 0x01a04fff, Dev, nullptr, 0x10000, false);
    map(0x01c00000, 0x01c00fff, Dev, nullptr, 0, false);
    map(0x01c80000, 0x01c80fff, Dev, nullptr, 0, false);
    map(0x01d00000, 0x01d03fff, Ram, backup_.data());
#ifdef M2_DC_MEMORY
    map_rom(0x02000000, 0x03ffffff, RomRegion::MainData, 0);
    map_rom(0x06000000, 0x06ffffff, RomRegion::MainData, 0x1000000);
#else
    map(0x02000000, 0x03ffffff, Rom, img_.main_data.data());
    map(0x06000000, 0x06ffffff, Rom, img_.main_data.data() + 0x1000000);
#endif
    map(0x10000000, 0x105fffff, Dev, nullptr, 0, false);
#ifdef M2_DC_MEMORY
    // Frame buffer RAM is optional: Daytona never writes it (0 of 256 pages
    // in 9,000 attract frames and a whole race); without it the range is
    // unmapped, reading 0 as the zeroed RAM would.
    if (img_.frame_buffer_ram) {
        map(0x11600000, 0x1167ffff, Ram, img_.frame_buffer_ram);
        map(0x11680000, 0x116fffff, Ram, img_.frame_buffer_ram + 0x80000);
    }
#else
    map(0x11600000, 0x1167ffff, Ram, fb_a_.data());
    map(0x11680000, 0x116fffff, Ram, fb_b_.data());
#endif
#ifdef M2_DC_MEMORY
    map(0x12000000, 0x121fffff, Tex, img_.texture_ram, 0x200000);
    map(0x12400000, 0x125fffff, Tex, img_.texture_ram + 0x200000, 0x200000);
#else
    map(0x12000000, 0x121fffff, Tex, tex0_.data(), 0x200000);
    map(0x12400000, 0x125fffff, Tex, tex1_.data(), 0x200000);
#endif
    map(0x12800000, 0x1281ffff, Ram, luma_.data());

#ifdef M2_DC_MEMORY
    geo_ = std::make_unique<Geo>(*img_.rom, tgp_.buffer_data());
#else
    geo_ = std::make_unique<Geo>(img_.polygons, img_.textures, tgp_.buffer_data());
#endif
#ifndef M2_MOBILE
    if (const char *replay = std::getenv("M2_INSTANCE_REFERENCE"); replay) {
        if (std::strcmp(replay, "poses") == 0)
            geo_->enable_instance_reference(true);
        else if (std::strcmp(replay, "1") == 0)
            geo_->enable_instance_reference();
    }
#endif
    geo_->set_write_provenance(tgp_.write_provenance());
    if (OverlayRoleProbe::capture_path() &&
        !geo_->overlay_role_probe().bind_program(M2_ROMSET, img_.program))
        throw std::runtime_error("scene role capture does not recognize the " M2_ROMSET " program image");
    const char *mobile_mode = std::getenv("M2_MOBILE_IDENTITY");
    const bool mobile_enabled = !mobile_mode || std::strcmp(mobile_mode, "0") != 0;
    const auto read_instruction = [this](uint32_t address) { return fetch(address); };
    const bool mobile_revision = std::strcmp(rom_set_name(), "daytona") == 0 &&
        mobile_identity_revision_matches(read_instruction);
    if (mobile_enabled && mobile_revision) {
        mobile_identity_ = tgp_.enable_mobile_identity(opponent_wheel_revision_matches(read_instruction));
        geo_->set_mobile_identity(mobile_identity_);
        if (const char *path = std::getenv("M2_MOBILE_KEY_TRACE"); path && *path) {
            mobile_key_trace_ = std::make_unique<CheckedTraceFile>(path);
            if (std::fputs("frame,command_word,part,slot,epoch\n", mobile_key_trace_->get()) < 0)
                throw std::runtime_error("mobile key trace header write failed");
            geo_->set_mobile_key_trace(mobile_key_trace_->get());
        }
    } else if (mobile_enabled) {
        std::fprintf(stderr, "daytona: mobile identity disabled: unsupported revision signature\n");
    }
    video_ = std::make_unique<Video>(tile_.data(), chr_.data());
    video_->enable_write_tracking();
    if (const char *path = std::getenv("M2_PORT_OBSERVATION_TRACE"); path && *path) {
        port_observation_file_ = std::make_unique<CheckedTraceFile>(path);
        port_observation_ = std::make_unique<PortObservationWriter>(port_observation_file_->get());
    }
    if (const char *path = std::getenv("M2_SCENE_TIMING_TRACE"); path && *path) {
        scene_timing_file_ = std::make_unique<CheckedTraceFile>(path);
        auto *file = scene_timing_file_->get();
        if (std::fputs("frame,elapsed_ns,input_polygons,instances,resident_meshes\n", file) < 0 ||
            std::fflush(file) != 0)
            throw std::runtime_error("scene timing trace header write failed");
    }

}

M2Board::~M2Board() = default;

#ifdef M2_DC_MEMORY
M2Board::Page M2Board::unmapped_;

M2Board::Page &M2Board::map_page(uint32_t addr) {
    auto &chunk = chunks_[addr >> 20];
    if (!chunk) chunk = std::make_unique<Page[]>(256);
    return chunk[(addr >> kPageBits) & 255];
}

void M2Board::map_rom(uint32_t start, uint32_t end, RomRegion region, uint32_t offset) {
    for (uint64_t a = start; a <= end; a += (1u << kPageBits)) {
        Page &p = map_page(uint32_t(a));
        p.kind = Rom;
        p.burst = true;
        p.base = nullptr;
        p.region = region;
        p.rom_offset = offset + uint32_t(a - start);
    }
}
#endif

void M2Board::map(uint32_t start, uint32_t end, Kind k, uint8_t *base, uint32_t mirror, bool burst) {
    for (uint32_t m = 0;; m = (m - mirror) & mirror) {
        for (uint64_t a = start; a <= end; a += (1u << kPageBits)) {
#ifdef M2_DC_MEMORY
            Page &p = map_page(uint32_t(a | m));
#else
            Page &p = pages_[uint32_t(a | m) >> kPageBits];
#endif
            p.kind = k;
            p.burst = burst;
            p.base = base ? base + (a - start) : nullptr;
        }
        if (((m - mirror) & mirror) == 0) break;
    }
}

void M2Board::attach(Cpu &cpu, Lockstep &ls) {
    cpu_ = &cpu;
    ls_ = &ls;
#ifdef M2_FAST_GEN
    cpu.work_ram = work_.data(); // plain RAM: nothing watches its writes (ram_written)
#endif
}

// --- interrupts (MAME irq_update) --------------------------------------------

void M2Board::irq_update() {
    const int8_t want[4] = {int8_t((intreq_ & 0x001) ? 1 : 0), int8_t((intreq_ & 0x002) ? 1 : 0),
                            int8_t((intreq_ & 0x3fc) ? 1 : 0), int8_t((intreq_ & 0xc00) ? 1 : 0)};
    for (int l = 0; l < 4; l++)
        if (want[l] != lines_[l]) {
            lines_[l] = want[l];
            cpu_->execute_set_input(l, want[l]);
            ls_->poke();
        }
}

void M2Board::load_canyon_fixed_scenery() {
    static const bool enabled = [] {
        const char *setting = std::getenv("M2_CANYON_FIXED_DXR");
        return std::strcmp(M2_ROMSET, "daytona") == 0 &&
               (!setting || std::strcmp(setting, "0") != 0);
    }();
    if (!enabled) return;

    // Revision A. The routine at 0x17a80 indexes this table with the 16x16
    // cells. Decode the complete table once, before the visible selection.
    const int course = Geo::scenery_course();
    const bool imported = course >= 3 && course <= 7;
    const bool active = imported ? Geo::imported_shadow_mesh : read_byte(0x501460) == 2;
    const uint32_t table = active ? read_dword(0x501420) : 0;
    if (table == fixed_scenery_table_) return;
    fixed_scenery_table_ = table;
    std::vector<Geo::SceneryObject> objects;
    // The converter puts the slot-zero cell lists at the end of DATA_FREE.
    // Never interpret an arcade cell, a transient pointer or a HUD list as
    // a converted caster. Use the same object triples as the native parser.
    const uint32_t first = imported ? 0x0265d120u : 0x0283fbb4u;
    const uint32_t end   = imported ? 0x02700000u : 0x0284f4ecu;
    if (table >= 0x02000000 && table <= 0x04000000 - 256 * 4 && !(table & 3)) {
        for (uint32_t cell = 0; cell < 256; ++cell) {
            uint32_t list = read_dword(table + 4 * cell);
            for (; list >= first && list <= end - 16 && !(list & 3); list += 16) {
                const uint32_t oba = read_dword(list);
                if (!oba) break;
                if (imported && (oba <= Geo::course_outline || oba >= 0xc00000u ||
                                 read_dword(list + 12) > 30000 || objects.size() >= 1024)) break;
                if ((oba & 0x01800000) == 0x00800000)
                    objects.push_back({oba, read_dword(list + 4), read_dword(list + 8)});
            }
        }
    }
    geo_->set_fixed_scenery(std::move(objects));
}

void M2Board::vblank_start() {
    // 60 Hz mode or an even frame: the geometrizer starts a new frame
    if ((videocontrol_ & 1) == 0 || (frame_ & 1) == 0) {
#ifdef M2_DC_SPEED
        // Draw mode: this frame's polygons are shown if it is drawn, or, in
        // 30 Hz mode (no parse next frame), if the next one is.
        if (frame_skip_) {
            const uint64_t n = uint64_t(frame_skip_ + 1);
            geo_->skip_objects = frame_ % n != 0 && ((videocontrol_ & 1) == 0 || (frame_ + 1) % n != 0);
        }
#endif
        geo_->zclip_w(zclip_);
        rt::m2trace::frame_begin(frame_);
        if (geo_->overlay_role_probe().active())
            geo_->overlay_role_probe().begin_parse(frame_);
        if (cherries::density()) cherries::board_tick(std::strcmp(M2_ROMSET, "daytona") == 0 && read_byte(0x501460) == 1, frame_);
        geo_->set_tick(frame_);
        load_canyon_fixed_scenery();
        geo_->parse(tgp_.geo_read_start());
        video_->frame_start();
    }
    if (intena_ & 1) {
        intreq_ |= 1;
        irq_update();
    }
    if (comm_board_) comm_board_->vblank(); // MAME check_vint_irq
}

void M2Board::set_link(LinkTransport *transport, bool framesync) {
    if (!transport) {
        comm_board_.reset();
        return;
    }
    comm_board_ = std::make_unique<CommBoard>(comm_.data());
    comm_board_->set_transport(transport);
    comm_board_->set_framesync(framesync);
}

void M2Board::set_cabinet(NetCabinet *cabinet) {
    comm_board_ = cabinet ? std::make_unique<CommBoard>(comm_.data()) : nullptr;
    if (cabinet) comm_board_->set_cabinet(cabinet);
}

void M2Board::set_wide_margin(int pixels) {
    geo_->set_wide_margin(pixels);
    video_->set_wide_margin(pixels);
    scenery_.width = video_->width();
}

std::optional<M2Board::DrawnScene> M2Board::copy_drawn_scene() const {
    if (!last_drawn_context_ || last_drawn_context_->frame != frame_ - 1) return std::nullopt;
    return DrawnScene{*last_drawn_context_, scene_cache_->copy_binary()};
}

VideoMem M2Board::video_mem() const {
    VideoMem m;
    m.palram = palette_.data();
    m.colorxlat = xlat_.data();
    m.lumaram = luma_.data();
#ifdef M2_DC_MEMORY
    m.tex0 = reinterpret_cast<const uint32_t *>(img_.texture_ram);
    m.tex1 = reinterpret_cast<const uint32_t *>(img_.texture_ram + 0x200000);
#else
    m.tex0 = reinterpret_cast<const uint32_t *>(tex0_.data());
    m.tex1 = reinterpret_cast<const uint32_t *>(tex1_.data());
#endif
    m.tex_generation = tex_generation_;
    return m;
}

void M2Board::vblank_end() {
    if (port_observation_ && !port_observation_->flush())
        throw std::runtime_error("port observation trace flush failed");

    if (frame_skip_ && frame_ % uint64_t(frame_skip_ + 1) != 0) { // draw mode: keep the last picture
        rt::m2trace::frame_end();
        ++frame_;
        return;
    }
    const VideoMem m = video_mem();
    const msc2::FrameContext draw_context{frame_, video_->width(), Video::H,
        video_->crtc_x(), video_->crtc_y(), video_->render_x(), video_->render_y()};
    // Diagnostic: M2_FRAME_POLY_TRACE=FILE with M2_FRAME_POLY_AT=N logs every
    // polygon of frame N as drawn (both the emitting path and the replayed
    // scene): object, renderer, texture words 2 and 3, window, vertex count
    // and the projected centre (sum x / sum z, sum y / sum z).
    if (const char *path = std::getenv("M2_FRAME_POLY_TRACE"); path && *path) {
        static const uint64_t at = [] {
            const char *v = std::getenv("M2_FRAME_POLY_AT");
            return v ? std::strtoull(v, nullptr, 10) : ~0ull;
        }();
        if (frame_ == at) {
            if (std::FILE *f = std::fopen(path, "w")) {
                for (const auto &p : geo_->polys) {
                    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f, sz = 0;
                    for (int i = 0; i < p.num_vertices; i++) {
                        const float z = p.v[i].p[0];
                        sz += z;
                        if (z <= 0) continue;
                        x0 = std::min(x0, p.v[i].x / z); x1 = std::max(x1, p.v[i].x / z);
                        y0 = std::min(y0, p.v[i].y / z); y1 = std::max(y1, p.v[i].y / z);
                    }
                    std::fprintf(f, "%x,%d,%04x,%04x,%u,%u,%.1f,%.1f,%.1f,%.1f,%.2f\n", p.object_oba, (p.texheader[0] >> 13) & 3,
                                 p.texheader[2], p.texheader[3], unsigned(p.window), unsigned(p.num_vertices),
                                 x0, x1, y0, y1, sz / float(p.num_vertices ? p.num_vertices : 1));
                }
                std::fclose(f);
            }
        }
    }
    rt::m2trace::dump_mesh_frame(geo_->polys, frame_);
    if (!scene_cache_) scene_cache_ = std::make_unique<SceneCache>();
    auto &scene_cache = *scene_cache_;
    const char *cache_log = std::getenv("M2_SCENE_CACHE_LOG");
    if (scene_timing_file_) {
        const auto start = std::chrono::steady_clock::now();
        scene_cache.frame(geo_->polys, frame_, cache_log);
        const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - start).count();
        auto *file = scene_timing_file_->get();
        if (std::fprintf(file, "%llu,%lld,%zu,%u,%zu\n",
                         static_cast<unsigned long long>(frame_),
                         static_cast<long long>(elapsed), geo_->polys.size(),
                         scene_cache.last_instances(), scene_cache.unique_meshes()) < 0 ||
            std::fflush(file) != 0)
            throw std::runtime_error("scene timing trace row write failed");
    } else {
        scene_cache.frame(geo_->polys, frame_, cache_log);
    }
    if (const char *render = std::getenv("M2_SCENE_RENDER")) {
        const char *want = std::getenv("M2_SCENE_RENDER_FRAME");
        const uint64_t target = want ? std::strtoull(want, nullptr, 10) : 5999;
        if (!scene_rendered_ && frame_ == target) { scene_cache.render_ppm(render); scene_rendered_ = true; }
    }
    std::optional<CheckedTraceFile> layers;
    if (const char *dump = std::getenv("M2_SCENE_EXPORT"); dump && *dump) {
        const char *want = std::getenv("M2_SCENE_EXPORT_FRAME");
        const uint64_t target = want ? std::strtoull(want, nullptr, 10) : 5999;
        if (!scene_exported_ && frame_ == target) {
            const char *context_path = std::getenv("M2_SCENE_EXPORT_CONTEXT");
            const char *material_path = std::getenv("M2_SCENE_EXPORT_MATERIAL");
            const char *layers_path = std::getenv("M2_SCENE_EXPORT_LAYERS");
            const char *priority_path = std::getenv("M2_SCENE_EXPORT_PRIORITY");
            const char *role_path = OverlayRoleProbe::capture_path();
            if (role_path && (!context_path || !*context_path || !material_path || !*material_path ||
                              !layers_path || !*layers_path || !priority_path || !*priority_path))
                throw std::runtime_error("scene roles require context, material, layers and reference priority");
            if (layers_path && *layers_path && (video_->width() != Video::W || video_->external_3d()))
                throw std::runtime_error("scene layer capture requires the 496x384 software renderer");
            // The opt-in export rebuilds a temporary scene for this tick.
            // Mutable polygon RAM never enters the normal resident cache.
            std::unique_ptr<SceneCache> expanded;
            if (priority_path && *priority_path) {
                expanded = std::make_unique<SceneCache>();
                expanded->frame(geo_->polys, frame_, nullptr, true);
            }
            const auto &export_scene = expanded ? *expanded : scene_cache;
            std::vector<uint8_t> roles;
            if (role_path) {
                roles.reserve(export_scene.instances().size());
                const auto &overlay = geo_->overlay_role_probe();
                for (const auto &instance : export_scene.instances())
                    roles.push_back(overlay.overlay(frame_, instance.command) ? 1 : 0);

                // The supported programs issue one draw at each of the three minimap call sites.
                const auto count = std::count(roles.begin(), roles.end(), uint8_t{1});
                if (count != 3)
                    throw std::runtime_error("scene role capture at frame " + std::to_string(frame_) +
                                             " expected 3 minimap roles, found " + std::to_string(count));
            }

            std::optional<CheckedTraceFile> context;
            std::optional<CheckedTraceFile> material, priority;
            if (context_path && *context_path) context.emplace(context_path);
            if (material_path && *material_path) material.emplace(material_path);
            if (layers_path && *layers_path) layers.emplace(layers_path);
            if (priority_path && *priority_path) priority.emplace(priority_path);

            msc2::SnapshotFingerprint fingerprint;
            const bool exclusive = context || material || layers || priority;
            if (!export_scene.export_binary(dump, exclusive, (material || layers || priority) ? &fingerprint : nullptr) && exclusive)
                throw std::runtime_error("scene snapshot exclusive create failed");
            if (priority) {
                const auto header = msc2::encode_companion_header(msc2::priority_magic, frame_, fingerprint);
                if (std::fwrite(header.data(), 1, header.size(), priority->get()) != header.size()) {
                    priority->close();
                    throw std::runtime_error("reference priority header write failed");
                }
                export_scene.export_reference_priority(priority->get());
                if (!priority->close()) throw std::runtime_error("reference priority close failed");
            }
            if (context) {
                msc2::write_context(context->get(), draw_context);
                if (!context->close()) throw std::runtime_error("scene context close failed");
            }
            if (material) {
                const auto header = msc2::encode_material_header(frame_, fingerprint);
                // The polygon palette starts at word 0x1000. Tile palette entries
                // are outside this capture and are not used by the polygon shader.
                const std::span<const uint8_t> blocks[] = {
                    header,
                    {m.palram + 0x2000, msc2::material_palette_size},
                    {m.colorxlat, msc2::material_xlat_size},
                    {m.lumaram, msc2::material_luma_size},
                    {reinterpret_cast<const uint8_t *>(m.tex0), msc2::material_sheet_size},
                    {reinterpret_cast<const uint8_t *>(m.tex1), msc2::material_sheet_size},
                };
                bool complete = true;
                for (const auto block : blocks) {
                    if (std::fwrite(block.data(), 1, block.size(), material->get()) != block.size()) {
                        complete = false;
                        break;
                    }
                }
                if (!material->close() || !complete) throw std::runtime_error("scene material write failed");
            }
            if (layers) {
                const auto header = msc2::encode_companion_header(msc2::layer_magic, frame_, fingerprint);
                if (std::fwrite(header.data(), 1, header.size(), layers->get()) != header.size()) {
                    layers->close();
                    throw std::runtime_error("scene layer header write failed");
                }
            }
            if (role_path) {
                CheckedTraceFile role(role_path);
                const auto header = msc2::encode_companion_header(0x4c52324d, frame_, fingerprint);
                const bool wrote = std::fwrite(header.data(), 1, header.size(), role.get()) == header.size() &&
                                   std::fwrite(roles.data(), 1, roles.size(), role.get()) == roles.size();
                if (!role.close() || !wrote)
                    throw std::runtime_error("scene role companion write failed");
            }
            scene_exported_ = true;
        }
    }
    video_->screen_update(geo_->polys, geo_->windows(), m, layers ? layers->get() : nullptr);
    if (layers && !layers->close()) throw std::runtime_error("scene layer close failed");
    rt::m2trace::frame_end();
    last_drawn_context_ = draw_context;
    ++frame_;
}

bool M2Board::in_idle_loop() const {
    // The game's wait-for-vblank loops (0x12b0: until the frame counter at
    // 0x00500000 changes; 0x12f0: until it reaches 2). MAME takes 99% of
    // vblank interrupts here; the rest land in CPU-bound code such as the
    // boot-time texture upload at 0x1388.
    const uint32_t ip = cpu_->m_IP;
    return (ip >= 0x12b0 && ip <= 0x12bb) || (ip >= 0x12f0 && ip <= 0x12ff);
}

// --- sound UART (i8251, transmit side) ------------------------------------------
// The game sends bytes from its IRQ3 handler whenever TxRDY is set. With no
// clock, a byte moves to the shifter and out at once; the sound runtime
// receives it immediately.

void M2Board::uart_txrdy(bool state) {
    if (state == uart_txrdy_) return;
    uart_txrdy_ = state;
    // MAME sound_ready_w: TxRDY (or RxRDY) sets request bit 10 if enabled
    if (state && (intena_ & (1u << 10))) {
        intreq_ |= 1u << 10;
        irq_update();
    }
}

void M2Board::uart_write_data(uint8_t v) {
    uart_hold_ = v;
    uart_have_hold_ = true;
    uart_txrdy(false);
    if (!uart_shift_busy_) {
        uart_shift_busy_ = true;
#ifdef M2_FAST_GEN
        ls_->add_callback(ls_->now() + 1, [this] { uart_shift_done(); }); // (now(): Lockstep::pending)
#else
        ls_->add_callback(ls_->count + 1, [this] { uart_shift_done(); });
#endif
    }
}

void M2Board::uart_shift_done() {
    uart_shift_busy_ = false;
    if (uart_have_hold_) {
        uart_out_.push_back(uart_hold_);
        uart_have_hold_ = false;
    }
    uart_txrdy(true);
}

// --- device registers --------------------------------------------------------

uint32_t M2Board::dev_read(uint32_t addr, uint32_t mask) {
    if (addr >= 0x00900000 && addr <= 0x0097ffff) {
        tgp_.sync(); // the TGP answers through its mailbox here (0x0091fff0-8)
        return tgp_.buffer_r(addr & 0x1ffff);
    }
    if (addr >= 0x00800000 && addr <= 0x00803fff) return tgp_.geo_r((addr - 0x00800000) >> 2);
    if (addr >= 0x00804000 && addr <= 0x00807fff) return 0xffffffffu; // geo_prg_r
    if (addr >= 0x00884000 && addr <= 0x00887fff) return tgp_.fifo_r();
    switch (addr) {
    case 0x00980000: return tgp_.coproctl_r();
    case 0x00980004: {
        const uint32_t v = tgp_.fifo_out_empty() ? 1 : 0;
#ifndef M2_FAST_BUS // (a desktop debugging print: getenv on every status read)
        if (std::getenv("M2RUN_VERBOSE")) std::fprintf(stderr, "fifo status read -> %u (frame %llu)\n", v, (unsigned long long)frame_);
#endif
        return v;
    }
    case 0x0098000c: { // videoctl_r
        const uint32_t framenum = render_mode_ ? uint32_t((frame_ & 1) << 2) : uint32_t((frame_ & 2) << 1);
        return framenum | (videocontrol_ & 3);
    }
    case 0x00e80000: return intreq_;
    case 0x00e80004: return intena_;
    default: break;
    }
    if (addr >= 0x00980030 && addr <= 0x0098003f) { // tgpid_r, byte-wide
        static const uint8_t id[] = {0, 'T', 'A', 'H', 0, 'A', 'K', 'O', 0, 'Z', 'A', 'K', 0, 'M', 'T', 'K'};
        const uint32_t o = addr - 0x00980030;
        return uint32_t(id[o]) | uint32_t(id[o + 1]) << 8 | uint32_t(id[o + 2]) << 16 | uint32_t(id[o + 3]) << 24;
    }
    if (addr >= 0x00f00000 && addr <= 0x00f0000f) return timervals_[(addr >> 2) & 3];
    if ((addr & ~0x10000u) == 0x01a04000) { // cn_r, fg_r
        if (comm_board_) // fg_r takes frames in: only when that lane is read
            return uint32_t(comm_board_->cn_r()) | ((mask & 0xff0000) ? uint32_t(comm_board_->fg_r()) << 16 : 0);
        return uint32_t(comm_cn_ | 0xfe) | uint32_t(comm_fg_) << 16;
    }
    if (addr >= 0x01c00000 && addr <= 0x01c00fff) { // MB8421 through umask 0x00ff00ff
        const uint32_t i = ((addr & 0xfff) >> 2) * 2;
        return uint32_t(io_.read(i)) | uint32_t(io_.read(i + 1)) << 16;
    }
    if (addr >= 0x10000000 && addr <= 0x101fffff) return uint32_t(render_unk_) << 14 | uint32_t(render_mode_) << 2 | uint32_t(render_test_);
    if (addr >= 0x10400000 && addr <= 0x105fffff) return uint32_t(geo_->polys.size()); // polygon_count_r
    (void)mask;
    return 0;
}

void M2Board::reset_mobile_geometry_slot(uint32_t address) {
    // The bulk clear can enter a vehicle slot at a nonzero offset.
    constexpr uint32_t first = 0x505480, stride = 0x300;
    if (mobile_identity_ && address >= first && address < first + stride * MobileIdentity::slot_count) {
        mobile_identity_->reset_slot(first + (address - first) / stride * stride, frame_);
    }
}

bool M2Board::enable_pose_presentation() {
    if (!mobile_identity_) return false;
    if (!camera_lineage_) {
        const auto *provenance = tgp_.enable_write_provenance();
        camera_lineage_ = std::make_unique<CameraLineage>(provenance->size());
        geo_->set_camera_lineage(camera_lineage_.get(), provenance);
    }
    geo_->enable_pose_presentation();
    return true;
}

void M2Board::dev_write(uint32_t addr, uint32_t data, uint32_t mask) {
    // Snapshot attached CPU state before the handler, but only emit a completed
    // observation after it returns. This does not establish the CPU as caller.
    auto geometry_write = [&](auto&& handler) {
        auto &overlay = geo_->overlay_role_probe();
        const bool observe_role = mask == 0xffffffffu && data == 0 && cpu_ && ls_ &&
                                  overlay.header_site(addr, cpu_->m_IP, cpu_->m_r[2]);
        constexpr std::array<std::pair<uint32_t,uint32_t>,18> camera_producers{{
            {0x00017b28u,0x00008808u},
            {0x00017b28u,0x00008c00u},
            {0x00017b28u,0x00009000u},
            {0x00017b28u,0x002202b4u},
            {0x00017b28u,0x00220af8u},
            {0x00017b28u,0x002211d0u},
            {0x00017b28u,0x00221c78u},
            {0x00017b28u,0x00221ee8u},
            {0x00017b2cu,0x00008808u},
            {0x00017b2cu,0x00008c00u},
            {0x00017b2cu,0x00009000u},
            {0x00017b2cu,0x002202b4u},
            {0x00017b2cu,0x00220af8u},
            {0x00017b2cu,0x002211d0u},
            {0x00017b2cu,0x00221c78u},
            {0x00017b2cu,0x00221ee8u},
            {0x00017c60u,0x00017a98u},
            {0x00017c64u,0x00017a98u}
        }};
        const bool focal_writer = bool(camera_lineage_) && cpu_ && ls_ &&
            mask==UINT32_MAX && std::ranges::find(camera_producers,
                std::pair<uint32_t,uint32_t>{cpu_->m_IP,cpu_->m_r[2]})!=camera_producers.end();
        if (!port_observation_ && !observe_role && !focal_writer) { handler(); return; }
        PortObservation observation;
        observation.frame = frame_;
        observation.address = addr;
        observation.lane_mask = mask;
        observation.data = data;
        observation.cpu_state_present = cpu_ && ls_;
        if (observation.cpu_state_present) {
            observation.observed_ip = cpu_->m_IP;
            observation.count = ls_->count;
            std::copy_n(cpu_->m_r, observation.registers.size(), observation.registers.begin());
        }
        observe_port_write(observation, tgp_.write_provenance(),
                           tgp_.geo_r(0x2008 / 4), handler);
        if (observe_role && observation.buffer_write_observed)
            overlay.observe(frame_, observation.buffer_word_written, observation.buffer_write_count);
        if (focal_writer && observation.buffer_write_observed)
            camera_lineage_->record_focus_word(observation.buffer_word_written,
                observation.buffer_write_count, data, observation.observed_ip, cpu_->m_r[2]);
        if (port_observation_ && !port_observation_->write(observation))
            throw std::runtime_error("port observation trace write failed");
    };

    if (addr >= 0x00900000 && addr <= 0x0097ffff) { tgp_.buffer_w(addr & 0x1ffff, data, mask); return; }
    if (addr == 0x00980000) { tgp_.coproctl_w(data, mask); return; }
    const uint32_t d = data & mask; // handlers without a mask see unwritten lanes as 0
    if (addr >= 0x00884000 && addr <= 0x00887fff) { tgp_.fifo_w(d); return; }
    if (addr >= 0x00880000 && addr <= 0x00883fff) { tgp_.function_port_w((addr - 0x00880000) >> 2, d); return; }
    if (addr >= 0x00804000 && addr <= 0x00807fff) { geometry_write([&] { tgp_.geo_prg_w(d); }); return; }
    if (addr >= 0x00800000 && addr <= 0x00803fff) {
        const uint32_t offset = (addr - 0x00800000) >> 2;
        const auto command = (addr >> 4) & 31u;
        const bool object_header = addr < 0x00801000 && (addr & 15u) == 0 &&
            (command == 1 || command == 17) && mask == 0xffffffffu && !(d & 0x80000000u);
        if (object_header && mobile_identity_ && cpu_) {
            const auto cursor = tgp_.geo_r(0x2008 / 4);
            geometry_write([&] { tgp_.geo_w(offset, d); });
            if (cursor < 0x20000 && cursor % 4 == 0) {
                const auto opcode = tgp_.buffer_r(cursor);
                mobile_identity_->write_header(cursor / 4, opcode, cpu_->m_IP,
                                                cpu_->m_r[2], cpu_->m_r[24], frame_);
            }
        } else {
            geometry_write([&] { tgp_.geo_w(offset, d); });
        }
        return;
    }
    switch (addr) {
    case 0x00980008: tgp_.geoctl_w(d); return;
    case 0x0098000c: videocontrol_ = (videocontrol_ & ~mask) | (data & mask); return;
    case 0x00e80000: intreq_ &= data | ~mask; irq_update(); return; // irq_ack_w
    case 0x00e80004: {                                                // irq_enable_w (MAME delays 80 ns)
        intena_ = (intena_ & ~mask) | (data & mask);
        if (uart_txrdy_ && (intena_ & (1u << 10))) intreq_ |= 1u << 10; // irq_mask_delayed_update
        irq_update();
        return;
    }
    case 0x0181c000: zclip_ = d; return;
    default: break;
    }
    if (addr >= 0x00f00000 && addr <= 0x00f0000f) {
        // timers_w: count down at 25 MHz and raise request bit 2+n. Daytona
        // reloads timer 0 each frame and never enables its interrupt, so the
        // value is kept without a clock.
        uint32_t &t = timervals_[(addr >> 2) & 3];
        t = (t & ~mask) | (data & mask);
        return;
    }
    if ((addr & ~0x100000u) == 0x01040000) { if (mask & 0xffff) video_->xhout_w(uint16_t(data)); return; }
    if ((addr & ~0x100000u) == 0x01060000) { if (mask & 0xffff) video_->xvout_w(uint16_t(data)); return; }
    if ((addr & ~0x10000u) == 0x01a04000) {
        if (comm_board_) {
            if (mask & 0xff) comm_board_->cn_w(uint8_t(data));
            if (mask & 0xff0000) comm_board_->fg_w(uint8_t(data >> 16));
            return;
        }
        if (mask & 0xff) comm_cn_ = uint8_t(data & 1);
        if (mask & 0xff0000) comm_fg_ = uint8_t(data >> 16);
        return;
    }
    if (addr >= 0x01c00000 && addr <= 0x01c00fff) {
        const uint32_t i = ((addr & 0xfff) >> 2) * 2;
        if (mask & 0x000000ff) io_.write(i, uint8_t(data));
        if (mask & 0x00ff0000) io_.write(i + 1, uint8_t(data >> 16));
        return;
    }
    if (addr >= 0x01c80000 && addr <= 0x01c80003) { // i8251, umask16 0x00ff: lane 0 data, lane 2 control
        if (mask & 0x000000ff) uart_write_data(uint8_t(data));
        return; // mode/command bytes: transmitter enabled by the game at boot
    }
    if (addr >= 0x10000000 && addr <= 0x101fffff) { // render_mode_w
        render_test_ = data & 1;
        render_mode_ = (data >> 2) & 1;
        render_unk_ = (data >> 14) & 1;
        return;
    }
}

// Palette and colour translation live in RAM pages; the video output tracks
// what MAME's handlers do on each write.
void M2Board::ram_written(uint32_t addr, uint32_t data, uint32_t mask) {
    (void)data;
    if ((addr >= 0x01000000 && addr <= 0x0100ffff) ||
        (addr >= 0x01110000 && addr <= 0x0111ffff)) video_->tile_memory_w();
    else if ((addr >= 0x01080000 && addr <= 0x010fffff) ||
             (addr >= 0x01180000 && addr <= 0x011fffff)) video_->character_memory_w();
    if (addr >= 0x01800000 && addr <= 0x01803fff) {
        for (uint32_t lane = 0; lane < 2; lane++)
            if ((mask >> (16 * lane)) & 0xffff) video_->palette_w(((addr & 0x3fff) >> 1) + lane, palette_.data(), xlat_.data());
    } else if (addr >= 0x01810000 && addr <= 0x0181bfff) {
        for (uint32_t lane = 0; lane < 2; lane++)
            if ((mask >> (16 * lane)) & 0xffff) video_->colorxlat_w(((addr - 0x01810000) >> 1) + lane);
    }
}

void M2Board::tex_write(const Page &p, uint32_t addr, uint32_t lane_data) {
    uint8_t *const base = p.base - ((addr & 0x1fffff) & ~((1u << kPageBits) - 1));
    const uint32_t o = (addr & 0x1fffff) >> 2;
    uint8_t *const w = base + (o >> 1) * 4 + (o & 1) * 2;
    w[0] = uint8_t(lane_data);
    w[1] = uint8_t(lane_data >> 8);
    ++tex_generation_; // the hardware renderer re-uploads texture RAM when this moves
}

// --- bus ---------------------------------------------------------------------

uint32_t M2Board::fetch(uint32_t addr) {
    const Page &p = page(addr);
    if (p.kind != Rom && p.kind != Ram) throw Fatal("instruction fetch from a device");
    uint32_t v;
#ifdef M2_DC_MEMORY
    if (p.kind == Rom) {
        std::memcpy(&v, M2_AL(rom_page(p) + (addr & 0xffc), 4), 4);
        return v;
    }
#endif
    std::memcpy(&v, M2_AL(p.base + (addr & 0xffc), 4), 4);
    return v;
}

bool M2Board::wall_at(float x, float y, float z) {
    if (!std::isfinite(x) || !std::isfinite(z) || std::abs(x) > 1e6f || std::abs(z) > 1e6f) return false;
    const uint32_t grid = read_dword(0x501428), kinds = read_dword(0x50142c); // set as the course loads
    const auto rom = [](uint32_t a) { return a >= 0x02000000 && a < 0x04000000; };
    if (!rom(grid) || !rom(kinds)) return false;
    const auto cell = [](float v) { return uint32_t(int(std::nearbyint(v)) + 1024) >> 4 & 0x7f; };
    const uint32_t offset = read_word(grid + 2 * (cell(z) << 7 | cell(x)));
    if (!offset) return true;
    const auto word = [this](uint32_t w) { return tgp_.mem_r(w | 0x800000); };
    const auto real = [&](uint32_t w) { return u2f(word(w)); };
    const uint32_t course = read_byte(0x501460) & 15;
    const uint32_t list = word(0x10 + course) + offset, pool = word(0x20 + course);
    const uint32_t count = word(list);
    if (count > 256) return false; // not a list: no opinion
    float best = 0;
    uint32_t found = ~0u;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t index = word(list + 1 + i), at = pool + 16 * index;
        float px[4], py[4], pz[4];
        for (uint32_t k = 0; k < 4; ++k) px[k] = real(at + 3 * k), py[k] = real(at + 3 * k + 1), pz[k] = real(at + 3 * k + 2);
        bool inside = true;
        for (int k = 0; k < 4 && inside; ++k) {
            const int n = (k + 1) & 3;
            inside = (z - pz[k]) * (px[k] - px[n]) - (x - px[k]) * (pz[k] - pz[n]) >= 0;
        }
        if (!inside) continue;
        // the height there, on the side of the 0-2 diagonal the point is
        const float side = (px[2] - px[0]) * (z - pz[0]) - (pz[2] - pz[0]) * (x - px[0]);
        const float corner1 = (px[2] - px[0]) * (pz[1] - pz[0]) - (pz[2] - pz[0]) * (px[1] - px[0]);
        const int c = side * corner1 > 0 ? 1 : 3;
        const float ux = px[c] - px[0], uz = pz[c] - pz[0], vx = px[2] - px[0], vz = pz[2] - pz[0];
        const float det = ux * vz - uz * vx;
        float height = py[0];
        if (std::abs(det) > 1e-6f) {
            const float sx = x - px[0], sz = z - pz[0];
            height += ((sx * vz - sz * vx) * (py[c] - py[0]) + (ux * sz - uz * sx) * (py[2] - py[0])) / det;
        }
        // roads over roads: the level nearest the car's, as the TGP chooses
        const float gap = std::abs(std::abs(height) - y);
        if (found == ~0u || gap <= best) best = gap, found = index;
    }
    if (found == ~0u) return true;
    return (read_byte(kinds + found) & 15) == 5;
}

uint8_t M2Board::read_byte(uint32_t addr) {
    if (addr == kTrafficCount && cpu_) {
        if (solo_traffic && (cpu_->m_IP == kTrafficAt || cpu_->m_IP == kDrivingAt || cpu_->m_IP == kPaceAt)) return 1;
        if (solo_liveries && cpu_->m_IP == kLiveryAt) {
            // g13: the car. A player's car is one of the cabinets really
            // there (number below the count): the seat mask the link gives
            // marks every seat of a group of eight, present or not
            const unsigned id = read_byte(cpu_->m_r[16 + 13] + 4);
            const unsigned count = linked_count();
            if (!(id < 7 && id < count && (read_dword(kSeatsPlaying) >> id & 1))) return 1;
            return uint8_t(count);
        }
    }
    if (addr == 0x00501710u && cpu_ && cpu_->m_IP == 0x00009974u && bool(camera_lineage_))
        camera_lineage_->read_mode(work_[5904]);

#ifdef M2_FAST_BUS
    if ((addr >> kPageBits) == fast_read_page_ && addr != 0x00500000u) return fast_read_base_[addr & 0xfff];
#endif
    const Page &p = page(addr);
    const unsigned sh = (addr & 3) * 8;
#ifdef M2_DC_SPIN_SKIP
    // The game's wait for the next frame (0x1394: ldob 0x500000,r3; 0x139c:
    // cmpibe r3,g0,0x1394), about 3/4 of its instructions in a race: every
    // frame runs to the instruction cap (in_idle_loop does not list it, and
    // that timing is the game's). Each pass reads the same RAM byte, compares
    // equal and branches back, and nothing changes the byte until the next
    // lockstep event (an interrupt, a callback). So when this read will
    // compare equal, the passes up to just before that event are skipped:
    // the count moves on by whole passes, to the same state the passes would
    // have left. This read is under way (its boundary passed at `count`), so
    // the last skipped pass ends at a count below the event's.
    if (addr == 0x00500000u && cpu_->m_IP == 0x1394u && p.kind == Ram) {
        const uint8_t v = p.base[addr & 0xfff];
        if (v == cpu_->m_r[16]) {
#ifdef M2_FAST_GEN
            const uint64_t limit = std::min(ls_->next_count, ls_->end_count), count = ls_->now();
#else
            const uint64_t limit = std::min(ls_->next_count, ls_->end_count), count = ls_->count;
#endif
            if (limit > count + 2) {
                const uint64_t skip = (limit - 1 - count) / 2 * 2;
                ls_->count += skip;
                spin_skipped_ += skip;
#ifdef M2_FAST_GEN
                ++ls_->epoch; // the count jumped: the fast generated code checks in full next
#endif
            }
        }
        return v;
    }
#endif
#ifdef M2_DC_MEMORY
    if (p.kind == Rom) return rom_page(p)[addr & 0xfff];
#endif
    switch (p.kind) {
#ifdef M2_FAST_BUS
    case Ram: case Tex: fast_read(addr, p); return p.base[addr & 0xfff];
    case Rom: return p.base[addr & 0xfff];
#else
    case Rom: case Ram: case Tex: return p.base[addr & 0xfff];
#endif
    case Dev: return uint8_t(dev_read(addr & ~3u, 0xffu << sh) >> sh);
    default: return 0;
    }
}

uint16_t M2Board::read_word(uint32_t addr) {
    addr &= ~1u;
#ifdef M2_FAST_BUS
    if ((addr >> kPageBits) == fast_read_page_) {
        uint16_t v;
        std::memcpy(&v, M2_AL(fast_read_base_ + (addr & 0xfff), 2), 2);
        return v;
    }
#endif
    const Page &p = page(addr);
    const unsigned sh = (addr & 2) * 8;
#ifdef M2_DC_MEMORY
    if (p.kind == Rom) {
        uint16_t v;
        std::memcpy(&v, M2_AL(rom_page(p) + (addr & 0xfff), 2), 2);
        return v;
    }
#endif
    switch (p.kind) {
#ifdef M2_FAST_BUS
    case Ram: case Tex: fast_read(addr, p); [[fallthrough]];
    case Rom: {
#else
    case Rom: case Ram: case Tex: {
#endif
        uint16_t v;
        std::memcpy(&v, M2_AL(p.base + (addr & 0xfff), 2), 2);
        return v;
    }
    case Dev: return uint16_t(dev_read(addr & ~3u, 0xffffu << sh) >> sh);
    default: return 0;
    }
}

uint32_t M2Board::read_dword(uint32_t addr) {
    addr &= ~3u;
#ifdef M2_FAST_BUS
    // The TGP's FIFO, status and buffer RAM (dev_read's answers), without the
    // page table and the dispatch chain: tens of millions of reads a race.
    if ((addr & 0xffffc000u) == 0x00884000u) return tgp_.fifo_r();
    if (addr == 0x00980004u) return tgp_.fifo_out_empty() ? 1 : 0;
    if (addr - 0x00900000u < 0x80000u) {
        tgp_.sync();
        return tgp_.buffer_r(addr & 0x1ffff);
    }
#endif
#ifdef M2_FAST_BUS
    if ((addr >> kPageBits) == fast_read_page_) {
        uint32_t v;
        std::memcpy(&v, M2_AL(fast_read_base_ + (addr & 0xfff), 4), 4);
        return v;
    }
#endif
    const Page &p = page(addr);
#ifdef M2_DC_MEMORY
    if (p.kind == Rom) {
        uint32_t v;
        std::memcpy(&v, M2_AL(rom_page(p) + (addr & 0xfff), 4), 4);
        return v;
    }
#endif
    switch (p.kind) {
#ifdef M2_FAST_BUS
    case Ram: case Tex: fast_read(addr, p); [[fallthrough]];
    case Rom: {
#else
    case Rom: case Ram: case Tex: {
#endif
        uint32_t v;
        std::memcpy(&v, M2_AL(p.base + (addr & 0xfff), 4), 4);
        return v;
    }
    case Dev: return dev_read(addr, 0xffffffffu);
    default: return 0;
    }
}

void M2Board::write_byte(uint32_t addr, uint8_t data) {
#ifdef M2_FAST_BUS
    if ((addr >> kPageBits) == fast_write_page_) {
        fast_write_base_[addr & 0xfff] = data;
        return;
    }
#endif
    const Page &p = page(addr);
    const unsigned sh = (addr & 3) * 8;
    switch (p.kind) {
    case Ram: {
#ifdef M2_FAST_BUS
        fast_write(addr, p);
#endif
        uint8_t &dst = p.base[addr & 0xfff];
        const bool changed = dst != data;
        dst = data;
        if (changed) ram_written(addr & ~3u, uint32_t(data) << sh, 0xffu << sh);
        return;
    }
    case Tex: tex_write(p, addr, uint32_t(data) << sh); return;
    case Dev: dev_write(addr & ~3u, uint32_t(data) << sh, 0xffu << sh); return;
    default: return;
    }
}

void M2Board::write_word(uint32_t addr, uint16_t data) {
    addr &= ~1u;
#ifdef M2_FAST_BUS
    if ((addr >> kPageBits) == fast_write_page_) {
        std::memcpy(M2_AL(fast_write_base_ + (addr & 0xfff), 2), &data, 2);
        return;
    }
#endif
    const Page &p = page(addr);
    const unsigned sh = (addr & 2) * 8;
    switch (p.kind) {
    case Ram: {
#ifdef M2_FAST_BUS
        fast_write(addr, p);
#endif
        uint16_t old; std::memcpy(&old, M2_AL(p.base + (addr & 0xfff), 2), 2);
        std::memcpy(M2_AL(p.base + (addr & 0xfff), 2), &data, 2);
        if (old != data) ram_written(addr & ~3u, uint32_t(data) << sh, 0xffffu << sh);
        return;
    }
    case Tex: tex_write(p, addr, uint32_t(data) << sh); return;
    case Dev: dev_write(addr & ~3u, uint32_t(data) << sh, 0xffffu << sh); return;
    default: return;
    }
}

void M2Board::write_dword(uint32_t addr, uint32_t data) {
    addr &= ~3u;
#ifdef M2_FAST_BUS
    // The TGP's function port and FIFO (dev_write's, all lanes written),
    // without the page table and the dispatch chain.
    if ((addr & 0xffff8000u) == 0x00880000u) {
        if (addr & 0x4000) tgp_.fifo_w(data);
        else tgp_.function_port_w((addr - 0x00880000u) >> 2, data);
        return;
    }
#endif
#ifdef M2_FAST_BUS
    if ((addr >> kPageBits) == fast_write_page_) {
        std::memcpy(M2_AL(fast_write_base_ + (addr & 0xfff), 4), &data, 4);
        return;
    }
#endif
    const Page &p = page(addr);
    switch (p.kind) {
    case Ram: {
#ifdef M2_FAST_BUS
        fast_write(addr, p);
#endif
        uint32_t old; std::memcpy(&old, M2_AL(p.base + (addr & 0xfff), 4), 4);
        std::memcpy(M2_AL(p.base + (addr & 0xfff), 4), &data, 4);
        if (old != data) ram_written(addr, data, 0xffffffffu);
        return;
    }
    case Tex: tex_write(p, addr, data); return;
    case Dev: dev_write(addr, data, 0xffffffffu); return;
    default: return;
    }
}

} // namespace rt
