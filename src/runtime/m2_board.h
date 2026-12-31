// The Model 2 board as the recompiled game runs on it outside lockstep: the
// whole i960 memory map with every device answered natively (no trace, no
// MAME, no emulated CPUs). Frame pacing is the only clock: the game's native
// code runs until it waits for vblank (its idle loop), then the board starts
// vblank: the geometrizer parses the display list, the vblank interrupt is
// raised, and at vblank end the screen is composed.
//
// Devices, each native: RAM/ROM and texture RAM (as the replay bus), the TGP
// and geometry ports (TgpBoard, recompiled TGP), the geometrizer (Geo), the
// screen (Video: tilemaps, palette, 3D layer), the interrupt controller and
// timers, video/render mode registers, the I/O board (IoBoard: its dual-port
// RAM mailbox protocol, inputs, settings EEPROM), the sound UART (bytes to
// the sound runtime), the comm board's shared RAM and backup RAM.
#pragma once

#include "runtime/cpu.h"
#include "runtime/geo.h"
#include "runtime/lockstep.h"
#include "runtime/m2_tgp_board.h"
#include "runtime/msc2_frame_context.h"
#include "runtime/port_observation.h"
#include "runtime/checked_trace_file.h"
#include "runtime/video.h"
#include "runtime/scenery.h"

#include <array>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "runtime/comm_board.h"

namespace rt {

class SceneCache;

struct Inputs {
    uint8_t steer = 0x80, accel = 0x20, brake = 0x20; // ADC values, 0x20-0xe0
    uint8_t in0 = 0xff, in1 = 0x8f, in2 = 0xff;       // switches, active low (MAME IN0/IN1/IN2 layout)
};

// The I/O board's side of the MB8421 dual-port RAM (2 KB): the game writes a
// command to byte 0x20 and the board answers. 1: latch the inputs into bytes
// 0-10. 3: copy the 128-byte settings EEPROM to bytes 0x100-0x17f. 2: store
// bytes 0x100-0x17f to the EEPROM. The byte returns to 0 when done. Byte 0x11
// is the force feedback drive board's command (rt::DriveBoard): each byte
// written is queued for the host (found by logging the game's writes: it
// carries the drive board's command set).
class IoBoard {
public:
    uint8_t read(uint32_t index) const { return ram_[index & 0x7ff]; }
    void write(uint32_t index, uint8_t v);
    Inputs inputs;
    std::array<uint8_t, 128> eeprom;
    bool eeprom_dirty = false;
    std::vector<uint8_t> drive_commands; // written to byte 0x11 since last taken (at most kMaxDrive kept)
    static constexpr size_t kMaxDrive = 256;
    IoBoard() { ram_.fill(0); eeprom.fill(0xff); }

private:
    std::array<uint8_t, 0x800> ram_;
};

class M2Board : public Bus {
public:
    struct Images {
        std::vector<uint8_t> program, main_data, copro_tables, copro_data, polygons, textures;
        std::vector<uint8_t> sound_program, pcm1, pcm2; // sound board (68000 program, MultiPCM samples)
#ifdef M2_DC_MEMORY
        // The Dreamcast: program, main_data, polygons, textures and copro_data
        // are read through rom (those images stay empty); texture RAM (tex0
        // then tex1, 2 MB each; the game's writes only reach the first 1 MB
        // of each) and frame buffer RAM (A then B, 512 KB each; optional, the
        // game does not write it) are the frontend's, in video RAM.
        RomSource *rom = nullptr;
        uint8_t *texture_ram = nullptr, *frame_buffer_ram = nullptr;
#endif
    };
    explicit M2Board(Images images);
    ~M2Board() override;

    // The CPU and scheduler (free-run Lockstep) the board raises interrupts on.
    void attach(Cpu &cpu, Lockstep &ls);

    // A network race: the program's traffic routine (0x129ec, every frame)
    // reads the cabinet count (0x540027) and, with linked cabinets, stops
    // there: the computer cars no longer keep their spacing nor overtake
    // (state bits 0x20, 0x40-0x100), they run in a herd. Set, that one read
    // finds a single cabinet, as in a solo race; every other read is the link's.
    bool solo_traffic = false;
    static constexpr uint32_t kTrafficCount = 0x00540027u, kTrafficAt = 0x000129ecu;
    // where a computer car is given its way of driving: 0x12f84 linked (a
    // cruise), 0x12fe8 alone (the arcade's own racing)
    static constexpr uint32_t kDrivingAt = 0x00012e78u;
    // 0x11304: each computer car's catch-up, once per car and tick. Linked,
    // it is set from the gap between the car's track node (+0x138) and a
    // mark +0x13a (here, and in what the link sends, 0x1a944, and takes in,
    // 0x1ae08), with the seats 0x540028/0x540002; alone (0x113c8) from its
    // gap to the player, by the
    // difficulty (0x5014f7): read as one cabinet, the solo catch-up.
    static constexpr uint32_t kPaceAt = 0x00011304u;
    // And its livery choice (0xeb00, each car at its setup): linked, a car
    // that is no cabinet's player gets the one shared livery (pink) of table
    // 0x281ed94. Set, its read of the count (0xeb30) finds a single cabinet
    // for those cars, which take their solo livery (table 0x281ec14, by car
    // number: the same on every cabinet); a linked player's car keeps the
    // colour its cabinet chose.
    bool solo_liveries = false;
    static constexpr uint32_t kLiveryAt = 0x0000eb30u, kSeatsPlaying = 0x00540030u;
    uint8_t linked_count() { // the count as the link wrote it, past the reads above
        const uint32_t ip = cpu_ ? cpu_->m_IP : 0;
        if (cpu_) cpu_->m_IP = 0;
        const uint8_t n = read_byte(kTrafficCount);
        if (cpu_) cpu_->m_IP = ip;
        return n;
    }

    // Cars pushed by other cars stay out of the walls, solo and linked alike
    // (runtime/wall_guard.h). Off: the arcade's own pushes.
    bool guard_walls = false;
    bool walls_hold() const override { return guard_walls; }
    // A computer car the player pins against a wall rolls, not the player.
    bool roll_pinned = false;
    bool pinned_roll() const override { return roll_pinned; }
    // The program's ground query (0x11c28, TGP function 0x36) on the same
    // tables, without disturbing the TGP: surface kind 5, or no ground.
    bool wall_at(float x, float y, float z) override;

    // Bus
    uint32_t fetch(uint32_t addr) override;
    uint8_t read_byte(uint32_t addr) override;
    uint16_t read_word(uint32_t addr) override;
    uint32_t read_dword(uint32_t addr) override;
    void write_byte(uint32_t addr, uint8_t data) override;
    void write_word(uint32_t addr, uint16_t data) override;
    void write_dword(uint32_t addr, uint32_t data) override;
    uint16_t flags(uint32_t addr) override { return page(addr).burst ? Cpu::BURST : 0; }
    SceneryState *scenery() override { return &scenery_; }
    void reset_mobile_geometry_slot(uint32_t address) override;

    // Frame control, called by the runner.
    void vblank_start();       // MAME screen_vblank: geometrizer, vblank IRQ
    void vblank_end();         // screen_update
    bool in_idle_loop() const; // the game is waiting for vblank
    uint64_t frame() const { return frame_; }
    void set_rom_object_sink(Geo::RomObjectSink sink, void *context) {
        geo_->set_rom_object_sink(sink, context);
    }
    // Last tick that completed scene extraction and screen update on this board.
    std::optional<uint64_t> last_drawn_tick() const {
        if (!last_drawn_context_) return std::nullopt;
        return last_drawn_context_->frame;
    }

    struct DrawnScene {
        msc2::FrameContext context;
        std::vector<uint8_t> bytes;
    };
    // Copy only the draw of the most recently completed board tick.
    std::optional<DrawnScene> copy_drawn_scene() const;

    bool enable_pose_presentation();
    void track_shaft_route(bool enable) { geo_->track_shaft_route(enable); }
    double shaft_route(bool presented) const { return geo_->shaft_route(presented); }
    void stamp_pose_scene(SnapshotStamp stamp) {
        if (last_drawn_tick() != stamp.tick) return geo_->discard_pose_history();
        // Only Canyon provides a verified world-to-view matrix. Revision A
        // positions are sampled here, never during a presentation.
        if (mobile_identity_ && Geo::scenery_course() < 3 && geo_->fixed_scenery().camera_valid && read_byte(0x5010a0) == 22) {
            const unsigned cars = read_dword(0x501080);
            if (cars > 1) geo_->record_opponents(stamp, cars - 1, [this](unsigned i) {
                const uint32_t p = 0x505480 + i * 0x300 + 0x1c;
                return std::array{u2f(read_dword(p)), u2f(read_dword(p + 4)), u2f(read_dword(p + 8))};
            });
        }
        geo_->stamp_pose_scene(stamp);
    }
    void discard_pose_history() { geo_->discard_pose_history(); }
    std::array<float, 3> light() const { return geo_->light(); } // Geo::light
    const Geo::FixedScenery &fixed_scenery() const { return geo_->fixed_scenery(); }
    const std::vector<GeoPoly> *present_pose_scene(uint64_t now_ns, uint64_t delay_ns) {
        return geo_->present_pose_scene(now_ns, delay_ns);
    }

    // The memories the 3D rasterizer reads, current as of now.
    VideoMem video_mem() const;
    Video &video() { return *video_; }
    // Widescreen (enhancement): pixels added to each side; 0 = the original screen.
    void set_wide_margin(int pixels);
    void set_canyon_lens(int percent) {
        scenery_.canyon_lens = percent;
        geo_->set_canyon_lens(percent);
    }
    void set_top_margin(int pixels) { geo_->set_top_margin(pixels); } // Geo::set_top_margin
    const std::vector<GeoPoly> &shadow_casters(bool presented) const { return geo_->shadow_casters(presented); }
    // Draw mode (enhancement): draw the screen every (1 + skip)th frame; the
    // frames between keep the last picture. 0 = every frame, as the game does
    // (double buffered, a new 3D picture each frame); 1 = every 2nd; 2 = every
    // 3rd. The game logic and the geometrizer still run every frame.
#ifdef M2_DC_SPEED
    // The Dreamcast draws every 4th frame: 3 is allowed too.
    void set_frame_skip(int skip) { frame_skip_ = skip < 0 ? 0 : skip > 3 ? 3 : skip; }
#else
    void set_frame_skip(int skip) { frame_skip_ = skip < 0 ? 0 : skip > 2 ? 2 : skip; }
#endif
    IoBoard &io() { return io_; }
    TgpBoard &tgp() { return tgp_; }
    // Bytes sent to the sound board since the last take.
    std::vector<uint8_t> take_sound_bytes() { sound_total_ += uart_out_.size(); return std::exchange(uart_out_, {}); }
    uint64_t sound_bytes_total() const { return sound_total_ + uart_out_.size(); }
    std::vector<uint8_t> &backup_ram() { return backup_; }
    // Link play: the communication board on a host transport (CommBoard;
    // nullptr: no link, the registers stay plain). Set before the game runs.
    void set_link(LinkTransport *transport, bool framesync = false);
    void set_cabinet(NetCabinet *cabinet); // network play without waiting (runtime/net_cabinet.h)
    const CommBoard *comm_board() const { return comm_board_.get(); }
    bool local_multiplayer() const override { return comm_board_ && comm_board_->local_multiplayer(); }
#ifdef M2_DC_SPIN_SKIP
    uint64_t spin_skipped() const { return spin_skipped_; } // instructions skipped in the frame wait (read_byte)
#endif

private:
    SceneryState scenery_;
    uint32_t fixed_scenery_table_ = 0;
    void load_canyon_fixed_scenery();
    enum Kind : uint8_t { Unmapped, Rom, Ram, Tex, Dev };
    struct Page {
        Kind kind = Unmapped;
        bool burst = false;
        uint8_t *base = nullptr;
#ifdef M2_DC_MEMORY
        RomRegion region = RomRegion::Program; // Rom pages: read through img_.rom, base is null
        uint32_t rom_offset = 0;
#endif
    };
    static constexpr unsigned kPageBits = 12;
#ifdef M2_DC_MEMORY
    // Two levels: 1 MB chunks of 256 pages, allocated when mapped (one table
    // entry per 4 KB of the 4 GB space is 12 MB here).
    Page &page(uint32_t addr) {
        auto &chunk = chunks_[addr >> 20];
        return chunk ? chunk[(addr >> kPageBits) & 255] : unmapped_;
    }
    Page &map_page(uint32_t addr);
    void map_rom(uint32_t start, uint32_t end, RomRegion region, uint32_t offset);
    const uint8_t *rom_page(const Page &p) { return img_.rom->page_fast(p.region, p.rom_offset >> kPageBits); }
#else
    Page &page(uint32_t addr) { return pages_[addr >> kPageBits]; }
#endif
    void map(uint32_t start, uint32_t end, Kind k, uint8_t *base, uint32_t mirror = 0, bool burst = true);

    // Device dword access: data in its byte lanes, mask = lanes accessed.
    uint32_t dev_read(uint32_t addr, uint32_t mask);
    void dev_write(uint32_t addr, uint32_t data, uint32_t mask);
    void ram_written(uint32_t addr, uint32_t data, uint32_t mask); // video registers kept in RAM pages
    void tex_write(const Page &p, uint32_t addr, uint32_t lane_data);

    void irq_update();
    void uart_write_data(uint8_t v);
    void uart_txrdy(bool state);

    Images img_;
    std::vector<uint8_t> ram_, work_, cpuctl_, backup_, tile_, chr_, palette_, xlat_, tex0_, tex1_, luma_, fb_a_, fb_b_,
        comm_;
#ifdef M2_DC_MEMORY
    std::vector<std::unique_ptr<Page[]>> chunks_;
    static Page unmapped_; // what page() gives outside the map; never written
#else
    std::vector<Page> pages_;
#endif

    TgpBoard tgp_;
    std::unique_ptr<Geo> geo_;
    std::unique_ptr<Video> video_;
    // Scene resources and one-shot captures belong to this board/session.
    std::unique_ptr<SceneCache> scene_cache_;
    std::unique_ptr<CheckedTraceFile> scene_timing_file_;
    bool scene_rendered_ = false, scene_exported_ = false;
    IoBoard io_;
    std::unique_ptr<CommBoard> comm_board_; // link play only
    Cpu *cpu_ = nullptr;
    int frame_skip_ = 0;
    uint64_t tex_generation_ = 0; // texture RAM writes so far
    Lockstep *ls_ = nullptr;
    // Optional diagnostic, scoped to this board. Writer dies before borrowed FILE.
    std::unique_ptr<CheckedTraceFile> port_observation_file_;
    std::unique_ptr<PortObservationWriter> port_observation_;
    std::unique_ptr<CameraLineage> camera_lineage_;
    MobileIdentity *mobile_identity_ = nullptr;
    std::unique_ptr<CheckedTraceFile> mobile_key_trace_;


    uint32_t intreq_ = 0, intena_ = 0;
    int8_t lines_[4] = {-1, -1, -1, -1};
    uint32_t timervals_[4] = {0, 0, 0, 0};
    uint32_t videocontrol_ = 0, zclip_ = 0;
    bool render_mode_ = false, render_test_ = false, render_unk_ = false;
    uint8_t comm_cn_ = 0, comm_fg_ = 0;
    uint64_t frame_ = 0;
    std::optional<msc2::FrameContext> last_drawn_context_;
#ifdef M2_DC_SPIN_SKIP
    uint64_t spin_skipped_ = 0;
#endif
#ifdef M2_FAST_BUS
    // The last page read from plain memory (RAM, texture RAM) and the last
    // plain RAM page written (no video register behind it: ram_written does
    // nothing there), straight through their base. The map never changes
    // after the constructor, so neither goes stale.
    uint32_t fast_read_page_ = ~0u, fast_write_page_ = ~0u;
    uint8_t *fast_read_base_ = nullptr, *fast_write_base_ = nullptr;
    static bool plain_ram(uint32_t addr) {
        return !((addr >= 0x01000000 && addr <= 0x011fffff) || (addr >= 0x01800000 && addr <= 0x0181bfff));
    }
    void fast_read(uint32_t addr, const Page &p) { fast_read_page_ = addr >> kPageBits, fast_read_base_ = p.base; }
    void fast_write(uint32_t addr, const Page &p) {
        if (plain_ram(addr)) fast_write_page_ = addr >> kPageBits, fast_write_base_ = p.base;
    }
#endif

    // i8251 UART to the sound board (transmit side)
    bool uart_txrdy_ = true, uart_shift_busy_ = false, uart_have_hold_ = false;
    uint8_t uart_hold_ = 0;
    std::vector<uint8_t> uart_out_;
    uint64_t sound_total_ = 0;
    void uart_shift_done();
};

} // namespace rt
