#define SDL_MAIN_HANDLED
#include "app/nvidia_vibrance.h"
#include <cstdio>
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main() {
    using namespace app::nvfilter;
    CHECK(SDL_Init(0));
    Control c;
    CHECK(!c.should_read(1, false, 0));
    CHECK(c.should_read(2, true, 1));
    c.result(Off, 50);
    for (int i=3;i<500;i++) CHECK(!c.should_read(i, i%2, i*100));
    CHECK(c.should_read(700, true, 60000));
    c.result(WaitBase+6, 60000);
    CHECK(!c.known() && c.remaining(60000)==6 && c.remaining(65999)==1);
    CHECK(!c.readable(65999) && !c.should_read(750, true, 65999));
    CHECK(!c.should_read(751, false, 66000));
    CHECK(c.should_read(752, true, 66001) && c.retry_pending);
    c.retry_used = true;
    c.result(WaitBase+6, 66100);
    CHECK(!c.retry_pending && !c.readable(72099) && c.readable(72100));
    CHECK(!c.should_read(1100, true, 120000));
    c.result(Refused, 120000);
    CHECK(!c.should_read(1400,true,160000) && c.readable(160000));
    c.result(Untrusted, 160000);
    CHECK(!c.should_read(1700, true, 210000) && !c.readable(210000));
    Control live;
    live.run("on", true); // even when passed an action, an automatic retry must only read
    CHECK(live.child);
    while (live.child) { SDL_Delay(5); live.poll(); }
    CHECK(live.observed == Throttled && !live.retry_pending && live.remaining(SDL_GetTicks()) == 6);
    SDL_Quit();
    std::puts("Windowless SDL child, full exit code, focus, cooldown, read-only retry and refusal OK");
    return 0;
}
