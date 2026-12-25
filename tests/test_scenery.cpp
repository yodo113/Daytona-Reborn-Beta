// Policy, list bounds and observer isolation without ROM data.
#include "runtime/enhance.h"
#include "runtime/course_camera.h"
#include "runtime/enhance_diagnostics.h"
#include "runtime/scenery.h"
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <vector>

namespace {
int failures = 0;
void check(bool value, const char *message) {
    if (!value) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message); }
}
struct Memory : rt::Bus {
    std::map<uint32_t, uint8_t> bytes;
    rt::SceneryState state;
    int writes = 0;
    rt::SceneryState *scenery() override { return &state; }
    uint32_t fetch(uint32_t a) override { return read_dword(a); }
    uint8_t read_byte(uint32_t a) override { return bytes[a]; }
    uint16_t read_word(uint32_t a) override { return uint16_t(read_byte(a) | unsigned(read_byte(a + 1)) << 8); }
    uint32_t read_dword(uint32_t a) override { return read_word(a) | uint32_t(read_word(a + 2)) << 16; }
    void write_byte(uint32_t a, uint8_t v) override { bytes[a] = v; ++writes; }
    void write_word(uint32_t a, uint16_t v) override { write_byte(a, uint8_t(v)); write_byte(a + 1, uint8_t(v >> 8)); }
    void write_dword(uint32_t a, uint32_t v) override { write_word(a, uint16_t(v)); write_word(a + 2, uint16_t(v >> 16)); }
    void list(std::initializer_list<uint8_t> cells) {
        write_byte(0x5016c0, uint8_t(cells.size()));
        unsigned i = 0;
        for (auto cell : cells) write_byte(0x5016c1 + i++, cell);
    }
    std::vector<uint8_t> list() {
        std::vector<uint8_t> result;
        for (unsigned i = 0; i < read_byte(0x5016c0); ++i) result.push_back(read_byte(0x5016c1 + i));
        return result;
    }
};
}

static void check_imported_announcements() {
    Memory bus;
    rt::Cpu cpu(&bus);
    auto &r = cpu.m_r;
    auto cue = [&](unsigned mask, unsigned laps, unsigned passed, unsigned original) {
        bus.write_dword(0x5014b4, mask);
        bus.write_dword(0x5010e0, passed);
        const int writes = bus.writes;
        r[3] = original;
        r[6] = laps;
        rt::hook_imported_announcement(cpu);
        check(bus.writes == writes && r[6] == laps, "announcement leaves race state alone");
        return r[3];
    };
    r[4] = 0;
    r[5] = 2;
    check(cue(7, 4, 2, 15) == 15, "arcade unchanged");
    bus.state.imported_course = true;
    check(cue(1, 4, 2, 0) == 0, "one gate needs no correction");
    r[5] = 10;
    check(cue(7, 4, 2, 8) == 8, "pack already counts sectors");
    r[5] = 2;
    r[4] = 1;
    check(cue(7, 4, 2, 15) == 15, "other slots unchanged");
    r[4] = 0;
    r[5] = 58;
    check(cue(7, 60, 0, 7) == 63, "long race starts at the last valid countdown entry");
    check(cue(7, 60, 128, 63) == 50, "use the full counter after the signed byte wraps");
    check(cue(7, 60, 175, 63) == 3 && cue(7, 60, 176, 63) == 0 &&
              cue(7, 60, 177, 63) == 2 && cue(7, 60, 178, 63) == 1,
          "Mermaid Lake announces the line then both sectors of the last lap");
    check(cue(7, 60, 179, 42) == 42, "finish is not a countdown announcement");
    for (unsigned gates : {2u, 3u}) {
        for (unsigned laps : {4u, 6u, 10u, 15u, 40u, 60u}) {
            r[5] = laps - 2;
            unsigned calls = 0;
            for (unsigned n = 1; n < gates * laps; ++n) {
                const unsigned index = cue((1u << gates) - 1, laps, n - 1, 0xffffffffu);
                check(index < 64, "announcement stays in the 64-entry table");
                check((index == 0) == (n == (laps - 1) * gates), "last lap starts at the line");
                calls += index == 0;
            }
            check(calls == 1, "exactly one last lap call, including races over 127 crossings");
        }
    }
}

static void check_stale_announcement() {
    Memory bus;
    rt::Cpu cpu(&bus);
    auto run = [&](bool imported, unsigned gate, unsigned pending, unsigned delay, unsigned expected) {
        bus.state.imported_course = imported;
        bus.write_dword(0x5014b4, 3);
        bus.write_dword(0x5010e0, gate);
        bus.write_word(0x501a1a, uint16_t(pending));
        bus.write_word(0x501a12, uint16_t(delay));
        cpu.m_r[4] = 0;
        cpu.m_r[5] = 4;
        cpu.m_r[6] = 6;
        const int before = bus.writes;
        rt::hook_imported_announcement(cpu);
        check(bus.read_word(0x501a1a) == expected && bus.read_word(0x501a12) == delay &&
                  bus.writes == before + (pending == expected ? 0 : 2),
              "only clear the idle empty cue at the imported last-lap line");
    };
    run(true, 9, 17, 0, 0);
    run(true, 9, 17, 10, 17);
    run(true, 9, 16, 0, 16);
    run(true, 8, 17, 0, 17);
    run(false, 9, 17, 0, 17);
}

static void check_close_car() {
    Memory bus;
    rt::Cpu cpu(&bus);
    auto &r = cpu.m_r;
    bus.state.width = 896;
    auto compare = [&](int z, int threshold, bool extra) {
        rt::hook_car_list_begin(cpu);
        r[3] = 0;
        r[10] = uint32_t(z);
        rt::hook_car_near_plane(cpu);
        check(int32_t(r[3]) == threshold && int32_t(r[10]) == z, "near limit, measured z preserved");
        r[9] = 4;
        rt::hook_car_list_lod(cpu);
        r[8] = 6;
        rt::hook_car_count_store(cpu);
        check(r[8] == (extra ? 5u : 6u), "camera-only additions hidden from AI");
    };
    compare(-1, 0, false);
    auto edge = [&](int lens, int expected) {
        bus.state.canyon_lens = lens;
        rt::hook_car_list_begin(cpu);
        r[16] = 95; // |x|=100
        r[10] = 45;
        rt::hook_car_view_cone(cpu);
        check(int32_t(r[16]) == expected, "Canyon horizontal field with body allowance");
        r[9] = r[16] < r[10] ? 1 : 0;
        rt::hook_car_list_lod(cpu);
        r[8] = 6 + r[9];
        rt::hook_car_count_store(cpu);
        check(r[8] == 6, "lateral extra excluded from AI");
    };
    edge(0, 50);
    edge(75, 50);
    edge(95, 39);
    edge(105, 44);
    edge(100, 41);
    compare(-1, -2, true);
    compare(-2, -2, true);
    compare(-3, 0, false);
    compare(0, 0, false);
    bus.state.width = 496;
    compare(-1, 0, false);
    bus.state.width = 896;
    bus.state.imported_course = true;
    compare(-1, 0, false);
    check(bus.writes == 0, "no game RAM writes from near limit");
}

int main() {
    check_close_car();
    {
        struct Local : Memory { bool local_multiplayer() const override { return true; } };
        Memory reference;
        Local local;
        check(!rt::hook_local_finish_clock(rt::Cpu(&reference)), "standard clock on trace bus");
        check(rt::hook_local_finish_clock(rt::Cpu(&local)), "skip redundant local finish update");
        check(!reference.writes && !local.writes, "clock hook does not edit timers");
    }
    check_imported_announcements();
    check_stale_announcement();
    check(rt::automatic_scenery_budget(496, 0) == 5000, "native default");
    check(rt::automatic_scenery_budget(614, 0) == 6190, "16:10 ceiling");
    check(rt::automatic_scenery_budget(682, 0) == 6875, "16:9 allowance");
    check(rt::automatic_scenery_budget(896, 0) == 9033, "21:9 ceiling");
    check(rt::automatic_scenery_budget(896, 2) == 15000, "distance floor");
    check(rt::automatic_scenery_budget(896, 1) == 10000, "do not multiply allowances");
    check(rt::automatic_scenery_budget(1366, 0) == 13771, "32:9 headless allowance");
    uint32_t parsed = 77;
    for (auto text : {"", "-1", "1x", "4294967296", "1000001", " 5"})
        check(!rt::parse_scenery_budget(text, parsed) && parsed == 77, "reject invalid budgets without changing value");
    check(rt::parse_scenery_budget("0", parsed) && parsed == 0, "Automatic parses");
    check(rt::parse_scenery_budget("1000000", parsed) && parsed == 1000000, "maximum parses");

    Memory bus;
    rt::Cpu cpu(&bus);
    cpu.m_r[8] = 122;
    bus.list({122, 138, 123});
    bus.writes = 0;
    rt::hook_draw_list(cpu);
    check(bus.writes == 0, "enhancements off does not write RAM");
    check(!bus.state.measured.car_cell, "diagnostics off does not record the cell");
    bus.state.diagnostics = true;
    cpu.m_r[8] = 0;
    rt::hook_draw_list(cpu);
    check(bus.state.measured.car_cell == 0 && bus.writes == 0, "cell zero is recorded without guest writes");
    cpu.m_r[8] = 256;
    rt::hook_draw_list(cpu);
    check(!bus.state.measured.car_cell && bus.state.measured.list_updates == 2,
          "an invalid latest observation clears the cell instead of wrapping");
    bus.state.diagnostics = false;
    cpu.m_r[8] = 122;
    const auto original = bus.list();
    bus.state.width = 1366;
    // Exclude one otherwise eligible neighbour, while the directional mask
    // contains only the centre. Widescreen must widen direction, not exclusions.
    cpu.m_r[13] = 1u << 13;
    cpu.m_r[9] = 1u << 12;
    rt::hook_draw_list(cpu);
    auto cells = bus.list();
    check(std::equal(original.begin(), original.end(), cells.begin()), "preserve original prefix/order");
    check(cells.size() == 25, "original cells stay even if excluded by a supplied mask");
    bus.list({122});
    rt::hook_draw_list(cpu);
    cells = bus.list();
    check(cells.size() == 24 && std::find(cells.begin(), cells.end(), 123) == cells.end(), "retain course exclusions");
    check(bus.read_dword(0x5010f4) == 13771, "apply headless automatic budget");
    bus.state.custom_budget = 1;
    rt::Enhance::draw_distance = 2;
    rt::hook_draw_list(cpu);
    check(bus.read_dword(0x5010f4) == 1, "custom overrides aspect and distance");
    bus.state.custom_budget = 0;
    rt::hook_draw_list(cpu);
    check(bus.read_dword(0x5010f4) == 15000, "reset Automatic");
    rt::Enhance::draw_distance = 0;
    bus.state.width = 496;
    bus.list({122});
    rt::hook_draw_list(cpu);
    check(bus.read_dword(0x5010f4) == 5000 && bus.list() == std::vector<uint8_t>{122}, "return to original view");

    bus.state.width = 1366;
    cpu.m_r[13] = 0;
    for (int car = 0; car < 256; ++car) {
        for (int distance = -2; distance <= 2; ++distance) {
            rt::Enhance::draw_distance = distance;
            cpu.m_r[8] = uint32_t(car);
            bus.list({uint8_t(car)});
            rt::hook_draw_list(cpu);
            cells = bus.list();
            const int radius = distance < 0 ? distance + 2 : distance == 2 ? 3 : 2;
            const auto unique = std::set<uint8_t>(cells.begin(), cells.end());
            check(unique.size() == cells.size() && cells.size() <= 49, "bounded unique list across entire course grid");
            for (auto cell : cells)
                check(std::abs(int(cell & 15) - (car & 15)) <= radius &&
                      std::abs(int(cell >> 4) - (car >> 4)) <= radius, "no row wrapping or range extension");
        }
    }
    bus.state.width = 496;
    rt::Enhance::draw_distance = 1;
    rt::EnhanceDiagnostics::draw_order_only = true;
    cpu.m_r[8] = 122;
    bus.list({255, 123, 122, 0, 123, 121});
    rt::hook_draw_list(cpu);
    check(bus.list() == std::vector<uint8_t>{122, 121, 123, 123, 255, 0},
          "order-only preserves duplicates and cells outside the selected rings");
    rt::EnhanceDiagnostics::draw_order_only = false;
    rt::Enhance::draw_distance = 0;
    bus.state.omit_cell = 123;
    bus.list({255, 123, 122, 0, 123, 121});
    rt::hook_draw_list(cpu);
    check(bus.list() == std::vector<uint8_t>{255, 122, 0, 121} &&
          bus.state.measured.omit_hooks == 1 && bus.state.measured.omitted_cells == 2,
          "omit only the requested cell while preserving other entries and order");
    bus.state.omit_cell = 137;
    bus.writes = 0;
    rt::hook_draw_list(cpu);
    check(bus.writes == 0 && bus.state.measured.omit_hooks == 2 && bus.state.measured.omitted_cells == 2,
          "an absent cell is a no-op and still reports an observed hook");
    rt::Enhance::draw_distance = 1;
    rt::EnhanceDiagnostics::draw_order_only = true;
    bus.state.omit_cell = 123;
    bus.list({255, 123, 122, 0, 123, 121});
    rt::hook_draw_list(cpu);
    check(bus.list() == std::vector<uint8_t>{122, 121, 255, 0} &&
          bus.state.measured.omit_hooks == 3 && bus.state.measured.omitted_cells == 4,
          "order-only permutes the remaining list after the targeted omission");
    bus.state.omit_cell.reset();
    rt::EnhanceDiagnostics::draw_order_only = false;
    rt::Enhance::draw_distance = 0;
    Memory second;
    rt::Cpu other(&second);
    second.list({0}); second.writes = 0;
    rt::hook_draw_list(other);
    check(second.writes == 0, "one board's width and budget do not leak to another");
    bus.state.diagnostics = true;
    bus.state.measured = {};
    bus.writes = 0;
    cpu.m_r[4] = 5000; cpu.m_r[5] = 5000;
    rt::hook_scenery_budget_check(cpu);
    cpu.m_r[5] = 5001;
    rt::hook_scenery_budget_check(cpu);
    cpu.m_r[4] = 6000;
    rt::hook_scenery_cost(cpu);
    check(bus.state.measured.budget_checks == 2 && bus.state.measured.budget_rejections == 1 &&
          bus.state.measured.cost_peak == 6000 && bus.writes == 0, "observers follow unsigned strict comparison without writes");
    Memory imported;
    rt::Cpu player(&imported);
    imported.state.imported_course = true;
    imported.state.width = 896;
    rt::Enhance::draw_distance = 2;
    constexpr uint32_t grid = 0x02800000, models = 0x02700000;
    imported.write_dword(0x501420, grid);
    player.m_r[8] = 0x77;
    player.m_r[9] = 1u << 2;
    for (unsigned i = 0; i < 256; ++i) {
        imported.write_dword(grid + 4 * i, models + 16 * i);
        if (i % 10 == 0) imported.write_dword(models + 16 * i, 1);
    }
    rt::hook_draw_list(player);
    auto sparse = imported.list();
    check(sparse.size() == 26 && sparse.front() == 0 && sparse.back() == 250, "empty grid entries cost no draw slots");
    for (unsigned i = 0; i < 256; ++i) imported.write_dword(models + 16 * i, 1);
    imported.write_byte(0x501700, 0x55);
    rt::hook_draw_list(player);
    auto dense = imported.list();
    player.m_r[9] = 1u << 22;
    rt::hook_draw_list(player);
    check(dense.size() == 63 && dense == imported.list() && imported.read_byte(0x501700) == 0x55,
          "turning cannot evict nearby scenery or overflow the list");
    for (int y = 4; y <= 10; ++y)
        for (int x = 4; x <= 10; ++x)
            check(std::count(dense.begin(), dense.end(), x + 16 * y) == 1, "complete 7x7 neighbourhood");
    imported.state.custom_budget = 8000;
    rt::hook_draw_list(player);
    check(imported.list().front() == 0x77 && imported.read_dword(0x5010f4) == 8000, "custom budget prioritizes nearby terrain");

    // Course camera: one-shot handoff, arcade state afterwards, no intro replay.
    auto camera = [&](unsigned phase, uint32_t flags, uint32_t handler, uint32_t frame, uint32_t tick) {
        imported.write_byte(0x5010a0, phase);
        imported.write_dword(0x501270, 0x50d980);
        imported.write_dword(0x50d980, flags);
        imported.write_dword(0x50d98c, handler);
        imported.write_dword(0x50149c, frame);
        imported.write_dword(0x5014a0, tick);
        rt::course_camera_tick(imported);
        return imported.read_dword(0x50d98c);
    };
    check(camera(22, 0x80000020, 0x65b4, 0x02806b78, 411) == 0x65b4, "fly-by keyframes play untouched");
    check(camera(22, 0x80000020, 0x65b4, 0x02807340, 900) == 0x65b4, "crash camera untouched");
    for (auto hold : {0x02806c78, 0x02806e04, 0x02806f90, 0x0280711c}) {
        check(camera(22, 0x80000020, 0x65b4, hold, 410) == 0x65b4, "let first intro finish");
        check(camera(22, 0x80000020, 0x65b4, hold, 411) == 0x6ac4, "transfer to native player camera");
        imported.write_dword(0x5014a4, 3);
        check(camera(22, 0x80000020, 0x65b4, hold, 437) == 0x6ac4 && imported.read_dword(0x5014a4) == 3,
              "a missed tick or a changed view still transfers");
    }
    imported.write_byte(0x501747, 0);
    check(camera(22, 0x20, 0x6ac4, 0x02806c78, 412) == 0x65b4 && imported.read_dword(0x50d980) == 0x20,
          "after the transfer the task idles on its interpreter like the arcade");
    check(camera(22, 0x20, 0x65b4, 0x02806c78, 412) == 0x65b4 && imported.read_dword(0x50d980) == 0x20,
          "idle task stays idle");
    check(camera(23, 0x20, 0x65b4, 0x02806c78, 412) == 0x65b4 && imported.read_dword(0x50d980) == 0x20 &&
              imported.read_byte(0x501747) == 0,
          "finish never re-arms the intro");
    check(camera(23, 0x80000020, 0x65b4, 0x02806bb8, 40) == 0x6ac4, "resumed fly-by at the finish is released");
    check(camera(23, 0x80000020, 0x65b4, 0x02806b38, 0) == 0x6ac4, "restarted fly-by at the finish is released");
    check(camera(23, 0x80000020, 0x65b4, 0x02806b7c, 0) == 0x65b4, "non-keyframe pointer untouched");
    check(camera(23, 0x80000020, 0x65b4, 0x02808360, 0) == 0x65b4, "finish camera script untouched");
    return failures ? 1 : 0;
}
