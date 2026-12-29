#include "app/course_map.h"
#include <cstdio>
#include <cstdlib>
static void check(bool ok, const char *what) { if (!ok) { std::fprintf(stderr, "FAIL: %s\n", what); std::exit(1); } }
int main() { // an invented circuit, in the game's own layout
    constexpr uint32_t record = 0x600020 + 2 * 0x20, road = 0x1000, sections = 40;
    std::vector<uint8_t> data(record + 0x20);
    const auto put = [&](size_t at, const auto &v) { std::memcpy(data.data() + at, &v, sizeof v); };
    put(record + 0x14, uint32_t(0x02000000 + road));
    put(road, sections);
    put(road + 4, uint32_t(8));
    for (uint32_t i = 0; i <= sections; ++i) {
        const size_t at = road + 8 + i * 164;
        data[at] = 1, data[at + 1] = 6;
        for (int lane = 0; lane < 8; ++lane) {
            const bool used = lane == 1 || lane == 6;
            const float x = float(i % sections) * 10, y = 3, z = lane == 1 ? -8.f : lane == 6 ? 12.f : NAN;
            put(at + 4 + lane * 20, used ? x : NAN), put(at + 8 + lane * 20, y), put(at + 12 + lane * 20, z);
        }
    }
    const auto map = app::read_course_map(data, 2);
    check(map && map.line.size() == sections, "one point per section, the first not twice");
    check(map.width == 20 && map.line[3].x == 30 && map.line[3].y == 3 && map.line[3].z == 2, "the middle of the lanes in use");
    put(road, sections - 1); // its last section is not the first again
    check(app::read_course_map(data, 2).line.size() == sections, "the last section too");
    put(road, sections);
    check(!app::read_course_map(data, 0), "no record");
    check(!app::read_course_map(std::vector<uint8_t>(100), 2), "another file");
    data[road + 8 + 5 * 164 + 1] = 9;
    check(!app::read_course_map(data, 2), "a lane that cannot be");
}
