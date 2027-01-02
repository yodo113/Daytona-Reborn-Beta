#define SDL_MAIN_HANDLED
#include "app/nvidia_vibrance.h"
#include <cstdio>
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main() {
    using namespace app::nvfilter;
    CHECK(SDL_Init(0));
    CHECK(allow_local_color(Off, false) && allow_local_color(Absent, false));
    CHECK(!allow_local_color(Off, true) && !allow_local_color(Absent, true));
    for (int status : {Unknown, On, Focus, Unsupported, Refused, Uncertain, Untrusted, Throttled})
        CHECK(!allow_local_color(status, false));
    CHECK(allow_local_color(Focus, false, true) && !allow_local_color(Focus, true, true));
    for (int status : {Unknown, On, Refused, Untrusted})
        CHECK(!allow_local_color(status, false, true));
    Control c;
    CHECK(!c.should_read(1, false, 0));
    CHECK(c.should_read(2, true, 1));
    c.result(Off, 50);
    CHECK(!c.needs_focus_check(1000) && c.needs_focus_check(30050));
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
    Control grade;
    for (int code : {Off, On, Absent, Refused, Untrusted, Unsupported, Throttled, Unknown}) {
        grade.observed = code;
        CHECK(!grade.retry_local_probe(1000));
    }
    for (int code : {Uncertain, Focus}) {
        grade.retry_used=false;
        grade.result(code, 1000);
        grade.started=1000;
        CHECK(grade.local_probe_pending() && !grade.retry_local_probe(1001));
        CHECK(!grade.retry_local_probe(2499) && grade.retry_local_probe(2500));
        grade.retry_used=true;
        CHECK(!grade.retry_local_probe(5000));
    }
    Control live;
    live.run("on", true); // even when passed an action, an automatic retry must only read
    CHECK(live.child);
    while (live.child) { SDL_Delay(5); live.poll(); }
    CHECK(live.observed == Throttled && !live.retry_pending && live.remaining(SDL_GetTicks()) == 6);
    SDL_Quit();
    std::puts("Windowless SDL child, full exit code, focus, cooldown, read-only retry and refusal OK");
    return 0;
}
