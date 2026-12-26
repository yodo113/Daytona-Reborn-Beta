#pragma once

#include <cstdint>
#include <iterator>

namespace app::courses {

// A menu index is never used directly as an arcade course ID. Each additional
// layout has its own data set, installed only in the fresh solo game's slot 0.
struct Course {
    const char *title;
    int laps[3];
    uint32_t crc[5];
};
inline constexpr Course all[] = {
    {"Three Seven Speedway", {8, 20, 80}, {}},
    {"Dinosaur Canyon", {4, 10, 40}, {}},
    {"Seaside Street Galaxy", {2, 5, 20}, {}},
#ifdef M2_EXTRA_COURSES
#include "reborn_courses.inc"
#endif
};
inline constexpr unsigned count = std::size(all);
#ifdef M2_EXTRA_COURSES
static_assert(count == 8);
#endif
constexpr bool extra(unsigned index) { return index >= 3 && index < count; }
constexpr unsigned slot(unsigned index) { return extra(index) ? 0 : index; }

} // namespace app::courses
