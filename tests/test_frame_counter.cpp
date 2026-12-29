#include "app/frame_counter.h"
#include <cstdlib>
static void check(bool ok, const char *what) { if (!ok) { std::fprintf(stderr, "FAIL: %s\n", what); std::exit(1); } }
int main() {
    for (double rate : {57.52, 60., 120., 144., 30.}) {
        app::FrameCounter counter;
        check(counter.value() == 0, "nothing before a measure");
        for (int i = 0; i < int(rate * 2); ++i) counter.picture(1'000'000'000ull + std::uint64_t(i * 1e9 / rate));
        check(std::abs(counter.value() - rate) <= 1, "steady rate");
        const std::uint64_t back = 60'000'000'000ull;
        counter.picture(back);
        check(counter.value() == 0, "a pause is not a slow race");
        for (int i = 1; i < int(rate); ++i) counter.picture(back + std::uint64_t(i * 1e9 / rate));
        check(std::abs(counter.value() - rate) <= 1, "right after a pause");
    }
}
